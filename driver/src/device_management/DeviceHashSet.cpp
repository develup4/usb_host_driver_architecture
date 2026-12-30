#include "DeviceHashSet.h"

void DeviceHashSet::add(const Sha1Key& k, const UsbDeviceDescriptor& d, const char* product) {
    if (contains(k)) return;
    IrqLock l; int start = k.b[0] % CAPACITY, i = -1;
    for (int n = 0; n < CAPACITY && i < 0; n++) if (!hashSet[(start + n) % CAPACITY].used) i = (start + n) % CAPACITY;
    if (i < 0) i = victim++ % CAPACITY;               // 가득 차면 오래된 자리부터 재사용
    hashSet[i].key = k; hashSet[i].descriptor = d; hashSet[i].used = true;
    memset(hashSet[i].product, 0, 32); for (int n = 0; n < 31 && product[n]; n++) hashSet[i].product[n] = product[n];
}
bool DeviceHashSet::contains(const Sha1Key& k, Entry* out) {
    IrqLock l; int start = k.b[0] % CAPACITY;
    for (int n = 0; n < CAPACITY; n++) { auto& e = hashSet[(start + n) % CAPACITY]; if (e.used && e.key == k) { if (out) *out = e; return true; } }
    return false;
}
Sha1Key DeviceHashSet::makeHash(const void* data, uint32_t len) {   // len <= 55
    uint8_t m[64] = {}; memcpy(m, data, len); m[len] = 0x80; m[62] = len * 8 >> 8; m[63] = len * 8;
    uint32_t w[80], h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    auto rol = [](uint32_t v, int n) { return v << n | v >> (32 - n); };
    for (int i = 0; i < 16; i++) w[i] = m[i * 4] << 24 | m[i * 4 + 1] << 16 | m[i * 4 + 2] << 8 | m[i * 4 + 3];
    for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
        uint32_t k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
        uint32_t t = rol(a, 5) + f + e + k + w[i]; e = d; d = c; c = rol(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    Sha1Key r; for (int i = 0; i < 20; i++) r.b[i] = h[i / 4] >> (24 - i % 4 * 8);
    return r;
}
