// 문서 4.2.2.2. SystemInitiator: 시작(UC_01)과 종료(UC_02)의 순서를 책임진다(CA_18).
#pragma once
#include "../device_management/DeviceConfigurator.h"
#include "../external_interface/FlashController.h"
#include "../resource_management/Resource.h"
#include "MainThread.h"
enum class SystemState : uint8_t { Halted, Initiated };
class SystemInitiator {
    HostControllerAdapter& hostController; FlashController& flashController; ResourceObserver& resourceObserver;
    ClassPermission& classPermission; MessagePipe& messagePipe; LedControllerAdapter& led; OperationSystemAdapter& os;
    DeviceConfigurator& deviceConfigurator; MainThread& mainThread;
    SystemState systemState = SystemState::Halted;
public:
    SystemInitiator(HostControllerAdapter& h, FlashController& f, ResourceObserver& r, ClassPermission& c, MessagePipe& m,
                    LedControllerAdapter& l, OperationSystemAdapter& o, DeviceConfigurator& d, MainThread& t)
        : hostController(h), flashController(f), resourceObserver(r), classPermission(c), messagePipe(m), led(l), os(o), deviceConfigurator(d), mainThread(t) {}
    void initiate();
    void halt();
    SystemState state() const { return systemState; }
};
