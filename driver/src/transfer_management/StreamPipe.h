// 문서 4.2.2.6. StreamPipe: 데이터 전송 통로. 파이프마다 스레드 하나, 읽기/쓰기 버퍼는 따로(CA_23).
#pragma once
#include "../external_interface/LedControllerAdapter.h"
#include "PipeBufferPool.h"
#include "TransferType.h"

enum class PipeState : uint8_t { Suspend, Reading, Writing, Halted, Closed };
const char* toString(PipeState);

class StreamPipe {
public:
    using ReadableEvent = void (*)(void* arg);
    bool open(HostControllerAdapter&, LedControllerAdapter&, PipeBufferPool&, const TransferType*, int ledIndex,
              uint8_t address, bool lowSpeed, uint8_t inEp, uint8_t outEp, uint16_t inMps, uint16_t outMps, uint8_t interval);
    UsbStatus write(const void* irp, uint32_t length, uint32_t timeoutMs = 10000);
    UsbStatus read(void* irp, uint32_t capacity, uint32_t* actual, uint32_t timeoutMs = 10000);
    bool tryRead(void* irp, uint32_t capacity, uint32_t* actual);  // 이미 쌓인 것만 꺼낸다
    void clearHalt(bool in);
    void abort();                                    // 장치가 뽑힌 순간: 진행 중인 전송만 끊고, 이미 받은 데이터는 남겨둔다
    void release();
    void onReadable(ReadableEvent fn, void* arg) { readable = fn; readableArg = arg; }
    void setFrameSize(uint32_t n) { frame = n ? n : type->frameSize(inMps); if (frame > 4096) frame = 4096; }

    PipeState state() const { return stateMachine; }
    uint32_t dataRate() const { return rate; }       // KB/s
    uint8_t inEndpoint() const { return inEp; }
    uint8_t outEndpoint() const { return outEp; }
    const TransferType* transferType() const { return type; }
    bool inUse = false;

private:
    RingQueue<TransactionPayload*, 8> readBuffer;
    RingQueue<IRPDescriptor*, 8> writeBuffer;
    PipeState stateMachine = PipeState::Closed;
    uint32_t rate = 0, frame = 4096;
    const TransferType* type = nullptr;
    HostControllerAdapter* hc = nullptr; LedControllerAdapter* led = nullptr; PipeBufferPool* pool = nullptr;
    IRPDescriptorPool* irps = nullptr; TransactionPayloadPool* payloads = nullptr;
    EndpointHandle in = NO_ENDPOINT, out = NO_ENDPOINT;
    uint8_t inEp = 0, outEp = 0; uint16_t inMps = 0; int ledIndex = -1;
    volatile uint32_t demand = 0;                    // Client SW가 요청했고 아직 장치에 묻지 않은 바이트 수
    volatile bool closing = false, broken = false;
    Semaphore wake, dataReady, exited;
    ReadableEvent readable = nullptr; void* readableArg = nullptr;

    void loop();
    void sendIrp(IRPDescriptor*);
    void receiveOne();
    uint32_t concatenateTransactions(uint8_t* out, uint32_t capacity, TransactionPayload* first, bool& shortPacket);
    void measure(uint32_t bytes, uint64_t startedUs);
};
