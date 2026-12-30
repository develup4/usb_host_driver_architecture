#include "MessagePipe.h"

void MessagePipe::open() {
    endpoint = hostController.openEndpoint(0, 0, EndpointType::Control, 8, false, 0);
    running = true;
    kernel::createThread("MessagePipe", 8, [](void* p) { ((MessagePipe*)p)->loop(); }, this);
}
void MessagePipe::release() {
    if (!running) return;
    running = false; pending.post(); stopped.wait(2000);
    hostController.closeEndpoint(endpoint); endpoint = NO_ENDPOINT;
}
void MessagePipe::push(ControlRequest* r) { if (buffer.push(r)) pending.post(); else { r->status = UsbStatus::Error; r->done.post(); } }
MessagePipe::ControlRequest* MessagePipe::pop() { ControlRequest* r = nullptr; pending.wait(); buffer.pop(r); return r; }

void MessagePipe::loop() {
    while (running) if (ControlRequest* r = pop()) { r->status = execute(*r); r->done.post(); }
    while (true) { ControlRequest* r = nullptr; if (!buffer.pop(r)) break; r->status = UsbStatus::Cancelled; r->done.post(); }
    stopped.post();
}

UsbStatus MessagePipe::execute(ControlRequest& r) {
    // 제어 전송은 3단계: SETUP(명령) -> DATA(있으면) -> STATUS(반대 방향 빈 패킷)
    hostController.retarget(endpoint, r.to.address, r.to.maxPacket, r.to.lowSpeed);
    bool in = r.setup.requestType & 0x80; bool hasData = r.setup.length;
    Transaction setup, data, status;
    setup.pid = Pid::Setup; setup.toggle = 0; setup.buffer = &r.setup; setup.length = 8;
    data.pid = in ? Pid::In : Pid::Out; data.toggle = 1; data.buffer = r.data; data.length = r.setup.length;
    status.pid = in && hasData ? Pid::Out : Pid::In; status.toggle = 1;
    Transaction* steps[3] = {&setup, hasData ? &data : &status, hasData ? &status : nullptr};
    for (auto t : steps) if (t) hostController.transfer(endpoint, t);
    uint32_t deadline = kernel::uptimeMs() + 1000;
    UsbStatus result = UsbStatus::Ok; bool cancelled = false;
    for (auto t : steps) {
        if (!t) continue;
        int32_t left = deadline - kernel::uptimeMs();
        if (!cancelled && !t->done.wait(left > 0 ? left : 0)) { result = UsbStatus::Timeout; hostController.clearHalt(endpoint); cancelled = true; }
        if (cancelled) { t->done.wait(10); continue; }
        if (t->status != UsbStatus::Ok) { result = t->status; hostController.clearHalt(endpoint); cancelled = true; }
    }
    r.actual = data.actual;
    return result;
}

UsbStatus MessagePipe::request(const ControlTarget& to, uint8_t type, uint8_t req, uint16_t value, uint16_t index, void* data, uint16_t len, uint32_t* actual) {
    if (!running) return UsbStatus::Cancelled;
    ControlRequest r; r.to = to; r.setup = {type, req, value, index, len}; r.data = data; r.actual = 0;
    push(&r); r.done.wait();
    if (actual) *actual = r.actual;
    return r.status;
}
// 설정 전 장치는 규격상 100mA까지만 쓴다. 포트 전원을 켜는 것이 곧 "최소 전력 공급"이다.
void MessagePipe::supplyMinimumPower(int rootPort) { if (rootPort >= 0) hostController.supplyPower(rootPort, true); }
UsbStatus MessagePipe::allocateAddress(const ControlTarget& fresh, uint8_t a) {
    UsbStatus s = request(fresh, 0x00, 5, a, 0);      // SET_ADDRESS
    kernel::sleepMs(2);                               // 새 주소에 익숙해질 시간(규격 2ms)
    return s;
}
UsbStatus MessagePipe::releaseDevice(const ControlTarget& to, bool graceful) {
    if (!graceful) return UsbStatus::Ok;
    return request(to, 0x00, 9, 0, 0);                // SET_CONFIGURATION(0): 장치를 미설정 상태로 되돌린다
}
