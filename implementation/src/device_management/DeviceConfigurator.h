// 문서 4.2.2.1. DeviceConfigurator: 장치가 꽂혔을 때의 전체 시나리오(Enumeration)를 관장한다.
#pragma once
#include "../external_interface/OperationSystemAdapter.h"
#include "../resource_management/Resource.h"
#include "ClassPermission.h"
#include "DeviceHashMap.h"
#include "DeviceHashSet.h"

class DeviceConfigurator {
public:
    DeviceConfigurator(HostControllerAdapter& h, MessagePipe& m, PipeBufferPool& p, LedControllerAdapter& l, FlashController& f,
                       ClassPermission& c, ResourceNegotiator& r, OperationSystemAdapter& o, MainThread& t, DeviceHashSet& known, DeviceHashSet& black)
        : hostController(h), messagePipe(m), pipeBufferPool(p), led(l), flashController(f), classPermission(c), resourceNegotiator(r),
          os(o), mainThread(t), knownDeviceSet(known), blacklistSet(black) {}
    void onRootHubChange();
    void onHubChange(uint8_t hubAddress);
    void release(uint8_t address, bool graceful);       // UC_04, 그리고 UC_05의 마지막 단계
    void releaseAll();
    bool addToBlacklist(uint8_t address);
    void denyClassOf(uint8_t address);                  // CA_20: 연결한 뒤에야 거부가 정해졌을 때

    DeviceHashMap connectedDevices;
    DeviceHashSet& knownDevices() { return knownDeviceSet; }
private:
    struct Port { UsbDevice* hub; int port; int rootPort; bool lowSpeed; uint64_t pluggedAtUs; };  // hub가 없으면 루트 허브
    HostControllerAdapter& hostController; MessagePipe& messagePipe; PipeBufferPool& pipeBufferPool; LedControllerAdapter& led;
    FlashController& flashController; ClassPermission& classPermission; ResourceNegotiator& resourceNegotiator;
    OperationSystemAdapter& os; MainThread& mainThread;
    DeviceHashSet& knownDeviceSet; DeviceHashSet& blacklistSet;

    static constexpr int MAX_DEVICES = 128, MAX_PIPES = 128;   // 128번째는 주소를 못 받고 거절되는 자리
    UsbDevice devices[MAX_DEVICES]; StreamPipe pipes[MAX_PIPES]; Sha1Key keys[MAX_DEVICES];
    UsbDevice* rootSlots[15];
    uint32_t addressSet[4]; uint8_t addressPointer = 1;
    bool firstScan = true;

    uint8_t allocateAddress();                          // 1~127 라운드 로빈(CA_11)
    uint8_t freedAddresses[127]; int freedCount = 0;    // CA_12 비교용
    void freeAddress(uint8_t a) { addressSet[a / 32] &= ~(1u << (a % 32)); if (freedCount < 127) freedAddresses[freedCount++] = a; }
    UsbDevice* deviceConfigure(const Port&);
    bool resetPort(const Port&, bool& lowSpeed);
    void disablePort(UsbDevice* hub, int port);
    void dataArrived(UsbDevice&);
    UsbStatus readFullDescriptor(UsbDevice&, const uint8_t* deviceDescriptor, bool& classAllowed);
    void readProductName(UsbDevice&, uint8_t stringIndex);
    bool makeStreamPipe(UsbDevice&);
    bool startHub(UsbDevice&);
    void disconnected(UsbDevice*);
    void destroy(UsbDevice*);
};
template <typename F> void OperationSystemAdapter::requestUsbDeviceInfo(F v) { deviceConfigurator->connectedDevices.visit(v); }
