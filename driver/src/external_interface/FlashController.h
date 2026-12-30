// 문서 4.2.2.5. FlashController: 전원이 꺼져도 남는 저장소. 별도 스레드에서 읽고 쓴다(3.1.4).
#pragma once
#include "../kernel/Kernel.h"

class DeviceHashSet;
class FlashController {
    static constexpr int MAX_SETS = 2;
    DeviceHashSet* sets[MAX_SETS]; int setCount = 0;
    Semaphore work, ready; volatile bool loaded = false, writeRequested = false;
    bool transferSector(uint32_t lba, void* data, bool write);
    void read();
    void write();
public:
    void attach(DeviceHashSet* s) { sets[setCount++] = s; }
    void start();
    void waitUntilLoaded() { if (!loaded) { ready.wait(2000); ready.post(); } }
    void requestWrite() { writeRequested = true; work.post(); }
    void flush();
};
