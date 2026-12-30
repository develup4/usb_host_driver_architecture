// 문서 4.2.2.3. DeviceHashMap: 지금 연결된 장치들.
// 설계는 VID+PID를 키로 쓰지만, 같은 모델 두 개를 꽂으면 키가 겹친다. 그래서 유일한 값인 주소를 키로 쓴다.
#pragma once
#include "UsbDevice.h"

class DeviceHashMap {
    static constexpr int BUCKETS = 32;
    UsbDevice* hashMap[BUCKETS]; UsbDevice* first = nullptr; int count = 0;
public:
    void addDevice(UsbDevice* d) {
        IrqLock l; auto& b = hashMap[d->address % BUCKETS]; d->nextInBucket = b; b = d;
        d->nextInList = first; first = d; count++;      // 순회용 목록(부록 F3.2)
    }
    UsbDevice* find(uint8_t address) { IrqLock l; for (auto d = hashMap[address % BUCKETS]; d; d = d->nextInBucket) if (d->address == address) return d; return nullptr; }
    void removeDevice(uint8_t address) {
        IrqLock l; UsbDevice* d = find(address); if (!d) return;
        auto p = &hashMap[address % BUCKETS]; while (*p != d) p = &(*p)->nextInBucket; *p = d->nextInBucket;
        p = &first; while (*p != d) p = &(*p)->nextInList; *p = d->nextInList; count--;
    }
    template <typename F> void visit(F visitor) { for (auto d = first; d;) { auto n = d->nextInList; visitor(*d); d = n; } }
    int size() const { return count; }
};
