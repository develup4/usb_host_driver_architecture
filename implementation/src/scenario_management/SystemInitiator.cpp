#include "SystemInitiator.h"

void SystemInitiator::initiate() {
    if (systemState == SystemState::Initiated) return;
    for (int i = 0; i < 5; i++) led.flicker(i, 3000, 200);          // UC_01-6: 3초간 점멸. 화면에 먼저 반응을 보인다
    klog("System", "boot: LED on at %u us after driver entry", (uint32_t)kernel::uptimeUs());
    flashController.start();                                         // 연결 이력은 다른 스레드가 병렬로 읽는다
    if (!hostController.start([](void* p) { ((MainThread*)p)->post({MainEvent::RootHubChange, 0, false}); }, &mainThread)) {
        klog("System", "no supported host controller"); return;
    }
    messagePipe.open();
    os.requestAllowedClass(classPermission);
    resourceObserver.observe(10);                                    // UC_01-7: 10ms마다
    systemState = SystemState::Initiated;
    klog("System", "INITIATED at %u us, %s, %d ports", (uint32_t)kernel::uptimeUs(), hostController.name(), hostController.portCount());
    mainThread.post({MainEvent::RootHubChange, 0, false});           // 부팅 전부터 꽂혀 있던 장치
}
void SystemInitiator::halt() {
    if (systemState == SystemState::Halted) return;
    deviceConfigurator.releaseAll();
    messagePipe.release();
    led.offAll();
    resourceObserver.stop();
    hostController.stop();
    flashController.flush();
    systemState = SystemState::Halted;
    klog("System", "HALTED");
}
void MainThread::loop() {
    for (;;) {
        pending.wait(); MainEvent e; if (!events.pop(e)) continue;
        if (e.kind == MainEvent::Boot) { systemInitiator->initiate(); continue; }
        if (e.kind == MainEvent::Halt) { systemInitiator->halt(); continue; }
        if (systemInitiator->state() != SystemState::Initiated) continue;
        if (e.kind == MainEvent::RootHubChange) deviceConfigurator->onRootHubChange();
        if (e.kind == MainEvent::HubChange) deviceConfigurator->onHubChange(e.address);
        if (e.kind == MainEvent::Release) deviceConfigurator->release(e.address, e.graceful);
    }
}
