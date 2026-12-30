// USB 메모리(Mass Storage Class, Bulk-Only Transport)를 쓰는 Client SW. 드라이버의 StreamPipe만 사용한다.
#pragma once
#include "../external_interface/OperationSystemAdapter.h"

class MassStorage {
    OperationSystemAdapter& driver; UsbDevice& device; StreamPipe& pipe;
    static uint32_t nextTag;
    UsbStatus recover();
public:
    uint32_t blockCount = 0, blockSize = 512;
    MassStorage(OperationSystemAdapter& o, UsbDevice& d) : driver(o), device(d), pipe(*d.streamPipes[0]) {}
    // SCSI 명령 하나 = 명령서(CBW 31바이트) -> 데이터 -> 결과표(CSW 13바이트)
    bool command(const uint8_t* cdb, int cdbLength, void* data, uint32_t length, bool toHost);
    bool open();
    bool read(uint32_t lba, uint32_t blocks, void* buffer);
    bool write(uint32_t lba, uint32_t blocks, const void* buffer);
};
