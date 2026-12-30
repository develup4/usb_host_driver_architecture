// 문서 4.2.2.15. TransferType: 전송 방식마다 스레드 우선순위와 한 번에 보낼 크기를 다형성으로 정한다.
#pragma once
#include "../external_interface/HostControllerAdapter.h"

class TransferType {
public:
    virtual int getThreadPriority() const = 0;
    virtual uint32_t frameSize(uint16_t maxPacket) const = 0;
    virtual bool continuousRead() const = 0;   // 읽기 요청이 없어도 미리 받아둘 것인가
    virtual const char* name() const = 0;
    static const TransferType* of(EndpointType);
};
class BulkStreamPipe : public TransferType {
public:
    int getThreadPriority() const override { return 5; }
    uint32_t frameSize(uint16_t) const override { return 4096; }
    bool continuousRead() const override { return false; }
    const char* name() const override { return "Bulk"; }
};
class InterruptStreamPipe : public TransferType {
public:
    int getThreadPriority() const override { return 7; }
    uint32_t frameSize(uint16_t maxPacket) const override { return maxPacket; }
    bool continuousRead() const override { return true; }
    const char* name() const override { return "Interrupt"; }
};
inline const TransferType* TransferType::of(EndpointType t) {
    static constexpr BulkStreamPipe bulk{}; static constexpr InterruptStreamPipe interrupt{};
    if (t == EndpointType::Bulk) return &bulk;
    if (t == EndpointType::Interrupt) return &interrupt;
    return nullptr;                            // Isochronous는 아직 미구현
}
