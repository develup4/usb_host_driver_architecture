#include "Fat16.h"
namespace {
alignas(4) uint8_t sector[512]; alignas(4) uint8_t fatCache[256 * 512];
void toName83(const char* s, char* o) {
    memset(o, ' ', 11); int i = 0;
    for (; *s && *s != '.'; s++) if (i < 8) o[i++] = *s >= 'a' && *s <= 'z' ? *s - 32 : *s;
    if (*s == '.') { s++; for (i = 8; *s && i < 11; s++) o[i++] = *s >= 'a' && *s <= 'z' ? *s - 32 : *s; }
}
uint16_t u16(int o) { return sector[o] | sector[o + 1] << 8; }
}
uint16_t* Fat16::fat() { return (uint16_t*)fatCache; }
bool Fat16::mount() {
    if (!disk.read(0, 1, sector) || u16(510) != 0xAA55) return false;
    if (memcmp(sector + 54, "FAT16", 5)) {                            // 파티션 표가 있으면 첫 파티션으로
        partition = u16(454) | u16(456) << 16;
        if (!partition || !disk.read(partition, 1, sector) || memcmp(sector + 54, "FAT16", 5)) return false;
    }
    if (u16(11) != 512) return false;
    perCluster = sector[13]; fatCopies = sector[16]; fatSize = u16(22);
    uint32_t total = u16(19) ? u16(19) : u16(32) | u16(34) << 16;
    fatStart = partition + u16(14); rootStart = fatStart + fatCopies * fatSize; rootSectors = u16(17) / 16;
    dataStart = rootStart + rootSectors;
    if (!perCluster || fatSize > 256) return false;
    clusters = (total - (dataStart - partition)) / perCluster;
    for (uint32_t i = 0; i < fatSize; i += 64) if (!disk.read(fatStart + i, fatSize - i < 64 ? fatSize - i : 64, fatCache + i * 512)) return false;
    return true;
}
bool Fat16::flushFat() {
    for (int c = 0; c < fatCopies; c++) for (uint32_t i = 0; i < fatSize; i += 64)
        if (!disk.write(fatStart + c * fatSize + i, fatSize - i < 64 ? fatSize - i : 64, fatCache + i * 512)) return false;
    return true;
}
void Fat16::list() {
    for (uint32_t s = 0; s < rootSectors; s++) {
        if (!disk.read(rootStart + s, 1, sector)) return;
        for (auto e = (Entry*)sector; e < (Entry*)(sector + 512); e++) {
            if (!e->name[0]) return;
            if ((uint8_t)e->name[0] == 0xE5 || (e->attr & 0x08)) continue;
            char n[13]; int k = 0;
            for (int i = 0; i < 8 && e->name[i] != ' '; i++) n[k++] = e->name[i];
            if (e->name[8] != ' ') { n[k++] = '.'; for (int i = 8; i < 11 && e->name[i] != ' '; i++) n[k++] = e->name[i]; }
            n[k] = 0; kprintf("  %-12s %8u bytes%s\n", n, e->size, e->attr & 0x10 ? " <DIR>" : "");
        }
    }
}
bool Fat16::locate(const char* name, uint32_t& sec, int& idx, Entry& out, bool wantFree) {
    char want[11]; toName83(name, want);
    for (sec = rootStart; sec < rootStart + rootSectors; sec++) {
        if (!disk.read(sec, 1, sector)) return false;
        auto e = (Entry*)sector;
        for (idx = 0; idx < 16; idx++) {
            bool end = !e[idx].name[0], gone = (uint8_t)e[idx].name[0] == 0xE5;
            if (wantFree) { if (end || gone) return true; continue; }
            if (end) return false;
            if (!gone && !(e[idx].attr & 0x18) && !memcmp(e[idx].name, want, 11)) { out = e[idx]; return true; }
        }
    }
    return false;
}
int Fat16::read(const char* name, void* buf, uint32_t cap) {
    uint32_t s; int i; Entry e;
    if (!locate(name, s, i, e, false) || ((e.size + 511) & ~511u) > cap) return -1;
    uint32_t c = e.cluster, done = 0;
    while (done < e.size && c >= 2 && c < clusters + 2) {
        uint32_t run = 1;                                            // 이어진 클러스터는 한 번에(최대 64KB)
        while (fat()[c + run - 1] == c + run && (run + 1) * perCluster <= 128 && done + run * perCluster * 512 < e.size) run++;
        uint32_t n = run * perCluster, need = (e.size - done + 511) / 512; if (n > need) n = need;
        if (!disk.read(dataStart + (c - 2) * perCluster, n, (uint8_t*)buf + done)) return -1;
        done += n * 512; c = fat()[c + run - 1];
    }
    return done >= e.size ? (int)e.size : -1;
}
bool Fat16::write(const char* name, const void* data, uint32_t len) {
    uint32_t s; int i; Entry e;
    if (locate(name, s, i, e, false)) return false;
    uint32_t bytes = perCluster * 512, need = (len + bytes - 1) / bytes, first = 0, prev = 0, done = 0, freeCount = 0;
    for (uint32_t c = 2; c < clusters + 2; c++) freeCount += !fat()[c];
    if (freeCount < need || !len) return false;
    static uint8_t last[128 * 512];
    for (uint32_t c = 2; done < need; c++) {
        if (fat()[c]) continue;
        uint32_t off = done * bytes, n = len - off < bytes ? len - off : bytes; const void* src = (const uint8_t*)data + off;
        if (n % 512) { memset(last, 0, bytes); memcpy(last, src, n); src = last; }
        if (!disk.write(dataStart + (c - 2) * perCluster, (n + 511) / 512, src)) return false;
        if (prev) fat()[prev] = c; else first = c;
        fat()[c] = 0xFFFF; prev = c; done++;
    }
    if (!flushFat() || !locate(name, s, i, e, true)) return false;   // 데이터 -> FAT -> 폴더 순서라 도중에 뽑혀도 기존 파일은 안전
    auto n = (Entry*)sector + i; memset(n, 0, 32); toName83(name, n->name); n->attr = 0x20; n->cluster = first; n->size = len;
    n->r[12] = 0x21; n->r[13] = 0x5D;
    return disk.write(s, 1, sector);
}
