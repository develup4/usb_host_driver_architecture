// 문서 4.2.2.18 / 19: 전력과 대역폭의 감시와 협상
#pragma once
#include "../external_interface/HostControllerAdapter.h"

class Resource {
    volatile uint32_t capacity = 0, used = 0;
public:
    virtual const char* name() const = 0;
    virtual uint32_t measure(HostControllerAdapter&) = 0;
    void update(HostControllerAdapter& hc) { uint32_t m = measure(hc); capacity = limit && limit < m ? limit : m; }
    uint32_t get() const { return capacity > used ? capacity - used : 0; }
    uint32_t total() const { return capacity; }
    bool reserve(uint32_t n) { IrqLock l; if (n > get()) return false; used = used + n; return true; }
    void giveBack(uint32_t n) { IrqLock l; used = used - n; }
    uint32_t limit = 0;                       // 시험용 상한 (0이면 하드웨어 값 그대로)
};
class PowerResource : public Resource {
public:
    const char* name() const override { return "Power"; }
    uint32_t measure(HostControllerAdapter& hc) override { return hc.getAvailablePowerResource(); }
};
class BandwidthResource : public Resource {
public:
    const char* name() const override { return "Bandwidth"; }
    uint32_t measure(HostControllerAdapter& hc) override { return hc.getAvailableBandwidthResource(); }
};

class ResourceObserver {
    struct Watch { ResourceObserver* self; Resource* resource; } watches[2];
    HostControllerAdapter& hc; volatile bool running = false; uint32_t period = 10;
public:
    ResourceObserver(HostControllerAdapter& h, PowerResource& p, BandwidthResource& b) : watches{{this, &p}, {this, &b}}, hc(h) {}
    void observe(uint32_t periodMs) {
        period = periodMs; running = true;
        for (auto& w : watches) {
            w.resource->update(hc);
            kernel::createThread(w.resource->name(), 2, [](void* a) {
                auto w = (Watch*)a; while (w->self->running) { w->resource->update(w->self->hc); kernel::sleepMs(w->self->period); }
            }, &w);
        }
    }
    void stop() { running = false; }
};

struct ResourceGrant { bool accepted; uint32_t power, bandwidth; };
class ResourceNegotiator {
    PowerResource& powerResource; BandwidthResource& bandwidthResource;
public:
    ResourceNegotiator(PowerResource& p, BandwidthResource& b) : powerResource(p), bandwidthResource(b) {}
    // USB 2.0에는 "전력을 조금만 주는" 협상이 없다. 요구량을 통째로 받아들이거나 거절한다.
    ResourceGrant negotiate(uint32_t power, uint32_t bandwidth) {
        if (!powerResource.reserve(power)) return {false, powerResource.get(), bandwidthResource.get()};
        if (!bandwidthResource.reserve(bandwidth)) { powerResource.giveBack(power); return {false, powerResource.get(), bandwidthResource.get()}; }
        return {true, power, bandwidth};
    }
    void release(uint32_t power, uint32_t bandwidth) { powerResource.giveBack(power); bandwidthResource.giveBack(bandwidth); }
};
