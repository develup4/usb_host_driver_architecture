// 문서 4.2.2.4. DeviceHashSet: Known Device와 Blacklist. SHA-1 키, Flash에 영속 저장.
#pragma once
#include "../external_interface/FlashController.h"
#include "UsbDevice.h"

struct Sha1Key { uint8_t b[20]; bool operator==(const Sha1Key& o) const { return !memcmp(b, o.b, 20); } };

class DeviceHashSet {
public:
    static constexpr int CAPACITY = 32;
    struct Entry { Sha1Key key; bool used; UsbDeviceDescriptor descriptor; char product[32]; };
    const char* name;
    DeviceHashSet(const char* n, FlashController& f) : name(n), flashController(f) { f.attach(this); }
    void add(const Sha1Key&, const UsbDeviceDescriptor&, const char* product);
    bool contains(const Sha1Key&, Entry* out = nullptr);
    void load(const Entry& e) { add(e.key, e.descriptor, e.product); }
    bool copyAt(int i, Entry& o) { IrqLock l; if (!hashSet[i].used) return false; o = hashSet[i]; return true; }
    void persist() { flashController.requestWrite(); }
    // 설계는 VID+PID만 섞지만, 그러면 PID를 공유하는 키보드와 마우스를 구분하지 못한다. 장치 디스크립터 18바이트 전체를 쓴다.
    static Sha1Key makeHash(const void* deviceDescriptor, uint32_t length);
private:
    Entry hashSet[CAPACITY]; int victim = 0;
    FlashController& flashController;
};
