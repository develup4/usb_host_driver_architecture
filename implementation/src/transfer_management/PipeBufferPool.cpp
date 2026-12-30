#include "PipeBufferPool.h"
template <typename T, int N> static T* lend(T (&pool)[N], bool (&lent)[N]) {
    IrqLock l;
    for (int i = 0; i < N; i++) if (!lent[i]) { lent[i] = true; pool[i].init(); return &pool[i]; }
    return nullptr;
}
IRPDescriptorPool* PipeBufferPool::getIRPDescriptorQueue() { return lend(irpDescriptorBufferPool, irpLent); }
TransactionPayloadPool* PipeBufferPool::getTransactionQueue() { return lend(transactionPayloadBufferPool, payloadLent); }
void PipeBufferPool::releaseIRPDescriptorQueue(IRPDescriptorPool* p) { irpLent[p - irpDescriptorBufferPool] = false; }
void PipeBufferPool::releaseTransactionQueue(TransactionPayloadPool* p) { payloadLent[p - transactionPayloadBufferPool] = false; }
