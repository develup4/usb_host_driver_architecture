#include "MassStorage.h"
uint32_t MassStorage::nextTag = 1;
namespace {
struct __attribute__((packed)) Cbw { uint32_t signature, tag, dataLength; uint8_t flags, lun, cdbLength, cdb[16]; };
struct __attribute__((packed)) Csw { uint32_t signature, tag, residue; uint8_t status; };
uint32_t be32(const uint8_t* p) { return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
}
UsbStatus MassStorage::recover() {                       // 규격의 Reset Recovery
    if (device.removed) return UsbStatus::NoResponse;
    UsbStatus s = driver.control().request(device.control(), 0x21, 0xFF, 0, device.descriptor.interfaceNumber);
    if (s != UsbStatus::Ok) return s;
    const uint8_t both[2] = {pipe.inEndpoint(), pipe.outEndpoint()};
    for (uint8_t ep : both) { driver.control().request(device.control(), 0x02, 1, 0, ep); pipe.clearHalt(ep & 0x80); }
    return s;
}
bool MassStorage::command(const uint8_t* cdb, int n, void* data, uint32_t len, bool toHost) {
    if (device.removed) return false;
    Cbw cbw = {0x43425355, nextTag++, len, (uint8_t)(toHost ? 0x80 : 0), 0, (uint8_t)n, {}};
    memcpy(cbw.cdb, cdb, n);
    if (pipe.write(&cbw, sizeof cbw) != UsbStatus::Ok) { recover(); return false; }
    if (len) {
        UsbStatus s = toHost ? pipe.read(data, len, nullptr) : pipe.write(data, len);
        if (s == UsbStatus::Stall) {                     // 장치가 데이터 단계를 거절: 막힌 곳만 풀고 결과표를 읽는다
            uint8_t ep = toHost ? pipe.inEndpoint() : pipe.outEndpoint();
            driver.control().request(device.control(), 0x02, 1, 0, ep); pipe.clearHalt(toHost);
        } else if (s != UsbStatus::Ok) { recover(); return false; }
    }
    Csw csw = {}; uint32_t got = 0;
    UsbStatus s = pipe.read(&csw, sizeof csw, &got);
    if (s == UsbStatus::Stall) { driver.control().request(device.control(), 0x02, 1, 0, pipe.inEndpoint()); pipe.clearHalt(true); s = pipe.read(&csw, sizeof csw, &got); }
    if (s != UsbStatus::Ok || got != 13 || csw.signature != 0x53425355 || csw.tag != cbw.tag || csw.status == 2) { recover(); return false; }
    return csw.status == 0;
}
bool MassStorage::open() {
    uint8_t ready[6] = {0x00}, cap[8], readCapacity[10] = {0x25}, sense[18], requestSense[6] = {0x03, 0, 0, 0, 18};
    bool ok = false;
    for (int i = 0; i < 5 && !(ok = command(ready, 6, nullptr, 0, false)); i++) { if (device.removed) return false; command(requestSense, 6, sense, 18, true); kernel::sleepMs(20); }
    if (!ok || !command(readCapacity, 10, cap, 8, true)) return false;
    blockCount = be32(cap) + 1; blockSize = be32(cap + 4);
    return blockSize == 512;
}
bool MassStorage::read(uint32_t lba, uint32_t n, void* b) {
    uint8_t c[10] = {0x28, 0, (uint8_t)(lba >> 24), (uint8_t)(lba >> 16), (uint8_t)(lba >> 8), (uint8_t)lba, 0, (uint8_t)(n >> 8), (uint8_t)n, 0};
    return command(c, 10, b, n * 512, true);
}
bool MassStorage::write(uint32_t lba, uint32_t n, const void* b) {
    uint8_t c[10] = {0x2A, 0, (uint8_t)(lba >> 24), (uint8_t)(lba >> 16), (uint8_t)(lba >> 8), (uint8_t)lba, 0, (uint8_t)(n >> 8), (uint8_t)n, 0};
    return command(c, 10, (void*)b, n * 512, false);
}
