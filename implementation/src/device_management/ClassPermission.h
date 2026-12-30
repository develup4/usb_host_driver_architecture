// 문서 4.2.2.17. ClassPermission: OS가 허용한 USB Class를 비트맵으로 보관(CA_19)
#pragma once
#include "../kernel/Kernel.h"
struct UsbClassId { uint8_t base, sub, protocol; bool anySub; };
class ClassPermission {
    uint32_t baseClassBitmap[8], subClassBitmap[256][8], allowProtocolBitmap[8], deniedBitmap[8];
    static void set(uint32_t* m, uint8_t i) { m[i / 32] |= 1u << (i % 32); }
    static bool get(const uint32_t* m, uint8_t i) { return m[i / 32] >> (i % 32) & 1; }
public:
    void clear() { memset(this, 0, sizeof *this); }
    void allow(const UsbClassId& c) { set(baseClassBitmap, c.base); set(allowProtocolBitmap, c.protocol); if (c.anySub) memset(subClassBitmap[c.base], 0xFF, 32); else set(subClassBitmap[c.base], c.sub); }
    void deny(uint8_t base) { set(deniedBitmap, base); }          // CA_20
    bool query(uint8_t base, uint8_t sub) const { if (designOptions.allowAll) return !get(deniedBitmap, base); return get(baseClassBitmap, base) && get(subClassBitmap[base], sub); }
};
