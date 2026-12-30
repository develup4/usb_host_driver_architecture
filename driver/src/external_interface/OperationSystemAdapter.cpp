#include "OperationSystemAdapter.h"
#include "../device_management/DeviceConfigurator.h"
#include "../scenario_management/MainThread.h"
void OperationSystemAdapter::boot() { mainThread.post({MainEvent::Boot, 0, false}); }
void OperationSystemAdapter::halt() { mainThread.post({MainEvent::Halt, 0, false}); }
void OperationSystemAdapter::releaseDevice(uint8_t a, bool g) { mainThread.post({MainEvent::Release, a, g}); }
UsbDevice* OperationSystemAdapter::device(uint8_t a) { return deviceConfigurator->connectedDevices.find(a); }
