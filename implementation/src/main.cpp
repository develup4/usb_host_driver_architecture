// 문서 4.2의 "IoC 컨테이너" 역할: 모든 객체를 여기서 한 번 만들고 서로에게 넣어준다.
#include "external_interface/OhciHostController.h"
#include "os/MiniOs.h"
#include "scenario_management/SystemInitiator.h"

static OhciHostController hostController;          // QA_04: 다른 컨트롤러를 쓰려면 이 줄만 바꾼다
static LedControllerAdapter led;
static FlashController flash;
static PipeBufferPool pipeBufferPool;
static ClassPermission classPermission;
static PowerResource power; static BandwidthResource bandwidth;
static ResourceObserver resourceObserver(hostController, power, bandwidth);
static ResourceNegotiator resourceNegotiator(power, bandwidth);
static DeviceHashSet knownDevices("KnownDevice", flash), blacklist("Blacklist", flash);
static MainThread mainThread;
static MessagePipe messagePipe(hostController);
static MiniOs os;
static OperationSystemAdapter osAdapter(os, messagePipe, mainThread);
static DeviceConfigurator deviceConfigurator(hostController, messagePipe, pipeBufferPool, led, flash, classPermission,
                                             resourceNegotiator, osAdapter, mainThread, knownDevices, blacklist);
static SystemInitiator systemInitiator(hostController, flash, resourceObserver, classPermission, messagePipe, led,
                                       osAdapter, deviceConfigurator, mainThread);

extern "C" void (*__init_start[])(); extern "C" void (*__init_end[])();

extern "C" void kernelMain() {
    kernel::init(); screen::init();
    for (auto f = __init_start; f != __init_end; f++) (*f)();
    screen::put(0, 1, "USB Host Driver", 0x0F); screen::put(0, 60, "github.com/develup4", 0x08);
    led.init();
    osAdapter.inject(deviceConfigurator); mainThread.inject(systemInitiator, deviceConfigurator); os.inject(osAdapter, power);
    kernel::threadPool::init(128);                  // StreamPipe용 스레드를 미리 만들어 둔다
    mainThread.start(); os.start();
    kernel::startScheduler();
}
