// 드라이버를 써보는 작은 운영체제: 명령창 하나와 USB 메모리/키보드용 Client SW
#pragma once
#include "../external_interface/OperationSystemAdapter.h"
class SystemInitiator; class PowerResource;
class MiniOs : public OperationSystem {
    enum class Kind : uint8_t { Connected, Disconnected, Data };
    struct Event { Kind kind; uint8_t address; };
    RingQueue<Event, 512> events;   // 연결/해제: 하나라도 잃으면 안 된다
    RingQueue<Event, 512> dataEvents; // 데이터 도착: 넘쳐도 파이프에 데이터가 남아 있다
    RingQueue<char, 256> input; Semaphore pending;
    OperationSystemAdapter* driver = nullptr; PowerResource* power = nullptr;
    char line[128]; int lineLength = 0; uint8_t lastKeys[6] = {};
    void loop();
    void handle(const Event&);
    void key(char);
    void keyboardReport(const uint8_t*);
    void execute(char* line);
    void drawDevices();
public:
    void inject(OperationSystemAdapter& d, PowerResource& p) { driver = &d; power = &p; }
    void start();
    void onDeviceConnected(uint8_t a) override { events.push({Kind::Connected, a}); pending.post(); }
    void onDeviceDisconnected(uint8_t a) override { events.push({Kind::Disconnected, a}); pending.post(); }
    void onDataReady(uint8_t a) override { dataEvents.push({Kind::Data, a}); pending.post(); }
    void onUnacceptableDevice(uint16_t v, uint16_t p, const char* why) override { klog("OS", "rejected device %04x:%04x: %s", v, p, why); }
    int allowedClasses(const UsbClassId** l) override {
        static const UsbClassId allowed[] = {{3, 0, 0, true}, {8, 6, 0x50, false}, {9, 0, 0, true}};   // 키보드/마우스, USB 메모리, 허브
        *l = allowed; return 3;
    }
};
