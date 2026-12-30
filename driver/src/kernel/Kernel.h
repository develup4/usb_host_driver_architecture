// 문서 3장이 전제로 하는 "운영체제 바닥 층"의 최소 구현: 우선순위 스레드, 세마포어, 인터럽트, 로그.
#pragma once
#include <stddef.h>
#include <stdint.h>

inline void outb(uint16_t p, uint8_t v) { asm volatile("outb %0,%1" ::"a"(v), "Nd"(p)); }
inline void outw(uint16_t p, uint16_t v) { asm volatile("outw %0,%1" ::"a"(v), "Nd"(p)); }
inline void outl(uint16_t p, uint32_t v) { asm volatile("outl %0,%1" ::"a"(v), "Nd"(p)); }
inline uint8_t inb(uint16_t p) { uint8_t v; asm volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
inline uint16_t inw(uint16_t p) { uint16_t v; asm volatile("inw %1,%0" : "=a"(v) : "Nd"(p)); return v; }
inline uint32_t inl(uint16_t p) { uint32_t v; asm volatile("inl %1,%0" : "=a"(v) : "Nd"(p)); return v; }

extern "C" {
void* memcpy(void*, const void*, size_t);
void* memset(void*, int, size_t);
int memcmp(const void*, const void*, size_t);
size_t strlen(const char*);
int strcmp(const char*, const char*);
}

// 생성되는 동안 인터럽트를 막는 자물쇠. 단일 코어(문서 1.2.2)라서 이것으로 충분하다.
class IrqLock {
    uint32_t flags;
public:
    IrqLock() { asm volatile("pushf; pop %0; cli" : "=r"(flags)::"memory"); }
    ~IrqLock() { asm volatile("push %0; popf" ::"r"(flags) : "memory", "cc"); }
    IrqLock(const IrqLock&) = delete;
};

constexpr uint32_t FOREVER = 0xFFFFFFFF;

class Semaphore {
    int count;
public:
    explicit constexpr Semaphore(int initial = 0) : count(initial) {}
    bool wait(uint32_t timeoutMs = FOREVER);   // 시간 초과면 false
    void post();
    void reset(int n = 0) { count = n; }
};

template <typename T, int N> class RingQueue {
    T items[N];
    int head = 0, size = 0;
public:
    bool push(const T& v) { IrqLock l; if (size == N) return false; items[(head + size++) % N] = v; return true; }
    bool pop(T& v) { IrqLock l; if (!size) return false; v = items[head]; head = (head + 1) % N; size--; return true; }
    int length() const { return size; }
    void clear() { IrqLock l; head = size = 0; }
};

namespace kernel {
using ThreadFn = void (*)(void*);
void init();
uint32_t uptimeMs();
uint64_t uptimeUs();                       // 커널 진입 시점부터의 마이크로초
void sleepMs(uint32_t ms);
void createThread(const char* name, int priority, ThreadFn fn, void* arg);
void setIrqHandler(int irq, ThreadFn fn, void* arg);
void setTickHook(ThreadFn fn, void* arg);   // 1ms마다 인터럽트 문맥에서 호출
void startScheduler();
void printThreads();
void exitMachine(int code);

// 미리 만들어 둔 스레드를 빌려주는 풀(문서 3.1.1 "쓰레드의 할당은 Thread Pool을 통해 진행").
namespace threadPool {
void init(int workers);
bool run(const char* name, int priority, ThreadFn fn, void* arg);
}
}

int kformat(char* out, int cap, const char* fmt, ...);
void kprintf(const char* fmt, ...);        // 시리얼 + 화면
void klog(const char* tag, const char* fmt, ...); // [시간] [모듈] 메시지
void kputc(char c);
// 설계서의 어느 단계를 지금 실행했는지 0xE9 포트로 알린다. 웹 페이지가 받아서 설계서와 짝지어 보여준다.
void designStep(const char* useCase, const char* step);
void designFact(const char* fmt, ...);
// 후보구조 비교용 스위치. 모두 끄면 채택안, 켜면 설계서의 미채택안(또는 설계 원안)으로 동작한다.
struct DesignOptions {
    bool copyOnWrite;     // CA_02: 쓰기 데이터를 Pool에 복사해서 전송
    bool noFastTrack;     // CA_10: 연결할 때마다 디스크립터를 모두 확인
    bool addressList;     // CA_12: 빈 주소 목록의 맨 앞을 사용
    bool allowAll;        // CA_20: 일단 허용하고 거부된 클래스를 기록
    bool vidPidKey;       // CA_13 원안: Known Device의 키로 VID+PID만 사용
};
extern DesignOptions designOptions;
[[noreturn]] void panic(const char* msg);

namespace screen {
void init();
void put(int row, int col, const char* s, uint8_t attr);
void led(int index, bool lit);
}

struct PciDevice { uint8_t bus, dev, fn; uint32_t bar0; uint8_t irq; };
bool pciFindClass(uint32_t classCode, PciDevice& out); // class<<16 | sub<<8 | progIf
