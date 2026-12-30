// 문서 4.2.2.8 / 12 / 13 / 14: 파이프를 즉시 열기 위해 미리 만들어 두는 버퍼들 (CA_07)
#pragma once
#include "../external_interface/HostControllerAdapter.h"

struct IRPDescriptor {              // Client SW가 준 데이터의 위치와, 어디까지 보냈는지
    const uint8_t* start; uint32_t length; uint32_t offset;
    UsbStatus status; Semaphore done;
};
struct TransactionPayload {         // 장치가 보내온 데이터 한 조각
    static constexpr uint32_t CAPACITY = 4096;
    alignas(4096) uint8_t data[CAPACITY];
    uint32_t length, requested; UsbStatus status;
};

template <typename T, int N> class ObjectPool {
    T items[N]; RingQueue<T*, N> queue; Semaphore available;
public:
    void init() { queue.clear(); available.reset(); for (auto& i : items) release(&i); }
    T* get(uint32_t timeoutMs) { T* r = nullptr; if (available.wait(timeoutMs)) queue.pop(r); return r; }
    void release(T* t) { queue.push(t); available.post(); }
};
using IRPDescriptorPool = ObjectPool<IRPDescriptor, 8>;
using TransactionPayloadPool = ObjectPool<TransactionPayload, 8>;

class PipeBufferPool {
    static constexpr int PIPES = 128;
    IRPDescriptorPool irpDescriptorBufferPool[PIPES];
    TransactionPayloadPool transactionPayloadBufferPool[PIPES];
    bool irpLent[PIPES], payloadLent[PIPES];
public:
    IRPDescriptorPool* getIRPDescriptorQueue();
    TransactionPayloadPool* getTransactionQueue();
    void releaseIRPDescriptorQueue(IRPDescriptorPool*);
    void releaseTransactionQueue(TransactionPayloadPool*);
    int lent() const { int n = 0; for (bool b : payloadLent) n += b; return n; }
};
