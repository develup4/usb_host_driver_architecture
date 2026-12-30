#include "OhciHostController.h"

namespace {
enum Reg { Control = 1, CommandStatus, InterruptStatus, InterruptEnable, InterruptDisable, HccaReg, PeriodCurrent,
           ControlHead, ControlCurrent, BulkHead, BulkCurrent, DoneHead, FmInterval, FmRemaining, FmNumber,
           PeriodicStart, LsThreshold, RhDescriptorA, RhDescriptorB, RhStatus, RhPort };
constexpr uint32_t IRQ_DONE = 1 << 1, IRQ_ERROR = 1 << 4, IRQ_ROOTHUB = 1 << 6, IRQ_MASTER = 1u << 31;
constexpr uint32_t PORT_CONNECTED = 1, PORT_ENABLED = 2, PORT_OVERCURRENT = 8, PORT_RESET = 16, PORT_POWER = 256,
                   PORT_LOWSPEED = 512, PORT_CONNECT_CHANGE = 1 << 16, PORT_RESET_CHANGE = 1 << 20;
constexpr uint32_t ED_SKIP = 1 << 14, ED_LOWSPEED = 1 << 13;
uint32_t phys(const volatile void* p) { return (uint32_t)p; }   // 페이징을 끈 환경이라 가상 주소 = 물리 주소
}

const char* toString(UsbStatus s) {
    static const char* n[] = {"OK", "STALL", "NO_RESPONSE", "CANCELLED", "TIMEOUT", "ERROR"};
    return n[(int)s];
}

bool OhciHostController::start(PortEvent cb, void* arg) {
    PciDevice pci;
    if (!pciFindClass(0x0C0310, pci)) return false;       // 0C=직렬버스, 03=USB, 10=OHCI
    regs = (volatile uint32_t*)pci.bar0; portEvent = cb; portEventArg = arg;
    klog("OHCI", "found on PCI %u:%u.%u, registers at 0x%x, irq %u, revision %x", pci.bus, pci.dev, pci.fn, pci.bar0, pci.irq, regs[0] & 0xFF);

    if (regs[Control] & 0x100) {                          // BIOS가 쥐고 있으면 넘겨받는다
        regs[CommandStatus] = 8; for (int i = 0; i < 100 && (regs[Control] & 0x100); i++) kernel::sleepMs(1);
    }
    uint32_t interval = regs[FmInterval] & 0x3FFF; if (!interval) interval = 0x2EDF;
    regs[InterruptDisable] = IRQ_MASTER;
    regs[CommandStatus] = 1;                              // 컨트롤러 리셋
    for (int i = 0; i < 100000 && (regs[CommandStatus] & 1); i++) {}
    if (regs[CommandStatus] & 1) return false;

    // 인터럽트 전송 트리: 32칸 표에서 출발해 32ms -> 16ms -> ... -> 1ms 가지로 모인다
    memset(&hcca, 0, sizeof hcca);
    for (int level = 0; level < 6; level++) for (int k = 0; k < 1 << level; k++) {
        int i = (1 << level) - 1 + k;
        skeleton[i].flags = ED_SKIP; skeleton[i].head = skeleton[i].tail = 0;
        skeleton[i].next = level ? phys(&skeleton[(1 << (level - 1)) - 1 + k % (1 << (level - 1))]) : 0;
        treeLoad[i] = 0;
    }
    for (int i = 0; i < 32; i++) hcca.interrupt[i] = phys(&skeleton[31 + i]);

    regs[HccaReg] = phys(&hcca);
    regs[ControlHead] = regs[BulkHead] = regs[ControlCurrent] = regs[BulkCurrent] = 0;
    regs[FmInterval] = ((interval - 210) * 6 / 7) << 16 | interval | ((regs[FmInterval] & 0x80000000u) ^ 0x80000000u);
    regs[PeriodicStart] = interval * 9 / 10;
    regs[InterruptStatus] = 0xFFFFFFFF;
    kernel::setIrqHandler(pci.irq, [](void* p) { ((OhciHostController*)p)->onInterrupt(); }, this);
    regs[Control] = 3 | 1 << 2 | 1 << 4 | 1 << 5 | 2 << 6;  // 주기/제어/벌크 목록 켜고 OPERATIONAL로
    regs[InterruptEnable] = IRQ_MASTER | IRQ_DONE | IRQ_ROOTHUB | IRQ_ERROR;

    uint32_t a = regs[RhDescriptorA];
    ports = a & 0xFF; if (ports > 15) ports = 15;
    powerOnDelayMs = (a >> 24) * 2;
    regs[RhStatus] = 1 << 16;                             // 루트 허브 전체 전원 ON
    for (int i = 0; i < ports; i++) regs[RhPort + i] = PORT_POWER;
    if (powerOnDelayMs) kernel::sleepMs(powerOnDelayMs);
    return true;
}
void OhciHostController::stop() { if (regs) { regs[InterruptDisable] = IRQ_MASTER; regs[Control] = 0; } }

PortStatus OhciHostController::portStatus(int p) {
    uint32_t s = regs[RhPort + p];
    return {!!(s & PORT_CONNECTED), !!(s & PORT_ENABLED), !!(s & PORT_CONNECT_CHANGE), !!(s & PORT_RESET), !!(s & PORT_LOWSPEED), !!(s & PORT_OVERCURRENT)};
}
void OhciHostController::clearPortChange(int p) { regs[RhPort + p] = PORT_CONNECT_CHANGE; }
uint64_t OhciHostController::takePortChangeTime(int p) { IrqLock l; uint64_t t = changedAt[p]; changedAt[p] = 0; return t ? t : kernel::uptimeUs(); }
void OhciHostController::resetPort(int p) {
    // 규격상 루트 포트 리셋 신호는 50ms 이상. OHCI는 한 번에 10ms씩이라 이어 붙인다.
    uint32_t end = kernel::uptimeMs() + 50;
    do {
        regs[RhPort + p] = PORT_RESET;
        for (int i = 0; i < 20; i++) { kernel::sleepMs(i ? 1 : 10); if (regs[RhPort + p] & PORT_RESET_CHANGE) break; }
        regs[RhPort + p] = PORT_RESET_CHANGE;
    } while ((int32_t)(kernel::uptimeMs() - end) < 0 && (regs[RhPort + p] & PORT_CONNECTED));
}
void OhciHostController::disablePort(int p) { regs[RhPort + p] = PORT_CONNECTED; }  // 이 비트에 쓰면 "끄기"라는 뜻이 된다
void OhciHostController::supplyPower(int p, bool on) { regs[RhPort + p] = on ? PORT_POWER : PORT_LOWSPEED; }

OhciHostController::TransferDescriptor* OhciHostController::allocTd() {
    IrqLock l;
    for (int n = 0; n < MAX_TD; n++) { int i = tdHint = (tdHint + 1) % MAX_TD; if (!tdUsed[i]) { tdUsed[i] = true; owners[i] = nullptr; memset((void*)&tds[i], 0, 16); return &tds[i]; } }
    panic("OHCI: out of transfer descriptors");
}
void OhciHostController::freeTd(TransferDescriptor* t) { tdUsed[t - tds] = false; }

EndpointHandle OhciHostController::openEndpoint(uint8_t addr, uint8_t ep, EndpointType type, uint16_t mps, bool low, uint8_t interval) {
    TransferDescriptor* dummy = allocTd();                // 꼬리에는 항상 빈 TD 하나가 있어야 한다
    IrqLock l;
    int h = 0; while (h < MAX_ED && endpoints[h].used) h++;
    if (h == MAX_ED) { freeTd(dummy); return NO_ENDPOINT; }
    uint32_t dir = type == EndpointType::Control ? 0 : (ep & 0x80) ? 2 : 1;
    eds[h].flags = addr | (ep & 15) << 7 | dir << 11 | (low ? ED_LOWSPEED : 0) | mps << 16;
    eds[h].head = eds[h].tail = phys(dummy);
    endpoints[h] = {true, type, 0};
    if (type == EndpointType::Interrupt) {
        int level = 0; while (level < 5 && (2 << level) <= interval) level++;
        int best = (1 << level) - 1;
        for (int i = best; i < (2 << level) - 1; i++) if (treeLoad[i] < treeLoad[best]) best = i;
        treeLoad[best]++; endpoints[h].prev = best;
        eds[h].next = skeleton[best].next; skeleton[best].next = phys(&eds[h]);
    } else {
        int reg = type == EndpointType::Control ? ControlHead : BulkHead;
        eds[h].next = regs[reg]; regs[reg] = phys(&eds[h]);
    }
    return h;
}
void OhciHostController::retarget(EndpointHandle h, uint8_t addr, uint16_t mps, bool low) {
    eds[h].flags = addr | (low ? ED_LOWSPEED : 0) | mps << 16;
}
OhciHostController::EndpointDescriptor* OhciHostController::previousOf(EndpointDescriptor* e, EndpointDescriptor* target) {
    while (e && e->next != phys(target)) e = (EndpointDescriptor*)e->next;
    return e;
}
void OhciHostController::pause(EndpointHandle h) { eds[h].flags = eds[h].flags | ED_SKIP; kernel::sleepMs(2); }

void OhciHostController::cancelAll(EndpointHandle h) {
    pause(h);                                             // 하드웨어가 이 줄에서 손을 뗄 때까지 2프레임 대기
    IrqLock l;
    auto& e = eds[h];
    for (uint32_t t = e.head & ~15u; t != e.tail;) { auto td = (TransferDescriptor*)t; t = td->next; complete(td, UsbStatus::Cancelled); }
    e.head = e.tail | (e.head & 2);                       // 토글 비트는 유지
    e.flags = e.flags & ~ED_SKIP;
}
void OhciHostController::clearHalt(EndpointHandle h) { cancelAll(h); IrqLock l; eds[h].head = eds[h].head & ~3u; }

void OhciHostController::closeEndpoint(EndpointHandle h) {
    cancelAll(h);
    auto& ep = endpoints[h]; auto* ed = &eds[h];
    if (ep.type == EndpointType::Interrupt) {
        { IrqLock l; if (auto* p = previousOf(&skeleton[ep.prev], ed)) p->next = ed->next; treeLoad[ep.prev]--; }
        kernel::sleepMs(2);
    } else {
        int head = ep.type == EndpointType::Control ? ControlHead : BulkHead;
        uint32_t enable = ep.type == EndpointType::Control ? 1 << 4 : 1 << 5;
        { IrqLock l; regs[Control] = regs[Control] & ~enable; }
        kernel::sleepMs(2);
        IrqLock l;
        if (regs[head] == phys(ed)) regs[head] = ed->next;
        else if (auto* p = previousOf((EndpointDescriptor*)regs[head], ed)) p->next = ed->next;
        if (regs[head + 1] == phys(ed)) regs[head + 1] = ed->next;
        regs[Control] = regs[Control] | enable;
        regs[CommandStatus] = ep.type == EndpointType::Control ? 2 : 4;
    }
    IrqLock l; freeTd((TransferDescriptor*)ed->tail); ep.used = false;
}

void OhciHostController::transfer(EndpointHandle h, Transaction* t) {
    TransferDescriptor* newTail = allocTd();
    IrqLock l;
    auto td = (TransferDescriptor*)eds[h].tail;
    owners[td - tds] = t; t->actual = 0;
    td->flags = 0xFu << 28 | 1 << 18 | (uint32_t)t->pid << 19 | (t->toggle < 0 ? 0 : (2 | t->toggle) << 24);
    td->buffer = t->length ? phys(t->buffer) : 0;
    td->end = t->length ? phys(t->buffer) + t->length - 1 : 0;
    td->next = phys(newTail);
    asm volatile("" ::: "memory");
    eds[h].tail = phys(newTail);                          // 이 순간부터 하드웨어가 가져갈 수 있다
    if (endpoints[h].type == EndpointType::Control) regs[CommandStatus] = 2;
    if (endpoints[h].type == EndpointType::Bulk) regs[CommandStatus] = 4;
}

void OhciHostController::complete(TransferDescriptor* td, UsbStatus st) {
    Transaction* t = owners[td - tds];
    uint32_t left = td->buffer ? td->end + 1 - td->buffer : 0;
    freeTd(td);
    if (!t) return;
    t->actual = t->length - left; t->status = st; t->done.post();
}

void OhciHostController::onInterrupt() {
    // 처리하는 사이에 새 사건이 또 생길 수 있으므로 남은 것이 없을 때까지 반복한다
    while (uint32_t s = regs[InterruptStatus] & regs[InterruptEnable]) handleInterrupt(s);
}
void OhciHostController::handleInterrupt(uint32_t s) {
    if (s & IRQ_ROOTHUB) {
        for (int i = 0; i < ports; i++)
            if ((regs[RhPort + i] & PORT_CONNECT_CHANGE) && !changedAt[i]) changedAt[i] = kernel::uptimeUs();
        regs[InterruptStatus] = IRQ_ROOTHUB;
        portEvent(portEventArg);
    }
    if (s & IRQ_DONE) {
        // 하드웨어는 완료 목록을 거꾸로 쌓아두므로 뒤집어서 순서대로 처리한다
        uint32_t p = hcca.doneHead & ~15u, ordered = 0;
        hcca.doneHead = 0; regs[InterruptStatus] = IRQ_DONE;
        while (p) { auto td = (TransferDescriptor*)p; uint32_t n = td->next; td->next = ordered; ordered = p; p = n; }
        while (ordered) {
            auto td = (TransferDescriptor*)ordered; ordered = td->next;
            uint32_t cc = td->flags >> 28;
            complete(td, cc == 0 ? UsbStatus::Ok : cc == 4 ? UsbStatus::Stall : cc == 5 ? UsbStatus::NoResponse : UsbStatus::Error);
        }
    }
    if (s & IRQ_ERROR) { regs[InterruptStatus] = IRQ_ERROR; klog("OHCI", "unrecoverable controller error"); }
}
