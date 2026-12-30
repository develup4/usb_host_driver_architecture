// 문서 4.2.2.16. LedControllerAdapter: 슬롯 5개의 파란 LED. 여기서는 화면에 그린 네모가 LED 하드웨어 역할을 한다.
#pragma once
#include "../kernel/Kernel.h"

class LedControllerAdapter {
    static constexpr int COUNT = 5;
    struct Led { bool base, lit; uint32_t flickerUntil, halfPeriod, nextToggle; } leds[COUNT];
    uint32_t flickers = 0;
    void tick();
    void show(int i, bool lit);
public:
    void init();
    void on(int index);
    void off(int index);
    void offAll();
    void flicker(int index, uint32_t durationMs, uint32_t dataRateKBps);  // 빠를수록 빨리 깜빡인다
    bool isOn(int i) const { return i >= 0 && i < COUNT && leds[i].base; }
};
