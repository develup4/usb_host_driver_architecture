#include "Kernel.h"
#include <stdarg.h>

extern "C" void switchContext(uint32_t*, uint32_t);
extern "C" uint32_t isrStubs[48];

extern "C" {
void* memcpy(void* d, const void* s, size_t n) {
    void* r = d; asm volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n)::"memory"); return r;
}
void* memset(void* d, int v, size_t n) {
    void* r = d; asm volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(v) : "memory"); return r;
}
int memcmp(const void* a, const void* b, size_t n) {
    auto x = (const uint8_t*)a, y = (const uint8_t*)b;
    for (; n--; x++, y++) if (*x != *y) return *x - *y;
    return 0;
}
size_t strlen(const char* s) { size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char* a, const char* b) { while (*a && *a == *b) a++, b++; return (uint8_t)*a - (uint8_t)*b; }
void __cxa_pure_virtual() { panic("pure virtual call"); }
int __cxa_atexit(void (*)(void*), void*, void*) { return 0; }
void* __dso_handle = nullptr;
}

// ---------------------------------------------------------------- 스레드
namespace {
enum class State : uint8_t { Free, Ready, Running, Blocked };
constexpr int MAX_THREADS = 150, STACK = 16384;
struct Thread {
    uint32_t esp; State state; int priority; const char* name;
    Semaphore* waitOn; uint32_t wakeAt; bool signaled;
    kernel::ThreadFn fn; void* arg; uint32_t runTicks;
};
Thread threads[MAX_THREADS];
alignas(16) uint8_t stacks[MAX_THREADS][STACK];
Thread* current;
volatile uint32_t ticks;
bool inIrq, needResched;
uint64_t bootTsc; uint32_t tscPerUs = 1000;
struct Handler { kernel::ThreadFn fn; void* arg; } irqs[16], tickHook;

uint64_t rdtsc() { uint32_t a, d; asm volatile("rdtsc" : "=a"(a), "=d"(d)); return ((uint64_t)d << 32) | a; }

// 준비된 스레드 중 우선순위가 가장 높은 것을 고른다. 같으면 돌아가며. (인터럽트 꺼진 상태로 호출)
void schedule() {
    if (current->state == State::Running) current->state = State::Ready;
    int base = current - threads; Thread* next = nullptr;
    for (int i = 1; i <= MAX_THREADS; i++) {
        Thread* t = &threads[(base + i) % MAX_THREADS];
        if (t->state == State::Ready && (!next || t->priority > next->priority)) next = t;
    }
    Thread* prev = current;
    next->state = State::Running; current = next;
    if (next != prev) switchContext(&prev->esp, next->esp);
}
void threadEntry() {
    asm volatile("sti");
    current->fn(current->arg);
    asm volatile("cli");
    current->state = State::Free; schedule();
}
}

bool Semaphore::wait(uint32_t timeoutMs) {
    IrqLock l;
    if (count > 0) { count--; return true; }
    if (!timeoutMs) return false;
    current->waitOn = this; current->signaled = false;
    current->wakeAt = timeoutMs == FOREVER ? 0 : (ticks + timeoutMs ? ticks + timeoutMs : 1);
    current->state = State::Blocked;
    schedule();
    return current->signaled;
}
void Semaphore::post() {
    IrqLock l;
    Thread* best = nullptr;
    for (auto& t : threads)
        if (t.state == State::Blocked && t.waitOn == this && (!best || t.priority > best->priority)) best = &t;
    if (!best) { count++; return; }
    best->signaled = true; best->waitOn = nullptr; best->state = State::Ready;
    if (current && best->priority > current->priority) { if (inIrq) needResched = true; else schedule(); }
}

namespace kernel {
uint32_t uptimeMs() { return ticks; }
uint64_t uptimeUs() { return (rdtsc() - bootTsc) / tscPerUs; }
void sleepMs(uint32_t ms) { Semaphore s; s.wait(ms + 1); }
void createThread(const char* name, int priority, ThreadFn fn, void* arg) {
    IrqLock l;
    for (int i = 0; i < MAX_THREADS; i++) {
        Thread& t = threads[i];
        if (t.state != State::Free || &t == current) continue;
        auto sp = (uint32_t*)(stacks[i] + STACK - 16);
        *--sp = 0; *--sp = (uint32_t)threadEntry;
        for (int k = 0; k < 4; k++) *--sp = 0;
        t = {(uint32_t)sp, State::Ready, priority, name, nullptr, 0, false, fn, arg, 0};
        return;
    }
    panic("no free thread");
}
void setIrqHandler(int irq, ThreadFn fn, void* arg) {
    IrqLock l; irqs[irq] = {fn, arg};
    if (irq < 8) outb(0x21, inb(0x21) & ~(1 << irq)); else outb(0xA1, inb(0xA1) & ~(1 << (irq - 8)));
}
void setTickHook(ThreadFn fn, void* arg) { IrqLock l; tickHook = {fn, arg}; }
void printThreads() {
    for (auto& t : threads) if (t.state != State::Free)
        kprintf("  prio %2d  cpu %6u ms  %s\n", t.priority, t.runTicks, t.name);
}
void exitMachine(int code) { outb(0xF4, code); asm volatile("cli; hlt"); }

struct __attribute__((packed)) Gate { uint16_t lo, sel; uint8_t zero, type; uint16_t hi; };
static Gate idt[48];
void init() {
    bootTsc = rdtsc();
    for (int i = 0; i < 48; i++) idt[i] = {(uint16_t)isrStubs[i], 8, 0, 0x8E, (uint16_t)(isrStubs[i] >> 16)};
    struct __attribute__((packed)) { uint16_t n; uint32_t p; } idtr = {sizeof idt - 1, (uint32_t)idt};
    asm volatile("lidt %0" ::"m"(idtr));
    outb(0x20, 0x11); outb(0xA0, 0x11); outb(0x21, 32); outb(0xA1, 40);
    outb(0x21, 4); outb(0xA1, 2); outb(0x21, 1); outb(0xA1, 1);
    outb(0x21, 0xFA); outb(0xA1, 0xFF);                 // 타이머와 2번 연결선만 허용
    // PIT 채널2로 TSC 속도를 5ms 동안 잰다
    outb(0x61, (inb(0x61) & ~2) | 1); outb(0x43, 0xB0);
    outb(0x42, 5966 & 0xFF); outb(0x42, 5966 >> 8);
    uint64_t t0 = rdtsc(); while (!(inb(0x61) & 0x20)) {}
    tscPerUs = (uint32_t)(rdtsc() - t0) / 5000; if (!tscPerUs) tscPerUs = 1;
    outb(0x43, 0x34); outb(0x40, 1193 & 0xFF); outb(0x40, 1193 >> 8); // 1000Hz
}
static void idle(void*) { for (;;) asm volatile("sti; hlt"); }
void startScheduler() {
    createThread("Idle", 0, idle, nullptr);
    uint32_t dummy;
    Thread* next = nullptr;
    for (auto& t : threads) if (t.state == State::Ready && (!next || t.priority > next->priority)) next = &t;
    next->state = State::Running; current = next;
    switchContext(&dummy, next->esp);
}
namespace threadPool {
struct Worker { Semaphore go; bool busy; ThreadFn fn; void* arg; int thread; };
static Worker workers[136]; static int count;
static void loop(void* p) {
    auto w = (Worker*)p; w->thread = current - threads;
    for (;;) {
        w->go.wait(); w->fn(w->arg);
        IrqLock l; current->priority = 9; current->name = "PoolWorker"; w->busy = false;
    }
}
void init(int n) { count = n; for (int i = 0; i < n; i++) createThread("PoolWorker", 9, loop, &workers[i]); }
bool run(const char* name, int priority, ThreadFn fn, void* arg) {
    IrqLock l;
    for (int i = 0; i < count; i++) if (!workers[i].busy) {
        auto& w = workers[i]; w.busy = true; w.fn = fn; w.arg = arg;
        threads[w.thread].priority = priority; threads[w.thread].name = name;
        w.go.post(); return true;
    }
    return false;
}
}
}

struct Frame { uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax, vec, err, eip, cs, flags; };
extern "C" void isrDispatch(Frame* f) {
    if (f->vec < 32) {
        kprintf("\n*** CPU exception %u err=%x eip=%x thread=%s\n", f->vec, f->err, f->eip, current ? current->name : "-");
        panic("exception");
    }
    int irq = f->vec - 32;
    inIrq = true;
    if (irq == 0) {
        ticks = ticks + 1;
        if (current) current->runTicks++;
        for (auto& t : threads)
            if (t.state == State::Blocked && t.wakeAt && (int32_t)(ticks - t.wakeAt) >= 0) { t.state = State::Ready; t.waitOn = nullptr; }
        if (tickHook.fn) tickHook.fn(tickHook.arg);
        needResched = true;
    } else if (irqs[irq].fn) irqs[irq].fn(irqs[irq].arg);
    inIrq = false;
    // 처리 완료 신호(EOI)는 장치의 인터럽트 원인을 지운 뒤에 보낸다. 먼저 보내면 같은 신호가 한 번 더 들어온다
    if (irq >= 8) outb(0xA0, 0x20);
    outb(0x20, 0x20);
    if (needResched && current) { needResched = false; schedule(); }
}

// ---------------------------------------------------------------- 출력
namespace {
volatile uint16_t* const vga = (uint16_t*)0xB8000;
constexpr int LOG_TOP = 9, ROWS = 25;
int col;
void screenPutc(char c) {
    if (c == '\r') { col = 0; return; }
    if (c == '\b') { if (col) vga[(ROWS - 1) * 80 + --col] = 0x0720; return; }
    if (c == '\n' || col == 80) {
        for (int i = LOG_TOP * 80; i < (ROWS - 1) * 80; i++) vga[i] = vga[i + 80];
        for (int i = 0; i < 80; i++) vga[(ROWS - 1) * 80 + i] = 0x0720;
        col = 0; if (c == '\n') return;
    }
    vga[(ROWS - 1) * 80 + col++] = 0x0700 | (uint8_t)c;
}
int vformat(char* o, int cap, const char* f, va_list ap) {
    int n = 0; auto put = [&](char c) { if (n < cap - 1) o[n++] = c; };
    for (; *f; f++) {
        if (*f != '%') { put(*f); continue; }
        bool zero = false, left = false; int w = 0; f++;
        if (*f == '-') { left = true; f++; }
        if (*f == '0') { zero = true; f++; }
        while (*f >= '0' && *f <= '9') w = w * 10 + *f++ - '0';
        char tmp[12]; const char* s = tmp; int len = 0;
        if (*f == 's') { s = va_arg(ap, const char*); if (!s) s = "(null)"; len = strlen(s); }
        else if (*f == 'c') { tmp[0] = (char)va_arg(ap, int); len = 1; }
        else if (*f == '%') { tmp[0] = '%'; len = 1; }
        else {
            uint32_t v = va_arg(ap, uint32_t); bool neg = *f == 'd' && (int32_t)v < 0; if (neg) v = -v;
            uint32_t b = *f == 'x' ? 16 : 10; int p = 12;
            do { tmp[--p] = "0123456789abcdef"[v % b]; v /= b; } while (v);
            if (neg) tmp[--p] = '-';
            s = tmp + p; len = 12 - p;
        }
        if (!left) for (int i = len; i < w; i++) put(zero ? '0' : ' ');
        for (int i = 0; i < len; i++) put(s[i]);
        if (left) for (int i = len; i < w; i++) put(' ');
    }
    o[n] = 0; return n;
}
}
void kputc(char c) {
    IrqLock l;
    if (c == '\n') { while (!(inb(0x3FD) & 0x20)) {} outb(0x3F8, '\r'); }
    while (!(inb(0x3FD) & 0x20)) {}
    outb(0x3F8, c); screenPutc(c);
}
int kformat(char* o, int cap, const char* f, ...) { va_list a; va_start(a, f); int n = vformat(o, cap, f, a); va_end(a); return n; }
void kprintf(const char* f, ...) {
    char b[512]; va_list a; va_start(a, f); vformat(b, sizeof b, f, a); va_end(a);
    IrqLock l; for (char* p = b; *p; p++) kputc(*p);
}
void klog(const char* tag, const char* f, ...) {
    char b[400]; va_list a; va_start(a, f); vformat(b, sizeof b, f, a); va_end(a);
    uint32_t us = (uint32_t)kernel::uptimeUs();
    kprintf("[%4u.%03u] %-9s %s\n", us / 1000000, us / 1000 % 1000, tag, b);
}
DesignOptions designOptions;
void designFact(const char* f, ...) {
    char b[160]; va_list a; va_start(a, f); vformat(b, sizeof b, f, a); va_end(a);
    IrqLock l; for (char* p = b; *p; p++) outb(0xE9, *p); outb(0xE9, '\n');
}
void designStep(const char* uc, const char* step) { designFact("S %s %s %u", uc, step, (uint32_t)kernel::uptimeUs()); }
void panic(const char* m) { asm volatile("cli"); kprintf("PANIC: %s\n", m); for (;;) asm volatile("hlt"); }

namespace screen {
void init() {
    for (int i = 0; i < 80 * ROWS; i++) vga[i] = 0x0720;
    outb(0x3D4, 0x0A); outb(0x3D5, 0x20);   // 커서 숨김
    outb(0x3F9, 0); outb(0x3FB, 0x80); outb(0x3F8, 1); outb(0x3F9, 0); outb(0x3FB, 3); outb(0x3FA, 7); outb(0x3FC, 0x0B);
}
void put(int r, int c, const char* s, uint8_t attr) { for (; *s && c < 80; s++) vga[r * 80 + c++] = attr << 8 | (uint8_t)*s; }
void led(int i, bool lit) {
    for (int r = 2; r < 5; r++) for (int c = 0; c < 9; c++) vga[r * 80 + 6 + i * 15 + c] = lit ? 0x09DB : 0x08B0;
}
}

// ---------------------------------------------------------------- PCI: 메인보드에 꽂힌 컨트롤러 찾기
static uint32_t pciRead(int b, int d, int f, int off) { outl(0xCF8, 0x80000000u | b << 16 | d << 11 | f << 8 | off); return inl(0xCFC); }
static void pciWrite(int b, int d, int f, int off, uint32_t v) { outl(0xCF8, 0x80000000u | b << 16 | d << 11 | f << 8 | off); outl(0xCFC, v); }
bool pciFindClass(uint32_t cls, PciDevice& o) {
    for (int b = 0; b < 4; b++) for (int d = 0; d < 32; d++) for (int f = 0; f < 8; f++) {
        if ((pciRead(b, d, f, 0) & 0xFFFF) == 0xFFFF || pciRead(b, d, f, 8) >> 8 != cls) continue;
        pciWrite(b, d, f, 4, (pciRead(b, d, f, 4) & 0xFFFF) | 6);  // 메모리 접근 + 버스 마스터(DMA) 허용
        o = {(uint8_t)b, (uint8_t)d, (uint8_t)f, pciRead(b, d, f, 0x10) & ~0xFu, (uint8_t)pciRead(b, d, f, 0x3C)};
        return true;
    }
    return false;
}
