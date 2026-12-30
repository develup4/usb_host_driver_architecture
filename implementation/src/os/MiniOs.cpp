#include "MiniOs.h"
#include "../device_management/DeviceConfigurator.h"
#include "Fat16.h"

static uint8_t fileBuffer[4 << 20];
static const char* className(uint8_t c) { return c == 8 ? "Storage" : c == 3 ? "HID" : c == 9 ? "Hub" : "Other"; }
static uint32_t number(const char* s) { uint32_t n = 0; while (*s >= '0' && *s <= '9') n = n * 10 + *s++ - '0'; return n; }

void MiniOs::start() {
    outb(0x3F9, 1);
    kernel::setIrqHandler(4, [](void* p) { auto o = (MiniOs*)p; while (inb(0x3FD) & 1) { o->input.push(inb(0x3F8)); o->pending.post(); } }, this);
    kernel::createThread("OS", 4, [](void* p) { ((MiniOs*)p)->loop(); }, this);
}
void MiniOs::loop() {
    driver->boot();
    drawDevices();
    for (;;) {
        pending.wait(); Event e; char c;
        if (events.pop(e) || dataEvents.pop(e)) handle(e); else if (input.pop(c)) key(c);
    }
}
void MiniOs::handle(const Event& e) {
    UsbDevice* d = driver->device(e.address);
    if (!d) return;
    if (e.kind == Kind::Data) {
        uint8_t r[64] = {}; uint32_t n;
        while (d->streamPipes[0] && d->streamPipes[0]->tryRead(r, sizeof r, &n))
            if (n >= 8 && d->descriptor.usbClass == 3 && d->descriptor.protocol == 1) keyboardReport(r);
            else if (n >= 3 && d->descriptor.usbClass == 3) klog("OS", "pointer: buttons %u dx %d dy %d", r[0], (int8_t)r[1], (int8_t)r[2]);
        return;
    }
    if (e.kind == Kind::Connected && d->descriptor.usbClass == 8) {
        MassStorage m(*driver, *d);
        if (m.open()) klog("OS", "addr %u: storage, %u MB", e.address, m.blockCount / 2048);
        else klog("OS", "addr %u: storage did not become ready", e.address);
    } else if (e.kind == Kind::Connected && d->descriptor.usbClass != 3 && d->descriptor.usbClass != 9) {   // CA_20에서만 여기까지 온다
        onUnacceptableDevice(d->descriptor.vid, d->descriptor.pid, "no driver for this class, found out after connecting");
        d->owner->denyClassOf(e.address); kernel::sleepMs(60);
    } else if (e.kind == Kind::Connected) klog("OS", "addr %u: %s connected", e.address, className(d->descriptor.usbClass));
    if (e.kind == Kind::Disconnected) {
        klog("OS", "addr %u: %s unplugged", e.address, className(d->descriptor.usbClass));
        designStep("05", "3");
        driver->releaseDevice(e.address, false);
        kernel::sleepMs(30);
    }
    drawDevices();
}
void MiniOs::drawDevices() {
    for (int c = 0; c < 80; c++) screen::put(7, c, " ", 7);
    int col = 1; char b[40];
    driver->requestUsbDeviceInfo([&](UsbDevice& d) {
        if (d.removed) return;
        kformat(b, sizeof b, "%s#%u:%s%s ", className(d.descriptor.usbClass), d.address, d.directConnect ? "slot" : "hub in slot", "");
        screen::put(7, col, b, 0x0B); col += strlen(b);
        kformat(b, sizeof b, "%u  ", d.rootPort + 1); screen::put(7, col - 1, b, 0x0B); col += 2;
    });
    if (col == 1) screen::put(7, 1, "no devices", 8);
}
void MiniOs::keyboardReport(const uint8_t* r) {
    static const char low[] = "abcdefghijklmnopqrstuvwxyz1234567890\n\x1b\b\t -=[]\\#;'`,./", high[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\x1b\b\t _+{}|~:\"~<>?";
    for (int i = 2; i < 8; i++) {
        uint8_t k = r[i]; bool held = false;
        for (uint8_t o : lastKeys) held |= o == k;
        if (k >= 4 && k - 4u < sizeof low - 1 && !held) key(r[0] & 0x22 ? high[k - 4] : low[k - 4]);
    }
    memcpy(lastKeys, r + 2, 6);
}
void MiniOs::key(char c) {
    if (c == '\r') c = '\n';
    if (c == '\n') { kputc(c); line[lineLength] = 0; lineLength = 0; if (line[0]) execute(line); }
    else if (c == '\b' || c == 127) { if (lineLength) { lineLength--; kputc('\b'); } }
    else if (c >= 32 && lineLength < 126) { line[lineLength++] = c; kputc(c); }
}

void MiniOs::execute(char* s) {
    char* a[4] = {}; int n = 0;
    while (*s && n < 4) { while (*s == ' ') *s++ = 0; if (!*s) break; a[n++] = s; if (n == 4) break; while (*s && *s != ' ') s++; }
    if (!n) return;
    auto is = [&](const char* c) { return !strcmp(a[0], c); };
    uint8_t addr = n > 1 ? number(a[1]) : 0;

    if (is("help")) kprintf("devices | ls N | cat N FILE | write N FILE TEXT | copy N SRC DST | bench N KB [CHUNK]\neject N [now] | block N | power MA | threads | halt | off     (N = device address)\n");
    else if (is("devices")) { designStep("06", "1"); designStep("06", "2"); driver->requestUsbDeviceInfo([](UsbDevice& d) {
        kprintf("  addr %3u  %04x:%04x  %-7s  slot %d%s  %3u mA  setup %u ms%s  \"%s\"\n", d.address, d.descriptor.vid, d.descriptor.pid, className(d.descriptor.usbClass),
                d.rootPort + 1, d.directConnect ? "       " : " (hub) ", d.descriptor.requiredPower, d.setupTimeUs / 1000, d.knownDevice ? " known" : "", d.product); }); designStep("06", "3"); }
    else if (is("set") && n > 2) {
        const struct { const char* name; bool* on; } o[] = {{"ca02", &designOptions.copyOnWrite}, {"ca10", &designOptions.noFastTrack}, {"ca12", &designOptions.addressList}, {"ca20", &designOptions.allowAll}, {"vidpid", &designOptions.vidPidKey}};
        for (auto& x : o) if (!strcmp(a[1], x.name)) { *x.on = a[2][0] == '1'; kprintf("  %s %s\n", x.name, *x.on ? "on" : "off"); }
    }
    else if (is("threads")) kernel::printThreads();
    else if (is("halt")) driver->halt();
    else if (is("off")) kernel::exitMachine(0);
    else if (is("power") && n > 1) { power->limit = number(a[1]); kernel::sleepMs(30); kprintf("  power limit %u mA, %u mA available\n", power->total(), power->get()); }
    else if (is("eject")) designStep("04", "1"), driver->releaseDevice(addr, n < 3), kernel::sleepMs(60), drawDevices();
    else if (is("block")) { UsbDevice* d = driver->device(addr); if (d && d->owner->addToBlacklist(addr)) { klog("OS", "addr %u added to blacklist", addr); driver->releaseDevice(addr, true); } }
    else if (is("ls") || is("cat") || is("write") || is("copy") || is("bench")) {
        UsbDevice* d = driver->device(addr);
        if (!d || d->removed || d->descriptor.usbClass != 8) { kprintf("  no storage at address %u\n", addr); return; }
        MassStorage m(*driver, *d);
        if (is("bench")) {
            uint32_t kb = n > 2 ? number(a[2]) : 1024; if (kb > 4096) kb = 4096;
            d->streamPipes[0]->setFrameSize(n > 3 ? number(a[3]) : 0);
            uint64_t t = kernel::uptimeUs(); bool ok = true;
            for (uint32_t i = 0; i < kb && ok; i += 64) ok = m.read(i * 2, kb - i < 64 ? (kb - i) * 2 : 128, fileBuffer + i * 1024);
            uint32_t us = kernel::uptimeUs() - t; d->streamPipes[0]->setFrameSize(0);
            kprintf("  bench: %s, read %u KB in %u ms, %u KB/s (chunk %s)\n", ok ? "ok" : "FAILED", kb, us / 1000, kb * 1000 / (us / 1000 + 1), n > 3 ? a[3] : "4096");
            return;
        }
        Fat16 fs(m);
        if (!fs.mount()) { kprintf("  no FAT16 file system\n"); return; }
        if (is("ls")) fs.list();
        else if (is("cat") && n > 2) {
            int len = fs.read(a[2], fileBuffer, sizeof fileBuffer);
            if (len < 0) kprintf("  cannot read %s\n", a[2]); else { for (int i = 0; i < len && i < 2000; i++) kputc(fileBuffer[i]); kprintf("\n"); }
        } else if (is("write") && n > 3) kprintf("  %s\n", fs.write(a[2], a[3], strlen(a[3])) ? "saved" : "write failed");
        else if (is("copy") && n > 3) { int len = fs.read(a[2], fileBuffer, sizeof fileBuffer); kprintf("  %s\n", len > 0 && fs.write(a[3], fileBuffer, len) ? "copied" : "copy failed"); }
    } else kprintf("  unknown command, try help\n");
}
