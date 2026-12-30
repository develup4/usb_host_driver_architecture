// 문서 4.2.2.10 / 11: 연결된 장치 하나의 정보
#pragma once
#include "../transfer_management/MessagePipe.h"
#include "../transfer_management/StreamPipe.h"

class DeviceConfigurator;

struct UsbDeviceDescriptor {
    uint16_t vid, pid;
    uint8_t usbClass, subClass, protocol;      // 문서의 "class". 실제로는 인터페이스 쪽에 적혀 있다
    uint8_t interfaceNumber, configurationValue, endpointCount;
    bool selfPowered;                          // 자기 전원이 따로 있는 장치(어댑터 달린 허브 등)
    uint16_t requiredPower;                    // mA
    uint16_t requiredBandwidth;                // 1ms당 비트 (주기 전송만)
    struct Endpoint { uint8_t address, type, interval; uint16_t maxPacket; } endpoints[4];
};

struct UsbDevice {
    static constexpr int MAX_PIPES = 2, MAX_CHILDS = 8;
    uint8_t address;
    UsbDeviceDescriptor descriptor;
    char product[32];
    bool directConnect, lowSpeed, knownDevice, removed;
    int rootPort;                              // LED 위치. 허브 밑의 장치는 조상 포트의 번호
    UsbDevice* parent; int parentPort;
    UsbDevice* childs[MAX_CHILDS];
    StreamPipe* streamPipes[MAX_PIPES];
    uint32_t chargedPower;                     // 노트북 쪽 전력에서 실제로 차감한 양
    uint16_t maxPacket0;
    uint8_t hubPorts, hubPowerDelay; volatile bool hubEventQueued;
    uint32_t setupTimeUs;                      // NFR_01 측정값
    UsbDevice* nextInBucket; UsbDevice* nextInList;
    DeviceConfigurator* owner;
    bool used;
    ControlTarget control() const { return {address, maxPacket0, lowSpeed}; }
};
