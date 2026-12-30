#include "DeviceConfigurator.h"
#include "../scenario_management/MainThread.h"

namespace {
constexpr uint8_t GET_STATUS = 0, CLEAR_FEATURE = 1, SET_FEATURE = 3, GET_DESCRIPTOR = 6, SET_CONFIGURATION = 9, SET_IDLE = 10;
constexpr uint8_t CLASS_HUB = 9, CLASS_HID = 3;
constexpr uint16_t HUB_PORT_ENABLE = 1, HUB_PORT_RESET = 4, HUB_PORT_POWER = 8, HUB_C_CONNECTION = 16, HUB_C_RESET = 20;
constexpr uint32_t DEBOUNCE_MS = 100;                    // 꽂는 순간의 접점 떨림이 멎기를 기다리는 규격상 시간
uint16_t u16(const uint8_t* p) { return p[0] | p[1] << 8; }
uint8_t config[1024];
}

uint8_t DeviceConfigurator::allocateAddress() {
    if (designOptions.addressList) {
        auto take = [&](uint8_t a) { addressSet[a / 32] |= 1u << (a % 32); return a; };
        while (freedCount) { uint8_t a = freedAddresses[--freedCount]; if (!(addressSet[a / 32] >> (a % 32) & 1)) return take(a); }
        for (uint8_t a = 1; a <= 127; a++) if (!(addressSet[a / 32] >> (a % 32) & 1)) return take(a);
        return 0;
    }
    freedCount = 0;
    for (int n = 0; n < 127; n++) {
        uint8_t a = addressPointer; addressPointer = a == 127 ? 1 : a + 1;
        if (!(addressSet[a / 32] >> (a % 32) & 1)) { addressSet[a / 32] |= 1u << (a % 32); return a; }
    }
    return 0;
}

// ---------------------------------------------------------------- 포트 변화 감지
void DeviceConfigurator::onRootHubChange() {
    int fresh[15], n = 0; uint64_t at[15];
    for (int p = 0; p < hostController.portCount(); p++) {
        PortStatus s = hostController.portStatus(p);
        if (!s.connectChanged && !firstScan) continue;
        uint64_t when = hostController.takePortChangeTime(p);
        // 읽은 표시만 지운다. 안 보였는데도 지우면, 읽기와 지우기 사이에 꽂힌 장치를 영영 놓친다
        if (s.connectChanged) hostController.clearPortChange(p);
        if (rootSlots[p]) { disconnected(rootSlots[p]); rootSlots[p] = nullptr; }
        if (s.connected) { fresh[n] = p; at[n++] = when; }
    }
    firstScan = false;
    for (int i = 0; i < n; i++) {
        // 떨림 대기는 포트마다가 아니라 "꽂힌 시각" 기준이라, 여러 개를 동시에 꽂아도 한 번만 기다린다
        int32_t rest = DEBOUNCE_MS - (int32_t)((uint32_t)(kernel::uptimeUs() - at[i]) / 1000);
        if (rest > 0) kernel::sleepMs(rest);
        if (!hostController.portStatus(fresh[i]).connected) continue;
        rootSlots[fresh[i]] = deviceConfigure({nullptr, fresh[i], fresh[i], false, at[i]});
    }
}

void DeviceConfigurator::onHubChange(uint8_t address) {
    UsbDevice* hub = connectedDevices.find(address);
    if (!hub || hub->removed) return;
    hub->hubEventQueued = false;
    uint64_t at = kernel::uptimeUs();
    uint8_t bits[4]; uint32_t got;                       // 신호는 "뭔가 바뀌었다"는 뜻으로만 쓰고 포트를 직접 확인한다
    for (auto p : hub->streamPipes) if (p) while (p->tryRead(bits, 4, &got)) {}
    int fresh[8], n = 0;
    for (int p = 1; p <= hub->hubPorts; p++) {
        uint8_t st[4];
        if (messagePipe.request(hub->control(), 0xA3, GET_STATUS, 0, p, st, 4) != UsbStatus::Ok) return;
        // 바뀐 표시 5종(연결, 활성, 절전, 과전류, 리셋)을 모두 지워야 허브가 같은 신호를 반복하지 않는다
        for (int b = 0; b < 5; b++) if (st[2] >> b & 1) messagePipe.request(hub->control(), 0x23, CLEAR_FEATURE, HUB_C_CONNECTION + b, p);
        if (!(st[2] & 1)) continue;
        if (hub->childs[p - 1]) { disconnected(hub->childs[p - 1]); hub->childs[p - 1] = nullptr; }
        if (st[0] & 1) fresh[n++] = p;
    }
    if (n) kernel::sleepMs(DEBOUNCE_MS);
    for (int i = 0; i < n; i++) hub->childs[fresh[i] - 1] = deviceConfigure({hub, fresh[i], hub->rootPort, false, at});
}

bool DeviceConfigurator::resetPort(const Port& port, bool& lowSpeed) {
    if (!port.hub) {
        hostController.resetPort(port.port);
        PortStatus s = hostController.portStatus(port.port); lowSpeed = s.lowSpeed;
        kernel::sleepMs(10);
        return s.connected && s.enabled;
    }
    auto hub = port.hub->control(); uint8_t st[4] = {};
    messagePipe.request(hub, 0x23, SET_FEATURE, HUB_PORT_RESET, port.port);
    for (int i = 0; i < 20; i++) {
        kernel::sleepMs(10);
        if (messagePipe.request(hub, 0xA3, GET_STATUS, 0, port.port, st, 4) != UsbStatus::Ok) return false;
        if (st[2] & 0x10) break;
    }
    messagePipe.request(hub, 0x23, CLEAR_FEATURE, HUB_C_RESET, port.port);
    lowSpeed = st[1] & 2; kernel::sleepMs(10);
    return (st[0] & 3) == 3;
}

// 거부하거나 분리한 장치는 여전히 꽂혀 있다. 포트를 꺼두지 않으면 반납한 주소로 계속 대답해 다른 장치와 충돌한다.
void DeviceConfigurator::disablePort(UsbDevice* hub, int port) {
    if (!hub) hostController.disablePort(port);
    else if (!hub->removed) messagePipe.request(hub->control(), 0x23, CLEAR_FEATURE, HUB_PORT_ENABLE, port);
}

// ---------------------------------------------------------------- UC_03: USB Device 연결 (Figure 21)
UsbDevice* DeviceConfigurator::deviceConfigure(const Port& port) {
    UsbDevice* d = nullptr;
    for (auto& x : devices) if (!x.used) { d = &x; break; }
    if (!d) return nullptr;
    memset(d, 0, sizeof *d); d->used = true;
    d->directConnect = !port.hub; d->parent = port.hub; d->parentPort = port.port; d->rootPort = port.rootPort; d->maxPacket0 = 8;
    ResourceGrant grant{}; uint8_t dd[18] = {};
    auto fail = [&](const char* why, bool tellOs) -> UsbDevice* {
        if (tellOs) designStep("03", "x1");
        klog("Config", "port %d: %s", port.port + (port.hub ? 0 : 1), why);
        if (d->streamPipes[0]) { d->streamPipes[0]->release(); d->streamPipes[0]->inUse = false; }
        if (grant.accepted) resourceNegotiator.release(grant.power, grant.bandwidth);
        if (tellOs) os.notifyUnacceptableDevice(u16(dd + 8), u16(dd + 10), why);
        if (d->address) freeAddress(d->address);
        disablePort(port.hub, port.port);
        d->used = false; return nullptr;
    };

    // 1~4. 최소 전력 -> 주소 할당
    designStep("03", "1"); designStep("03", "2");
    messagePipe.supplyMinimumPower(port.hub ? -1 : port.port);
    if (!resetPort(port, d->lowSpeed)) return fail("device did not come up after reset", false);
    if (messagePipe.request({0, 8, d->lowSpeed}, 0x80, GET_DESCRIPTOR, 0x100, 0, dd, 8) != UsbStatus::Ok) return fail("no answer at address 0", false);
    designStep("03", "3");
    d->maxPacket0 = dd[7];
    uint8_t address = allocateAddress();
    if (!address) return fail("all 127 addresses are in use", true);
    UsbStatus st = messagePipe.allocateAddress({0, d->maxPacket0, d->lowSpeed}, address);
    d->address = address;
    if (st != UsbStatus::Ok) return fail("SET_ADDRESS failed", false);
    designStep("03", "4"); designFact("A %u", address);

    // 5. VID, PID
    if (messagePipe.request(d->control(), 0x80, GET_DESCRIPTOR, 0x100, 0, dd, 18) != UsbStatus::Ok) return fail("cannot read VID/PID", false);
    designStep("03", "5");
    Sha1Key key = designOptions.vidPidKey ? DeviceHashSet::makeHash(dd + 8, 4) : DeviceHashSet::makeHash(dd, 18);
    keys[d - devices] = key;
    d->descriptor.vid = u16(dd + 8); d->descriptor.pid = u16(dd + 10);

    // 6. 차단 목록과 연결 이력 확인. 이력은 Flash에서 다 읽힌 뒤에만 믿을 수 있다
    flashController.waitUntilLoaded();
    designStep("03", "6"); designFact("H %02x%02x%02x%02x", key.b[0], key.b[1], key.b[2], key.b[3]);
    if (blacklistSet.contains(key)) return fail("device is on the blacklist", true);
    DeviceHashSet::Entry history; bool allowed = false;
    if (!designOptions.noFastTrack && knownDeviceSet.contains(key, &history)) {
        d->knownDevice = true; d->descriptor = history.descriptor; memcpy(d->product, history.product, 32);
        allowed = classPermission.query(d->descriptor.usbClass, d->descriptor.subClass);
    } else {
        designStep("03", "6-1");
        if (readFullDescriptor(*d, dd, allowed) != UsbStatus::Ok) return fail("cannot read configuration", false);
        designStep("03", "6-2");
        readProductName(*d, dd[15]);
        designStep("03", "6-3");
    }
    if (!allowed) return fail("USB class is not allowed by OS", true);

    // 7~8. 리소스 협상 -> 협상된 전력 공급(SET_CONFIGURATION이 "이제 요구한 만큼 써도 된다"는 신호)
    // 자체 전원 허브에 꽂힌 장치는 노트북이 아니라 허브의 전력을 쓴다
    d->chargedPower = port.hub && port.hub->descriptor.selfPowered ? 0 : d->descriptor.requiredPower;
    grant = resourceNegotiator.negotiate(d->chargedPower, d->descriptor.requiredBandwidth);
    designStep("03", "7"); designFact("R %u %u", d->descriptor.requiredPower, d->descriptor.requiredBandwidth);
    if (!grant.accepted) return fail(grant.power < d->chargedPower ? "not enough power" : "not enough bandwidth", true);
    if (messagePipe.request(d->control(), 0x00, SET_CONFIGURATION, d->descriptor.configurationValue, 0) != UsbStatus::Ok) return fail("SET_CONFIGURATION failed", false);
    if (d->descriptor.usbClass == CLASS_HID) messagePipe.request(d->control(), 0x21, SET_IDLE, 0, d->descriptor.interfaceNumber);

    designStep("03", "8");
    // 9~12. LED -> Stream Pipe -> 이력 저장 -> OS 통보
    if (!makeStreamPipe(*d)) return fail("no pipe available", true);
    if (d->directConnect) { led.on(d->rootPort); designStep("03", "9"); } else designStep("03", "x2");
    designStep("03", "10"); designFact("P %d", pipeBufferPool.lent());
    connectedDevices.addDevice(d);
    if (!d->knownDevice) { knownDeviceSet.add(key, d->descriptor, d->product); knownDeviceSet.persist(); designStep("03", "11"); }
    d->setupTimeUs = (uint32_t)(kernel::uptimeUs() - port.pluggedAtUs);
    klog("Config", "addr %u ready in %u ms%s: %04x:%04x class %02x \"%s\" %u mA", d->address, d->setupTimeUs / 1000,
         d->knownDevice ? " (known device, fast track)" : "", d->descriptor.vid, d->descriptor.pid, d->descriptor.usbClass, d->product, d->descriptor.requiredPower);
    designStep("03", "12");
    os.notifyNewConnectedDevice(d->address);
    if (d->descriptor.usbClass == CLASS_HUB) startHub(*d);
    return d;
}

UsbStatus DeviceConfigurator::readFullDescriptor(UsbDevice& d, const uint8_t* dd, bool& allowed) {
    UsbStatus s = messagePipe.request(d.control(), 0x80, GET_DESCRIPTOR, 0x200, 0, config, 9);
    if (s != UsbStatus::Ok) return s;
    uint32_t total = u16(config + 2), got = 0; if (total > sizeof config) total = sizeof config;
    s = messagePipe.request(d.control(), 0x80, GET_DESCRIPTOR, 0x200, 0, config, total, &got);
    if (s != UsbStatus::Ok) return s;
    auto& r = d.descriptor; r.configurationValue = config[5]; r.requiredPower = config[8] * 2; r.selfPowered = config[7] & 0x40;
    r.usbClass = dd[4]; r.subClass = dd[5]; r.protocol = dd[6];
    bool inside = false;
    // 디스크립터는 [길이, 종류, 내용...]이 이어진 목록. 허용된 첫 인터페이스를 고르고 그 엔드포인트를 모은다
    for (uint32_t i = 0; i + 2 <= got && config[i] >= 2 && i + config[i] <= got; i += config[i]) {
        const uint8_t* p = config + i;
        if (p[1] == 4 && p[0] >= 9) {
            if (allowed) { inside = false; continue; }
            r.usbClass = p[5]; r.subClass = p[6]; r.protocol = p[7]; r.interfaceNumber = p[2];
            allowed = inside = p[3] == 0 && classPermission.query(p[5], p[6]);
        } else if (p[1] == 5 && p[0] >= 7 && inside && r.endpointCount < 4) {
            auto& e = r.endpoints[r.endpointCount++];
            e = {p[2], (uint8_t)(p[3] & 3), p[6] ? p[6] : (uint8_t)1, (uint16_t)(u16(p + 4) & 0x7FF)};
            if (e.type == 3) r.requiredBandwidth += (13 * 8 + e.maxPacket * 8 * 7 / 6) / (e.interval < 32 ? e.interval : 32);
        }
    }
    return UsbStatus::Ok;
}
void DeviceConfigurator::readProductName(UsbDevice& d, uint8_t index) {
    uint8_t s[64]; uint32_t got = 0;
    if (!index || messagePipe.request(d.control(), 0x80, GET_DESCRIPTOR, 0x300 | index, 0x409, s, sizeof s, &got) != UsbStatus::Ok) return;
    if (got > s[0]) got = s[0];
    for (uint32_t i = 2, n = 0; i + 1 < got && n < 31; i += 2) d.product[n++] = s[i + 1] || s[i] < 32 || s[i] > 126 ? '?' : s[i];
}

bool DeviceConfigurator::makeStreamPipe(UsbDevice& d) {
    const UsbDeviceDescriptor::Endpoint *in = nullptr, *out = nullptr;
    for (int i = 0; i < d.descriptor.endpointCount; i++) {
        auto& e = d.descriptor.endpoints[i];
        if (!TransferType::of((EndpointType)e.type)) continue;
        if (e.address & 0x80) { if (!in) in = &e; } else if (!out && (!in || in->type == e.type)) out = &e;
    }
    if (!in && !out) return true;                         // 데이터 통로가 필요 없는 장치
    if (in && out && in->type != out->type) out = nullptr;
    auto main = in ? in : out;
    for (auto& p : pipes) {
        if (p.inUse) continue;
        if (!p.open(hostController, led, pipeBufferPool, TransferType::of((EndpointType)main->type), d.descriptor.usbClass == CLASS_HUB ? -1 : d.rootPort,
                    d.address, d.lowSpeed, in ? in->address : 0, out ? out->address : 0, in ? in->maxPacket : 0, out ? out->maxPacket : 0, main->interval)) return false;
        p.inUse = true; d.streamPipes[0] = &p;
        d.owner = this;
        // 벌크 데이터는 OS가 요청해서 받는 것이라 따로 알리지 않는다
        if (p.transferType()->continuousRead()) p.onReadable([](void* a) { auto dev = (UsbDevice*)a; dev->owner->dataArrived(*dev); }, &d);
        return true;
    }
    return false;
}

// 전송 스레드에서 불린다. 허브의 신호는 드라이버가, 나머지는 OS가 처리한다.
void DeviceConfigurator::dataArrived(UsbDevice& d) {
    if (d.descriptor.usbClass == CLASS_HUB) { if (!d.hubEventQueued) { d.hubEventQueued = true; mainThread.post({MainEvent::HubChange, d.address, false}); } }
    else os.notifyReadable(d.address);
}

bool DeviceConfigurator::startHub(UsbDevice& hub) {
    uint8_t h[16];
    if (messagePipe.request(hub.control(), 0xA0, GET_DESCRIPTOR, 0x2900, 0, h, sizeof h) != UsbStatus::Ok) return false;
    hub.hubPorts = h[2] > UsbDevice::MAX_CHILDS ? UsbDevice::MAX_CHILDS : h[2]; hub.hubPowerDelay = h[5];
    for (int p = 1; p <= hub.hubPorts; p++) messagePipe.request(hub.control(), 0x23, SET_FEATURE, HUB_PORT_POWER, p);
    kernel::sleepMs(hub.hubPowerDelay * 2);
    klog("Config", "hub addr %u has %u ports", hub.address, hub.hubPorts);
    mainThread.post({MainEvent::HubChange, hub.address, false});
    return true;
}

// ---------------------------------------------------------------- UC_04 / UC_05: 연결 해제
void DeviceConfigurator::disconnected(UsbDevice* d) {
    if (!d || d->removed) return;
    d->removed = true;
    designStep("05", "1");
    for (auto p : d->streamPipes) if (p) p->abort();
    for (auto& c : d->childs) if (c) { disconnected(c); c = nullptr; }   // 허브가 빠지면 자식도 함께
    designStep("05", "2");
    os.notifyDisconnectedDevice(d->address);                             // OS가 남은 데이터를 읽고 release를 부른다
}
void DeviceConfigurator::release(uint8_t address, bool graceful) {
    UsbDevice* d = connectedDevices.find(address);
    if (!d) return;
    if (!d->removed) {
        for (auto& c : d->childs) if (c) { uint8_t a = c->address; c = nullptr; release(a, graceful); }
        designStep("04", "2");
        UsbStatus s = messagePipe.releaseDevice(d->control(), graceful);
        klog("Config", "addr %u detach requested (%s)", address, graceful ? toString(s) : "immediate");
        disablePort(d->parent, d->parentPort);
        if (!d->parent) { if (rootSlots[d->parentPort] == d) rootSlots[d->parentPort] = nullptr; }
        else if (d->parent->childs[d->parentPort - 1] == d) d->parent->childs[d->parentPort - 1] = nullptr;
    }
    destroy(d);
}
void DeviceConfigurator::destroy(UsbDevice* d) {
    const char* uc = d->removed ? "05" : "04"; auto step = [&](const char* s4, const char* s5) { designStep(uc, d->removed ? s5 : s4); };
    connectedDevices.removeDevice(d->address);
    for (auto& p : d->streamPipes) if (p) { p->release(); p->inUse = false; p = nullptr; }
    step("3", "4");
    if (d->directConnect) { if (!rootSlots[d->rootPort]) led.off(d->rootPort); step("4", "5"); } else step("x2", "x1");
    resourceNegotiator.release(d->chargedPower, d->descriptor.requiredBandwidth);
    freeAddress(d->address);
    klog("Config", "addr %u released, %d device(s) left, %d pipe buffer(s) lent", d->address, connectedDevices.size(), pipeBufferPool.lent());
    step("5", "6"); designFact("P %d", pipeBufferPool.lent());
    d->used = false;
}
void DeviceConfigurator::releaseAll() {
    bool any = true;
    while (any) { any = false; uint8_t a = 0; connectedDevices.visit([&](UsbDevice& d) { a = d.address; any = true; }); if (any) release(a, true); }
}
void DeviceConfigurator::denyClassOf(uint8_t address) {
    if (UsbDevice* d = connectedDevices.find(address)) { classPermission.deny(d->descriptor.usbClass); mainThread.post({MainEvent::Release, address, false}); }
}
bool DeviceConfigurator::addToBlacklist(uint8_t address) {
    UsbDevice* d = connectedDevices.find(address); if (!d) return false;
    blacklistSet.add(keys[d - devices], d->descriptor, d->product); blacklistSet.persist();
    return true;
}
