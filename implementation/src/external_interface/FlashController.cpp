#include "FlashController.h"
#include "../device_management/DeviceHashSet.h"

namespace { constexpr uint32_t MAGIC = 0x42535546; uint8_t sector[512]; }  // "FUSB"

// 에뮬레이터의 작은 IDE 디스크를 Flash 칩 대신 쓴다.
bool FlashController::transferSector(uint32_t lba, void* data, bool wr) {
    auto ready = [](uint8_t need) { uint32_t end = kernel::uptimeMs() + 500; for (;;) { uint8_t s = inb(0x1F7); if (s == 0xFF || s == 0) return false; if (!(s & 0x80) && (s & 1)) return false; if (!(s & 0x80) && (s & need) == need) return true; if ((int32_t)(kernel::uptimeMs() - end) > 0) return false; } };
    outb(0x3F6, 2); outb(0x1F6, 0xE0 | (lba >> 24 & 15));
    if (!ready(0x40)) return false;
    outb(0x1F2, 1); outb(0x1F3, lba); outb(0x1F4, lba >> 8); outb(0x1F5, lba >> 16); outb(0x1F7, wr ? 0x30 : 0x20);
    if (!ready(8)) return false;
    auto w = (uint16_t*)data;
    for (int i = 0; i < 256; i++) if (wr) outw(0x1F0, w[i]); else w[i] = inw(0x1F0);
    if (wr) { if (!ready(0x40)) return false; outb(0x1F7, 0xE7); return ready(0x40); }
    return true;
}
void FlashController::start() {
    kernel::createThread("FlashController", 3, [](void* p) {
        auto f = (FlashController*)p;
        f->read(); f->loaded = true; f->ready.post();
        for (;;) { f->work.wait(); if (f->writeRequested) { f->writeRequested = false; f->write(); } }
    }, this);
}
void FlashController::flush() { for (int i = 0; i < 100 && writeRequested; i++) kernel::sleepMs(5); kernel::sleepMs(20); }

void FlashController::read() {
    for (int s = 0; s < setCount; s++) {
        uint32_t base = 1 + s * 64;
        if (!transferSector(base, sector, false)) { klog("Flash", "no flash device; history will not persist"); return; }
        auto h = (uint32_t*)sector; uint32_t n = h[1];
        if (h[0] != MAGIC || h[2] != sizeof(DeviceHashSet::Entry) || n > DeviceHashSet::CAPACITY) continue;
        for (uint32_t i = 0; i < n; i++) if (transferSector(base + 1 + i, sector, false)) sets[s]->load(*(DeviceHashSet::Entry*)sector);
        klog("Flash", "loaded %u entries into %s", n, sets[s]->name);
    }
}
void FlashController::write() {
    for (int s = 0; s < setCount; s++) {
        uint32_t base = 1 + s * 64, n = 0;
        for (int i = 0; i < DeviceHashSet::CAPACITY; i++) {
            memset(sector, 0, 512);
            if (sets[s]->copyAt(i, *(DeviceHashSet::Entry*)sector)) transferSector(base + 1 + n++, sector, true);
        }
        memset(sector, 0, 512); auto h = (uint32_t*)sector; h[0] = MAGIC; h[1] = n; h[2] = sizeof(DeviceHashSet::Entry);
        if (!transferSector(base, sector, true)) { klog("Flash", "write failed"); return; }
    }
}
