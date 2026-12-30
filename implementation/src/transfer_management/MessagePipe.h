// 문서 4.2.2.7. MessagePipe(Default Pipe): 제어 정보 전용 통로. 하나뿐이고 선입선출로 처리한다.
#pragma once
#include "../external_interface/HostControllerAdapter.h"

struct __attribute__((packed)) SetupPacket { uint8_t requestType, request; uint16_t value, index, length; };

struct ControlTarget { uint8_t address; uint16_t maxPacket; bool lowSpeed; };

class MessagePipe {
    struct ControlRequest { ControlTarget to; SetupPacket setup; void* data; uint32_t actual; UsbStatus status; Semaphore done; };
    RingQueue<ControlRequest*, 32> buffer;
    Semaphore pending, stopped;
    HostControllerAdapter& hostController;
    EndpointHandle endpoint = NO_ENDPOINT;
    volatile bool running = false;
    void loop();
    UsbStatus execute(ControlRequest&);
    void push(ControlRequest* r);
    ControlRequest* pop();
public:
    explicit MessagePipe(HostControllerAdapter& h) : hostController(h) {}
    void open();
    void release();
    // 제어 전송 한 번을 큐에 넣고 끝날 때까지 기다린다.
    UsbStatus request(const ControlTarget&, uint8_t requestType, uint8_t request, uint16_t value, uint16_t index,
                      void* data = nullptr, uint16_t length = 0, uint32_t* actual = nullptr);
    void supplyMinimumPower(int rootPort);
    UsbStatus allocateAddress(const ControlTarget& fresh, uint8_t newAddress);
    UsbStatus releaseDevice(const ControlTarget&, bool graceful);
};
