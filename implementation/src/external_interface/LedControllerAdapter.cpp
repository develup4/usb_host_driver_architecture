#include "LedControllerAdapter.h"
void LedControllerAdapter::init() {
    for (int i = 0; i < COUNT; i++) { leds[i] = {}; char n[8]; kformat(n, sizeof n, "USB %d", i + 1); screen::put(5, 8 + i * 15, n, 0x0F); screen::led(i, false); }
    kernel::setTickHook([](void* p) { ((LedControllerAdapter*)p)->tick(); }, this);
}
void LedControllerAdapter::show(int i, bool lit) { if (leds[i].lit != lit) { leds[i].lit = lit; screen::led(i, lit); } }
void LedControllerAdapter::on(int i) { if (i < 0 || i >= COUNT) return; IrqLock l; leds[i].base = true; show(i, true); }
void LedControllerAdapter::off(int i) { if (i < 0 || i >= COUNT) return; IrqLock l; leds[i].base = false; leds[i].flickerUntil = 0; show(i, false); }
void LedControllerAdapter::offAll() { for (int i = 0; i < COUNT; i++) off(i); }
void LedControllerAdapter::flicker(int i, uint32_t ms, uint32_t rate) {
    if (i < 0 || i >= COUNT) return;
    IrqLock l; uint32_t now = kernel::uptimeMs();
    if (!leds[i].flickerUntil) leds[i].nextToggle = now;
    leds[i].flickerUntil = now + ms; leds[i].halfPeriod = rate > 2000 ? 30 : rate > 500 ? 60 : rate > 100 ? 100 : 200;
}
void LedControllerAdapter::tick() {
    uint32_t now = kernel::uptimeMs();
    for (int i = 0; i < COUNT; i++) {
        if (!leds[i].flickerUntil) continue;
        if ((int32_t)(now - leds[i].flickerUntil) >= 0) { leds[i].flickerUntil = 0; show(i, leds[i].base); }
        else if ((int32_t)(now - leds[i].nextToggle) >= 0) { show(i, !leds[i].lit); leds[i].nextToggle = now + leds[i].halfPeriod; }
    }
}
