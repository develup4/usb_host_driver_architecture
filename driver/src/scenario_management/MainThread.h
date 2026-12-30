// 문서 3.1.5. Main Thread: 연결/해제 같은 주요 시나리오를 한 줄로 세워 처리한다.
#pragma once
#include "../kernel/Kernel.h"
class SystemInitiator; class DeviceConfigurator;
struct MainEvent { enum Kind : uint8_t { Boot, Halt, RootHubChange, HubChange, Release } kind; uint8_t address; bool graceful; };
class MainThread {
    RingQueue<MainEvent, 512> events; Semaphore pending;
    SystemInitiator* systemInitiator = nullptr; DeviceConfigurator* deviceConfigurator = nullptr;
    void loop();
public:
    void inject(SystemInitiator& s, DeviceConfigurator& d) { systemInitiator = &s; deviceConfigurator = &d; }
    void start() { kernel::createThread("Main", 6, [](void* p) { ((MainThread*)p)->loop(); }, this); }
    void post(const MainEvent& e) { if (events.push(e)) pending.post(); }
};
