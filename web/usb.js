// 브라우저 안의 가상 USB 하드웨어: OHCI 컨트롤러(5포트)와 꽂을 수 있는 장치들.
// 드라이버(driver.elf)는 이것이 가짜인 줄 모르고 레지스터와 메모리로만 대화한다.
import { formatStick } from "./fat16.js";

export const NAK = "NAK", STALL = "STALL";
const u16 = (a, i) => a[i] | a[i + 1] << 8;
const u32 = (a, i) => (a[i] | a[i + 1] << 8 | a[i + 2] << 16 | a[i + 3] << 24) >>> 0;
const be32 = (a, i) => (a[i] << 24 | a[i + 1] << 16 | a[i + 2] << 8 | a[i + 3]) >>> 0;
const le32 = v => [v & 255, v >>> 8 & 255, v >>> 16 & 255, v >>> 24 & 255];
const hex = (v, n = 4) => v.toString(16).padStart(n, "0");

// ---------------------------------------------------------------- 장치 공통
export class UsbDevice {
  constructor({ kind, label, pid, product, iface, endpoints = [], power = 0, attributes = 0x80, deviceClass = 0, release = 1 }) {
    Object.assign(this, { kind, label, product, vid: 0x1209, pid });
    this.trace = () => {};
    this.deviceDescriptor = [18, 1, 0x10, 1, deviceClass, 0, 0, 64, 0x09, 0x12, pid & 255, pid >> 8, release, 1, 1, 2, 0, 1]; this.requests = 0;
    const eps = endpoints.flatMap(e => [7, 5, e.address, e.type, e.size & 255, e.size >> 8, e.interval || 0]);
    const total = 18 + eps.length;
    this.configDescriptor = [9, 2, total, 0, 1, 1, 0, attributes, power / 2, 9, 4, 0, 0, endpoints.length, ...iface, 0, ...eps];
    this.reset();
  }
  reset() { this.address = 0; this.configured = 0; this.halted = new Set(); this.stage = null; }
  setup(p) {
    this.requests++;
    const type = p[0], req = p[1], value = u16(p, 2), index = u16(p, 4), length = u16(p, 6);
    let r = this.standard(type, req, value, index);
    if (r === undefined) r = this.classRequest(type, req, value, index);
    this.stage = { data: Array.isArray(r) ? r.slice(0, length) : [], stall: r === undefined || r === STALL, in: !!(type & 0x80), after: null };
    if (type === 0 && req === 5) this.stage.after = () => { this.address = value; };
    this.trace(this, this.explain(type, req, value, index), this.stage.stall ? "거절(STALL)" : this.answer(type, req, value));
  }
  standard(type, req, value, index) {
    if (type === 0x80 && req === 6) {
      const n = value & 255;
      if (value >> 8 === 1) return this.deviceDescriptor;
      if (value >> 8 === 2) return this.configDescriptor;
      if (value >> 8 === 3) {
        if (!n) return [4, 3, 9, 4];
        const s = [...(n === 1 ? "Browser Lab" : this.product)];
        return [2 + s.length * 2, 3, ...s.flatMap(c => [c.charCodeAt(0) & 255, c.charCodeAt(0) >> 8])];
      }
      return STALL;
    }
    if (type === 0 && req === 5) return [];
    if (type === 0 && req === 9) { this.configured = value; return []; }
    if (type === 0x02 && req === 1 && value === 0) { this.halted.delete(index); return []; }
  }
  classRequest() { return STALL; }
  explain(type, req, value) {
    if (type === 0x80 && req === 6) return { 1: "너는 누구니? (제조사, 제품 번호)", 2: "어떤 기능과 통로가 있니?", 3: "이름이 뭐니?" }[value >> 8] || "정보 요청";
    if (type === 0 && req === 5) return `앞으로 네 주소는 ${value}번이야`;
    if (type === 0 && req === 9) return value ? "이제 정식으로 동작해도 좋아" : "이제 쉬어도 좋아 (안전하게 제거)";
    if (type === 0x02 && req === 1) return "막힌 통로를 풀어줘";
    if (type === 0x21 && req === 10) return "눌린 키가 바뀔 때만 알려줘";
    if (type === 0x21 && req === 0xFF) return "통신을 처음부터 다시 하자";
    return `요청 ${hex(type, 2)} ${hex(req, 2)}`;
  }
  answer(type, req, value) {
    if (type === 0x80 && req === 6) {
      if (value >> 8 === 1) return `${hex(this.vid)}:${hex(this.pid)}`;
      if (value >> 8 === 2) return `${this.label}, 통로 ${this.configDescriptor[13]}개, ${this.configDescriptor[8] * 2} mA`;
      if (value >> 8 === 3) return `"${this.product}"`;
    }
    return "확인";
  }
  // 엔드포인트 0(제어 통로)의 데이터/상태 단계
  controlIn(max) {
    const s = this.stage; if (!s || s.stall) return STALL;
    if (s.in) return Uint8Array.from(s.data.splice(0, max));
    s.after?.(); s.after = null; return new Uint8Array(0);
  }
  controlOut() { return this.stage?.stall ? STALL : "ACK"; }
  in() { return NAK; }
  out() { return STALL; }
  find(address) { return this.address === address ? this : null; }
}

// ---------------------------------------------------------------- USB 메모리 (SCSI 명령을 USB에 실어 나른다)
export class StorageDevice extends UsbDevice {
  constructor(image) {
    super({ kind: "stick", label: "USB 메모리", pid: 1, product: "Browser USB Stick", iface: [8, 6, 0x50], endpoints: [{ address: 0x81, type: 2, size: 64 }, { address: 2, type: 2, size: 64 }] });
    this.image = image || formatStick();
  }
  reset() { super.reset(); this.phase = "command"; this.sense = [0, 0]; }
  classRequest(type, req) {
    if (type === 0x21 && req === 0xFF) { this.phase = "command"; return []; }
    if (type === 0xA1 && req === 0xFE) return [0];
    return STALL;
  }
  out(ep, bytes) {
    if (this.halted.has(ep)) return STALL;
    if (this.phase === "command") {
      if (bytes.length !== 31 || u32(bytes, 0) !== 0x43425355) { this.halted.add(2); return STALL; }
      this.tag = u32(bytes, 4); this.command(bytes.slice(15, 31), u32(bytes, 8)); return "ACK";
    }
    if (this.phase === "receive") {
      this.image.set(bytes.subarray(0, this.left), this.at); this.at += bytes.length; this.left -= bytes.length;
      if (this.left <= 0) { this.phase = "status"; this.onWrite?.(); }
      return "ACK";
    }
    return NAK;
  }
  in(ep, max) {
    if (this.halted.has(ep)) return STALL;
    if (this.phase === "send") {
      const part = this.reply.subarray(this.at, this.at + Math.min(max, this.left)); this.at += part.length; this.left -= part.length;
      if (this.left <= 0) this.phase = "status";
      return part;
    }
    if (this.phase === "status") { this.phase = "command"; return Uint8Array.from([0x55, 0x53, 0x42, 0x53, ...le32(this.tag), 0, 0, 0, 0, this.failed ? 1 : 0]); }
    return NAK;                       // 물어볼 것이 없으면 "아직"이라고만 답한다
  }
  command(c, length) {
    this.failed = false; const sectors = this.image.length / 512, lba = be32(c, 2), n = c[7] << 8 | c[8];
    const send = (bytes, name) => { this.reply = Uint8Array.from(bytes); this.at = 0; this.left = Math.min(length, this.reply.length); this.phase = this.left ? "send" : "status"; this.trace(this, name, "성공"); };
    switch (c[0]) {
      case 0x00: return send([], "준비됐니?");
      case 0x03: return send([0x70, 0, this.sense[0], 0, 0, 0, 0, 10, 0, 0, 0, 0, this.sense[1], 0, 0, 0, 0, 0], "무슨 문제였니?");
      case 0x12: return send([0, 0x80, 4, 2, 31, 0, 0, 0, ...[..."Browser USB Stick       1.0 "].map(x => x.charCodeAt(0))], "어떤 디스크니?");
      case 0x25: return send([...le32(sectors - 1).reverse(), 0, 0, 2, 0], "용량이 얼마니?");
      case 0x28: case 0x2A:
        if (lba + n > sectors) break;
        this.at = lba * 512; this.left = Math.min(length, n * 512); this.reply = this.image;
        this.phase = !this.left ? "status" : c[0] === 0x28 ? "send" : "receive";
        return this.trace(this, c[0] === 0x28 ? "데이터 읽기" : "데이터 쓰기", n * 512, true);
    }
    this.failed = true; this.sense = [5, 0x20]; this.phase = "status"; if (length) this.halted.add(0x81);
    this.trace(this, `모르는 명령 ${hex(c[0], 2)}`, "실패");
  }
}

// ---------------------------------------------------------------- 키보드와 마우스
// 실제로도 QEMU의 키보드와 마우스는 VID/PID가 같다. 그 상황을 그대로 옮겨 둘의 번호를 맞췄다(제품 버전만 다름)
class HidDevice extends UsbDevice {
  reset() { super.reset(); this.reports = []; }
  classRequest(type) { return type === 0x21 ? [] : STALL; }
  in() { if (!this.configured || !this.reports.length) return NAK; const r = this.reports.shift(); this.report(r); return Uint8Array.from(r); }
}
const LOW = "abcdefghijklmnopqrstuvwxyz1234567890\n\x1b\b\t -=[]\\#;'`,./", HIGH = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\x1b\b\t _+{}|~:\"~<>?";
export class KeyboardDevice extends HidDevice {
  constructor() { super({ kind: "kbd", label: "키보드", pid: 2, product: "Browser Keyboard", iface: [3, 1, 1], endpoints: [{ address: 0x81, type: 3, size: 8, interval: 10 }], power: 100 }); }
  type(text) {
    for (const ch of text) {
      let i = LOW.indexOf(ch), shift = 0; if (i < 0) { i = HIGH.indexOf(ch); shift = 2; }
      if (i >= 0) this.reports.push([shift, 0, i + 4, 0, 0, 0, 0, 0], [0, 0, 0, 0, 0, 0, 0, 0]);
    }
  }
  report(r) { if (r[2]) { const c = (r[0] ? HIGH : LOW)[r[2] - 4]; this.trace(this, "눌린 키 있니?", c === "\n" ? "Enter" : c === " " ? "Space" : c, true); } }
}
export class MouseDevice extends HidDevice {
  constructor() { super({ kind: "mouse", label: "마우스", pid: 2, release: 2, product: "Browser Mouse", iface: [3, 1, 2], endpoints: [{ address: 0x81, type: 3, size: 4, interval: 10 }], power: 100 }); }
  move(b, dx, dy) { const c = v => Math.max(-127, Math.min(127, Math.round(v))) & 255; if (this.reports.length < 3) this.reports.push([b, c(dx), c(dy), 0]); }
  report(r) { this.trace(this, "움직였니?", `x ${r[1] << 24 >> 24}, y ${r[2] << 24 >> 24}${r[0] ? ", 클릭" : ""}`, true); }
}
export class CardReaderDevice extends UsbDevice {
  constructor() { super({ kind: "card", label: "카드 리더", pid: 4, product: "Browser Card Reader", iface: [0x0B, 0, 0], power: 100 }); }
}

// ---------------------------------------------------------------- 포트: 루트 허브와 외장 허브가 함께 쓴다
class Port {
  constructor() { this.device = null; this.status = 0x100; }
  attach(d) { d.reset(); this.device = d; this.status |= 1 | 1 << 16; }
  detach() { const d = this.device; this.device = null; if (this.status & 2) this.status |= 1 << 17; this.status = this.status & ~0x13 | 1 << 16; return d; }
  finishReset() { this.status &= ~0x10; if (this.device) { this.device.reset(); this.status |= 2; } this.status |= 1 << 20; }
  find(address) { return this.device && this.status & 2 ? this.device.find(address) : null; }
}
export class HubDevice extends UsbDevice {
  constructor() { super({ kind: "hub", label: "허브", pid: 5, product: "Browser USB Hub", deviceClass: 9, iface: [9, 0, 0], endpoints: [{ address: 0x81, type: 3, size: 1, interval: 12 }], attributes: 0xE0 }); this.ports = [0, 1, 2, 3].map(() => new Port()); }
  reset() { super.reset(); for (const p of this.ports || []) { p.status = 0; } }
  classRequest(type, req, value, index) {
    const p = this.ports[index - 1];
    if (type === 0xA0 && req === 6) return [9, 0x29, 4, 9, 0, 5, 0, 0, 0xFF];
    if (type === 0xA0 && req === 0) return [0, 0, 0, 0];
    if (type === 0xA3 && p) return le32(p.status);
    if (type === 0x23 && p) {
      if (req === 3 && value === 8) { p.status |= 0x100; if (p.device) p.status |= 1 | 1 << 16; }
      if (req === 3 && value === 4) p.finishReset();
      if (req === 1 && value >= 16) p.status &= ~(1 << value);
      if (req === 1 && value === 1) p.status &= ~2;
      return [];
    }
    return type === 0x20 ? [] : STALL;
  }
  explain(type, req, value, index) {
    if (type === 0xA0 && req === 6) return "포트가 몇 개니?";
    if (type === 0xA3) return `${index}번 포트 상태가 어때?`;
    if (type === 0x23) return req === 3 ? `${index}번 포트 ${value === 8 ? "전원 켜줘" : "리셋해줘"}` : value === 1 ? `${index}번 포트 꺼줘` : `${index}번 포트 변화 확인했어`;
    return super.explain(type, req, value, index);
  }
  answer(type, req, value) { return type === 0xA0 && req === 6 ? "4개" : super.answer(type, req, value); }
  in() { let bits = 0; this.ports.forEach((p, i) => { if (p.status >> 16) bits |= 2 << i; }); return this.configured && bits ? Uint8Array.of(bits) : NAK; }
  find(address) { if (this.address === address) return this; for (const p of this.ports) { const d = p.find(address); if (d) return d; } return null; }
  attach(i, d) { const p = this.ports[i]; d.reset(); p.device = d; if (p.status & 0x100) p.status |= 1 | 1 << 16; }
  detach(i) { return this.ports[i].detach(); }
}

// ---------------------------------------------------------------- OHCI 호스트 컨트롤러
const R = { Control: 1, Command: 2, Status: 3, Enable: 4, Disable: 5, Hcca: 6, ControlHead: 8, BulkHead: 10, Interval: 13, Number: 15, DescA: 18, RhStatus: 20, Port: 21 };
export class OhciController {
  static BASE = 0xA0000;                         // v86가 외부 장치에 열어주는 구역(0xA0000~0xBFFFF)의 빈 앞부분
  static IRQ = 11;
  constructor(cpu) {
    this.cpu = cpu; this.ports = [0, 1, 2, 3, 4].map(() => new Port()); this.regs = new Uint32Array(64); this.nextFrame = 0; this.resets = new Map(); this.bytes = 0;
    this.resetRegisters();
    // PCI 명함: 드라이버는 종류 0C0310(직렬버스/USB/OHCI)을 보고 찾아온다
    const space = new Array(256).fill(0), put = (o, ...b) => b.forEach((x, i) => { space[o + i] = x; });
    put(0, 0x34, 0x12, 0x55, 0x44, 6, 0, 0, 0, 1, 0x10, 3, 0x0C); put(0x10, ...le32(OhciController.BASE)); put(0x3C, OhciController.IRQ, 1);
    cpu.devices.pci.register_device({ name: "ohci", pci_id: 9 << 3, pci_space: space, pci_bars: [] });
  }
  resetRegisters() { this.regs.fill(0); this.regs[0] = 0x10; this.regs[R.Interval] = 0x2EDF; this.regs[R.DescA] = 5 | 1 << 24; this.done = 0; this.irq(); }
  irq() {
    const on = !!(this.regs[R.Status] & this.regs[R.Enable] & 0x7FFFFFFF) && !!(this.regs[R.Enable] >>> 31);
    if (on !== this.irqOn) { this.irqOn = on; on ? this.cpu.device_raise_irq(OhciController.IRQ) : this.cpu.device_lower_irq(OhciController.IRQ); }
  }
  raise(bit) { this.regs[R.Status] |= bit; this.irq(); }
  // v86는 32비트 접근을 1바이트씩 네 번으로 쪼개 넘긴다. 읽기는 나눠 주고, 쓰기는 모았다가 마지막에 반영한다
  read8(a) { return this.read(a & 0xFFC) >>> (a & 3) * 8 & 255; }
  write8(a, v) { const s = (a & 3) * 8; this.latch = s ? this.latch | v << s : v; if (s === 24) this.write(a & 0xFFC, this.latch >>> 0); }
  read(a) {
    const i = a >> 2;
    if (i >= R.Port && i < R.Port + 5) return this.ports[i - R.Port].status;
    return i === R.Disable ? this.regs[R.Enable] : this.regs[i] | 0;
  }
  write(a, v) {
    const i = a >> 2;
    if (i >= R.Port && i < R.Port + 5) return this.writePort(i - R.Port, v);
    if (i === R.Status) this.regs[i] &= ~v;
    else if (i === R.Enable) this.regs[i] |= v;
    else if (i === R.Disable) this.regs[R.Enable] &= ~v;
    else if (i === R.Command) { if (v & 1) this.resetRegisters(); }
    else if (i === 0 || i === R.DescA || i === R.Number || i === R.RhStatus) return;
    else this.regs[i] = v;
    this.irq();
  }
  writePort(n, v) {
    const p = this.ports[n];
    if (v & 1) p.status &= ~2;
    if (v & 0x10 && p.status & 1) { p.status |= 0x10; this.resets.set(n, 10); }    // 리셋 신호는 10ms 걸린다
    p.status &= ~(v & 0x1F0000);
  }
  attach(n, d) { this.ports[n].attach(d); this.raise(1 << 6); }
  detach(n) { const d = this.ports[n].detach(); this.raise(1 << 6); return d; }
  find(address) { for (const p of this.ports) { const d = p.find(address); if (d) return d; } return null; }

  // USB는 1ms마다 한 프레임씩 굴러간다. now는 에뮬레이터의 가상 시각(ms).
  timer(now) {
    if ((this.regs[R.Control] >> 6 & 3) !== 2) { this.nextFrame = now + 1; return 100; }
    if (now - this.nextFrame > 20) this.nextFrame = now;
    while (now >= this.nextFrame) { this.frame(); this.nextFrame++; }
    return this.nextFrame - now;
  }
  frame() {
    const m = this.cpu.mem32s, hcca = this.regs[R.Hcca] >>> 2, n = this.regs[R.Number] = this.regs[R.Number] + 1 & 0xFFFF, c = this.regs[R.Control];
    for (const [p, left] of this.resets) if (left > 1) this.resets.set(p, left - 1); else { this.resets.delete(p); this.ports[p].finishReset(); this.raise(1 << 6); }
    m[hcca + 32] = n;
    this.budget = 19 * 64;                                     // 12Mbps에서 1ms에 실을 수 있는 벌크 데이터(64바이트 19개)
    if (c & 4) this.list(m[hcca + (n & 31)]);
    if (c & 0x10) this.list(this.regs[R.ControlHead]);
    if (c & 0x20) this.list(this.regs[R.BulkHead]);
    if (this.done && !(this.regs[R.Status] & 2)) { m[hcca + 33] = this.done; this.done = 0; this.raise(2); }
  }
  list(ed) { const m = this.cpu.mem32s; for (let guard = 0; ed && guard < 300; guard++) { this.endpoint(ed); ed = m[(ed >>> 2) + 3] & ~15; } }

  endpoint(ed) {
    const m = this.cpu.mem32s, e = ed >>> 2, f = m[e];
    while (!(m[e] & 1 << 14) && !(m[e + 2] & 1) && ((m[e + 2] & ~15) >>> 0) !== m[e + 1] && this.budget > 0) {
      const td = (m[e + 2] & ~15) >>> 0, t = td >>> 2, dir = f >> 11 & 3, pid = dir === 1 || dir === 2 ? dir : m[t] >> 19 & 3;
      const size = f >> 16 & 0x7FF, ep = f >> 7 & 15, at = m[t + 1], left = at ? m[t + 3] - at + 1 : 0;
      const device = this.find(f & 127);
      const result = device ? this.packet(device, pid, ep, at, Math.min(size, left)) : 5;
      if (result === NAK) return;
      let code = 0, finished = false;
      if (typeof result === "object") {
        this.budget -= Math.max(result.n, 8) ; this.bytes += result.n; m[e + 2] ^= 2;
        if (result.n >= left) { m[t + 1] = 0; finished = true; } else { m[t + 1] = at + result.n; finished = pid === 2 && result.n < size; }
      } else { code = result; finished = true; }
      if (!finished) continue;
      m[t] = (m[t] & 0x0FFFFFFF | code << 28) >>> 0;
      m[e + 2] = (m[t + 2] & ~15 | m[e + 2] & 2 | (code ? 1 : 0)) >>> 0;     // 실패하면 이 줄을 멈춰 세운다
      m[t + 2] = this.done; this.done = td;
    }
  }
  packet(d, pid, ep, at, n) {
    const bytes = pid === 2 ? null : this.cpu.mem8.slice(at, at + n);
    let r;
    if (pid === 0) { d.setup(bytes); r = "ACK"; }
    else if (pid === 1) r = ep ? d.out(ep, bytes) : d.controlOut(bytes);
    else r = ep ? d.in(ep | 0x80, n) : d.controlIn(n);
    if (r === NAK) return NAK;
    if (r === STALL) return 4;
    if (pid !== 2) return { n };
    if (r.length) this.cpu.write_blob(r, at);
    return { n: r.length };
  }
}
