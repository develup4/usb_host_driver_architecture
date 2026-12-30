// HostControllerAdapter의 실제 구현: OHCI(USB 1.1, 12Mbps) 컨트롤러의 레지스터를 직접 다룬다.
#pragma once
#include "HostControllerAdapter.h"

class OhciHostController : public HostControllerAdapter {
public:
    bool start(PortEvent, void*) override;
    void stop() override;
    const char* name() override { return "OHCI (USB 1.1)"; }
    int portCount() override { return ports; }
    PortStatus portStatus(int) override;
    void clearPortChange(int) override;
    uint64_t takePortChangeTime(int) override;
    void resetPort(int) override;
    void supplyPower(int, bool) override;
    void disablePort(int) override;
    uint32_t getAvailablePowerResource() override { return ports * 500; }
    uint32_t getAvailableBandwidthResource() override { return 12000 * 9 / 10; }
    EndpointHandle openEndpoint(uint8_t, uint8_t, EndpointType, uint16_t, bool, uint8_t) override;
    void retarget(EndpointHandle, uint8_t, uint16_t, bool) override;
    void closeEndpoint(EndpointHandle) override;
    void transfer(EndpointHandle, Transaction*) override;
    void cancelAll(EndpointHandle) override;
    void clearHalt(EndpointHandle) override;

private:
    // 하드웨어가 메모리에서 직접 읽어가는 구조체들 (모양과 순서가 OHCI 규격으로 정해져 있다)
    struct alignas(16) EndpointDescriptor { volatile uint32_t flags, tail, head, next; };
    struct alignas(16) TransferDescriptor { volatile uint32_t flags, buffer, next, end; };
    struct alignas(256) Hcca { volatile uint32_t interrupt[32]; volatile uint16_t frame, pad; volatile uint32_t doneHead; uint8_t rest[120]; };
    struct Endpoint { bool used; EndpointType type; int prev; };

    static constexpr int MAX_ED = 288, MAX_TD = 640, SKELETONS = 63;
    Hcca hcca;
    EndpointDescriptor skeleton[SKELETONS];      // 1,2,4,8,16,32ms 주기 가지
    EndpointDescriptor eds[MAX_ED]; Endpoint endpoints[MAX_ED];
    TransferDescriptor tds[MAX_TD]; Transaction* owners[MAX_TD]; bool tdUsed[MAX_TD]; int tdHint = 0;
    uint8_t treeLoad[SKELETONS];
    volatile uint32_t* regs = nullptr;
    int ports = 0; uint32_t powerOnDelayMs = 0;
    uint64_t changedAt[15];
    PortEvent portEvent = nullptr; void* portEventArg = nullptr;

    TransferDescriptor* allocTd();
    void freeTd(TransferDescriptor*);
    void complete(TransferDescriptor*, UsbStatus);
    void pause(EndpointHandle);
    void onInterrupt();
    void handleInterrupt(uint32_t pending);
    EndpointDescriptor* previousOf(EndpointDescriptor* head, EndpointDescriptor* target);
};
