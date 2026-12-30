// 문서 4.2.2.20. HostControllerAdapter: 하드웨어가 바뀌어도(QA_04) 위쪽 코드는 이 인터페이스만 본다.
#pragma once
#include "../kernel/Kernel.h"

enum class UsbStatus : uint8_t { Ok, Stall, NoResponse, Cancelled, Timeout, Error };
const char* toString(UsbStatus s);

enum class Pid : uint8_t { Setup = 0, Out = 1, In = 2 };
enum class EndpointType : uint8_t { Control = 0, Isochronous = 1, Bulk = 2, Interrupt = 3 };

// Host Controller에게 맡기는 전송 한 조각. buffer는 복사하지 않고 주소 그대로 하드웨어(DMA)에 넘어간다.
struct Transaction {
    Pid pid; int8_t toggle = -1;          // -1: 하드웨어가 자동 관리
    void* buffer = nullptr; uint32_t length = 0;
    uint32_t actual = 0; UsbStatus status = UsbStatus::Ok;
    Semaphore done;
};

struct PortStatus { bool connected, enabled, connectChanged, resetting, lowSpeed, overCurrent; };

using EndpointHandle = int;
constexpr EndpointHandle NO_ENDPOINT = -1;

class HostControllerAdapter {
public:
    using PortEvent = void (*)(void* arg);
    virtual bool start(PortEvent onPortChange, void* arg) = 0;
    virtual void stop() = 0;
    virtual const char* name() = 0;

    virtual int portCount() = 0;
    virtual PortStatus portStatus(int port) = 0;
    virtual void clearPortChange(int port) = 0;
    virtual uint64_t takePortChangeTime(int port) = 0;    // 꽂힌(빠진) 순간의 시각(us)
    virtual void resetPort(int port) = 0;
    virtual void supplyPower(int port, bool on) = 0;
    virtual void disablePort(int port) = 0;               // 꽂혀 있지만 더는 응답하지 않게 한다

    virtual uint32_t getAvailablePowerResource() = 0;     // mA, 포트 전체 용량
    virtual uint32_t getAvailableBandwidthResource() = 0; // 1ms 프레임당 비트, 주기 전송 한도

    virtual EndpointHandle openEndpoint(uint8_t address, uint8_t endpoint, EndpointType type, uint16_t maxPacket,
                                        bool lowSpeed, uint8_t intervalMs) = 0;
    virtual void retarget(EndpointHandle, uint8_t address, uint16_t maxPacket, bool lowSpeed) = 0; // Default Pipe 전용
    virtual void closeEndpoint(EndpointHandle) = 0;
    virtual void transfer(EndpointHandle, Transaction*) = 0;  // 비동기. 끝나면 done이 울린다
    virtual void cancelAll(EndpointHandle) = 0;
    virtual void clearHalt(EndpointHandle) = 0;
};
