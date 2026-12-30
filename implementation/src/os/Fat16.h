// USB 메모리 안의 파일을 읽고 쓰기 위한 최소한의 FAT16 (루트 폴더, 8.3 이름만)
#pragma once
#include "MassStorage.h"
class Fat16 {
    MassStorage& disk; uint32_t partition = 0, fatStart, fatSize, rootStart, rootSectors, dataStart, clusters; uint8_t perCluster, fatCopies;
    struct __attribute__((packed)) Entry { char name[11]; uint8_t attr, r[14]; uint16_t cluster; uint32_t size; };
    uint16_t* fat(); bool locate(const char* name, uint32_t& sector, int& index, Entry& e, bool wantFree); bool flushFat();
public:
    explicit Fat16(MassStorage& d) : disk(d) {}
    bool mount();
    void list();
    int read(const char* name, void* buffer, uint32_t capacity);        // 바이트 수, 실패하면 -1
    bool write(const char* name, const void* data, uint32_t length);    // 새 파일만
};
