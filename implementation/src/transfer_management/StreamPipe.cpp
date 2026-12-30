#include "StreamPipe.h"

const char* toString(PipeState s) { static const char* n[] = {"SUSPEND", "READING", "WRITING", "HALTED", "CLOSED"}; return n[(int)s]; }

bool StreamPipe::open(HostControllerAdapter& h, LedControllerAdapter& l, PipeBufferPool& p, const TransferType* t, int ledIdx,
                      uint8_t address, bool low, uint8_t inE, uint8_t outE, uint16_t inM, uint16_t outM, uint8_t interval) {
    hc = &h; led = &l; pool = &p; type = t; ledIndex = ledIdx; inEp = inE; outEp = outE; inMps = inM;
    irps = p.getIRPDescriptorQueue(); payloads = p.getTransactionQueue();
    if (!irps || !payloads) { if (irps) p.releaseIRPDescriptorQueue(irps); if (payloads) p.releaseTransactionQueue(payloads); return false; }
    EndpointType et = t->continuousRead() ? EndpointType::Interrupt : EndpointType::Bulk;
    in = inE ? h.openEndpoint(address, inE, et, inM, low, interval) : NO_ENDPOINT;
    out = outE ? h.openEndpoint(address, outE, et, outM, low, interval) : NO_ENDPOINT;
    readBuffer.clear(); writeBuffer.clear(); wake.reset(); dataReady.reset(); exited.reset();
    demand = 0; closing = broken = false; rate = 0; readable = nullptr; stateMachine = PipeState::Suspend; setFrameSize(0);
    return kernel::threadPool::run(t->name(), t->getThreadPriority(), [](void* a) { ((StreamPipe*)a)->loop(); }, this);
}

void StreamPipe::loop() {
    while (!closing) {
        IRPDescriptor* irp;
        if (writeBuffer.pop(irp)) { sendIrp(irp); continue; }
        if (broken) { wake.wait(); continue; }
        if (in != NO_ENDPOINT && stateMachine != PipeState::Halted && (demand || type->continuousRead())) { receiveOne(); continue; }
        wake.wait();
    }
    IRPDescriptor* irp;
    while (writeBuffer.pop(irp)) { irp->status = UsbStatus::Cancelled; irp->done.post(); }
    exited.post();
}

// 문서 Figure 9. IRP를 잘라 보내되 복사하지 않는다: Transaction은 IRP의 메모리를 그대로 가리킨다(CA_01).
void StreamPipe::sendIrp(IRPDescriptor* irp) {
    stateMachine = PipeState::Writing;
    uint64_t t0 = kernel::uptimeUs();
    designStep("08", "2"); uint32_t copyUs = 0;
    irp->status = broken ? UsbStatus::NoResponse : UsbStatus::Ok;
    while (irp->offset < irp->length && irp->status == UsbStatus::Ok) {
        uint32_t n = irp->length - irp->offset; if (n > frame) n = frame;
        Transaction t; t.pid = Pid::Out; t.buffer = (void*)(irp->start + irp->offset); t.length = n;
        TransactionPayload* copy = nullptr;
        if (designOptions.copyOnWrite && (copy = payloads->get(50))) {          // CA_02: Payload Pool에 복사한 뒤 그것을 전송
            uint64_t c = kernel::uptimeUs(); memcpy(copy->data, t.buffer, n); t.buffer = copy->data; copyUs += kernel::uptimeUs() - c;
        }
        hc->transfer(out, &t);
        if (closing || broken) hc->cancelAll(out);
        t.done.wait();
        if (copy) payloads->release(copy);
        irp->offset += t.actual; irp->status = t.status;
        if (ledIndex >= 0) led->flicker(ledIndex, 150, rate);
    }
    measure(irp->offset, t0);
    designStep("08", "3"); designStep("08", "4"); designStep("08", "5");
    designFact("W %u %u %u %u", irp->offset, designOptions.copyOnWrite ? irp->offset : 0, copyUs, (uint32_t)(kernel::uptimeUs() - t0));
    stateMachine = irp->status == UsbStatus::Stall ? PipeState::Halted : PipeState::Suspend;
    irp->done.post();
}

// 문서 Figure 11. 도착한 데이터를 Payload Pool에서 꺼낸 메모리에 담아 줄 세운다(CA_03).
void StreamPipe::receiveOne() {
    TransactionPayload* p = payloads->get(50);
    if (!p) return;                                   // 읽어가는 쪽이 느리면 여기서 자연스럽게 속도가 맞춰진다
    uint32_t n = type->continuousRead() ? frame : demand < frame ? demand : frame;
    if (!n) { payloads->release(p); return; }
    if (!type->continuousRead()) stateMachine = PipeState::Reading;
    uint64_t t0 = kernel::uptimeUs();
    Transaction t; t.pid = Pid::In; t.buffer = p->data; t.length = p->requested = n;
    hc->transfer(in, &t);
    if (closing || broken) hc->cancelAll(in);
    t.done.wait();
    p->length = t.actual; p->status = t.status;
    if (t.status == UsbStatus::Cancelled) { demand = 0; payloads->release(p); stateMachine = PipeState::Suspend; if (broken) dataReady.post(); return; }
    { IrqLock l; demand = t.status != UsbStatus::Ok || t.actual < n ? 0 : demand > n ? demand - n : 0; }
    measure(t.actual, t0);
    stateMachine = t.status == UsbStatus::Ok ? PipeState::Suspend : PipeState::Halted;
    if (ledIndex >= 0 && t.actual) led->flicker(ledIndex, 150, rate);
    if (!readBuffer.push(p)) payloads->release(p);
    dataReady.post();
    if (readable) readable(readableArg);
}

void StreamPipe::measure(uint32_t bytes, uint64_t t0) {
    uint32_t us = (uint32_t)(kernel::uptimeUs() - t0); if (!us) us = 1;
    if (bytes > 512) rate = bytes / us * 1000 + bytes % us * 1000 / us;
}

UsbStatus StreamPipe::write(const void* data, uint32_t length, uint32_t timeoutMs) {
    if (closing || out == NO_ENDPOINT) return UsbStatus::Cancelled;
    IRPDescriptor* irp = irps->get(timeoutMs);
    if (!irp) return UsbStatus::Timeout;
    irp->start = (const uint8_t*)data; irp->length = length; irp->offset = 0; irp->done.reset();
    designStep("08", "1");
    writeBuffer.push(irp); wake.post();
    if (!irp->done.wait(timeoutMs)) { hc->cancelAll(out); irp->done.wait(); if (irp->status == UsbStatus::Cancelled) irp->status = UsbStatus::Timeout; }
    UsbStatus s = irp->status; irps->release(irp);
    return s;
}

// 문서 4.2.2.6 concatenateTransactions: 흩어진 조각을 하나의 IRP로 이어 붙인다(복사 1회).
uint32_t StreamPipe::concatenateTransactions(uint8_t* o, uint32_t cap, TransactionPayload* p, bool& last) {
    uint32_t n = p->length < cap ? p->length : cap;
    memcpy(o, p->data, n);
    last = p->length < p->requested;
    payloads->release(p);
    return n;
}

UsbStatus StreamPipe::read(void* dst, uint32_t cap, uint32_t* actual, uint32_t timeoutMs) {
    if (closing || in == NO_ENDPOINT) return UsbStatus::Cancelled;
    if (broken && !readBuffer.length()) return UsbStatus::NoResponse;
    uint32_t got = 0, pieces = 0; UsbStatus s = UsbStatus::Ok;
    designStep("07", "1");
    if (!type->continuousRead()) { demand = cap; wake.post(); }
    while (got < cap) {
        if (!dataReady.wait(timeoutMs)) { demand = 0; hc->cancelAll(in); s = UsbStatus::Timeout; break; }
        TransactionPayload* p;
        if (!readBuffer.pop(p)) { s = UsbStatus::Cancelled; break; }
        bool last; s = p->status; pieces++;
        got += concatenateTransactions((uint8_t*)dst + got, cap - got, p, last);
        if (s != UsbStatus::Ok || last || type->continuousRead()) break;
    }
    designStep("07", "2"); designStep("07", "3"); designStep("07", "4"); designFact("D %u %u", got, pieces);
    if (actual) *actual = got;
    return s;
}
bool StreamPipe::tryRead(void* dst, uint32_t cap, uint32_t* actual) {
    TransactionPayload* p;
    if (!dataReady.wait(0) || !readBuffer.pop(p)) return false;
    bool last; *actual = p->status == UsbStatus::Ok ? p->length : 0;
    concatenateTransactions((uint8_t*)dst, cap, p, last);
    return true;
}
void StreamPipe::clearHalt(bool isIn) { hc->clearHalt(isIn ? in : out); stateMachine = PipeState::Suspend; wake.post(); }

void StreamPipe::abort() {
    broken = true;
    if (in != NO_ENDPOINT) hc->cancelAll(in);
    if (out != NO_ENDPOINT) hc->cancelAll(out);
    dataReady.post();                                 // 데이터를 기다리던 Client SW를 깨운다
}

void StreamPipe::release() {
    if (stateMachine == PipeState::Closed) return;
    closing = true; wake.post();
    if (in != NO_ENDPOINT) hc->cancelAll(in);
    if (out != NO_ENDPOINT) hc->cancelAll(out);
    exited.wait(3000);
    if (in != NO_ENDPOINT) hc->closeEndpoint(in);
    if (out != NO_ENDPOINT) hc->closeEndpoint(out);
    dataReady.post();
    pool->releaseIRPDescriptorQueue(irps); pool->releaseTransactionQueue(payloads);
    stateMachine = PipeState::Closed;
}
