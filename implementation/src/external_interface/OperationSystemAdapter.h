// 문서 4.2.2.9. OperationSystemAdapter: 드라이버가 OS에게 바라는 것(OperationSystem)과 OS가 드라이버에게 시키는 것.
#pragma once
#include "../device_management/ClassPermission.h"
#include "../device_management/UsbDevice.h"

class DeviceConfigurator; class SystemInitiator; class MainThread;

class OperationSystem {                       // 운영체제 쪽이 구현한다
public:
    virtual void onDeviceConnected(uint8_t address) = 0;
    virtual void onDeviceDisconnected(uint8_t address) = 0;
    virtual void onUnacceptableDevice(uint16_t vid, uint16_t pid, const char* reason) = 0;
    virtual void onDataReady(uint8_t address) = 0;
    virtual int allowedClasses(const UsbClassId** list) = 0;
};

class OperationSystemAdapter {
    OperationSystem& os; MessagePipe& messagePipe; MainThread& mainThread; DeviceConfigurator* deviceConfigurator = nullptr;
public:
    OperationSystemAdapter(OperationSystem& o, MessagePipe& m, MainThread& t) : os(o), messagePipe(m), mainThread(t) {}
    void inject(DeviceConfigurator& d) { deviceConfigurator = &d; }
    // OS -> 드라이버 (System Call)
    void boot();
    void halt();
    void releaseDevice(uint8_t address, bool graceful);
    UsbDevice* device(uint8_t address);
    template <typename F> void requestUsbDeviceInfo(F visitor);
    MessagePipe& control() { return messagePipe; }
    // 드라이버 -> OS
    void notifyNewConnectedDevice(uint8_t a) { os.onDeviceConnected(a); }
    void notifyDisconnectedDevice(uint8_t a) { os.onDeviceDisconnected(a); }
    void notifyUnacceptableDevice(uint16_t v, uint16_t p, const char* why) { os.onUnacceptableDevice(v, p, why); }
    void notifyReadable(uint8_t a) { os.onDataReady(a); }
    void requestAllowedClass(ClassPermission& cp) { const UsbClassId* l; int n = os.allowedClasses(&l); cp.clear(); for (int i = 0; i < n; i++) cp.allow(l[i]); }
};
