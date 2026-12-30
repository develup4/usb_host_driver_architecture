// 가상 PC 한 대. v86(오픈소스 x86 에뮬레이터)에 가상 USB 컨트롤러를 달고 driver.elf를 부팅한다.
import { V86, v86 } from "./v86.js";
import { OhciController } from "./usb.js";

// 가상 시계: PC가 할 일이 있을 때는 실제 시간만큼, 쉬고 있으면 다음 사건까지 건너뛴다.
// 브라우저 타이머가 4ms보다 촘촘하지 못해도 드라이버는 정확한 1ms 박자를 느낀다.
const clock = { base: 0, real: 0, running: false };
const now = () => clock.running ? clock.base + performance.now() - clock.real : clock.base;
v86.microtick = now;

export async function createMachine({ wasm, driver, flash, onSerial, onLeds, onDesign }) {
  clock.base = 0; clock.running = false;
  const emulator = new V86({
    wasm_fn: async env => (await WebAssembly.instantiate(wasm, env)).instance.exports,
    memory_size: 32 << 20, vga_memory_size: 1 << 20, multiboot: { buffer: driver.buffer }, hda: { buffer: flash.buffer },
    autostart: false, disable_keyboard: true, disable_mouse: true, disable_speaker: true,
  });
  await new Promise(r => emulator.add_listener("emulator-ready", r));
  const vm = emulator.v86, cpu = vm.cpu; vm.next_tick = () => {};        // 박자는 아래 pump가 맡는다
  emulator.add_listener("serial0-output-byte", b => onSerial(String.fromCharCode(b)));

  // 글자 화면 메모리(0xB8000). 드라이버가 LED를 여기에 그리므로 그대로 읽어 화면의 LED를 켠다
  const text = new Uint8Array(0x20000);
  let ledsDirty = true;
  cpu.vga_memory_read8 = a => a < 0xA1000 ? usb.read8(a) : text[a & 0x1FFFF];
  cpu.vga_memory_write8 = (a, v) => { if (a < 0xA1000) usb.write8(a, v); else { text[a & 0x1FFFF] = v; ledsDirty = true; } };
  const lit = i => text[0x18000 + (3 * 80 + 8 + i * 15) * 2] === 0xDB;

  // 드라이버가 "설계서의 몇 번 단계를 실행했다"고 알리는 포트
  let mark = ""; cpu.io.register_write(0xE9, {}, b => { if (b === 10) { onDesign(mark); mark = ""; } else mark += String.fromCharCode(b); });

  const usb = new OhciController(cpu), hardwareTimers = cpu.run_hardware_timers.bind(cpu);
  cpu.run_hardware_timers = (acpi, t) => Math.min(hardwareTimers(acpi, t), usb.timer(t));

  let on = true, target = 0, last = performance.now(), timer;
  function pump() {
    if (!on) return;
    const start = performance.now(); target += Math.min(start - last, 100); last = start;
    if (target - clock.base > 200) target = clock.base + 200;            // 느린 기기나 숨은 탭에서는 시간을 버린다
    try {
      while (clock.base < target && performance.now() - start < 12) {
        clock.real = performance.now(); clock.running = true;
        const idle = cpu.main_loop();
        clock.base = now(); clock.running = false;
        if (idle > 0) clock.base = Math.min(Math.max(target, clock.base), clock.base + idle);
      }
    } catch (e) { on = false; clock.running = false; if (e !== "HALT") throw e; }
    if (ledsDirty) { ledsDirty = false; onLeds([0, 1, 2, 3, 4].map(lit)); }
    timer = setTimeout(pump, 4);
  }
  pump();
  return {
    usb, cpu, uptime: () => clock.base,
    send: s => emulator.serial0_send(s),
    stop() { on = false; clearTimeout(timer); vm.unregister_yield(); emulator.remove_listener?.("serial0-output-byte", onSerial); },
  };
}
