// USB 메모리의 내용물(FAT16)을 만들고 들여다본다. 드라이버와는 별개인, "다른 PC에서 열어보기" 역할.
const S = 512, TOTAL = 32768, PER = 2, FAT = 64, ROOT = 512, RES = 1, FATAT = RES, ROOTAT = RES + 2 * FAT, DATA = ROOTAT + ROOT * 32 / S;
const text = s => new TextEncoder().encode(s);
export function formatStick() {
  const d = new Uint8Array(TOTAL * S), v = new DataView(d.buffer);
  d.set([0xEB, 0x3C, 0x90, ...text("BROWSER ")]); v.setUint16(11, S, true); d[13] = PER; v.setUint16(14, RES, true); d[16] = 2; v.setUint16(17, ROOT, true);
  v.setUint16(19, TOTAL, true); d[21] = 0xF8; v.setUint16(22, FAT, true); v.setUint16(24, 63, true); v.setUint16(26, 16, true); d[36] = 0x80; d[38] = 0x29;
  d.set(text("MY USB     FAT16   "), 43); d[510] = 0x55; d[511] = 0xAA;
  for (const f of [0, 1]) d.set([0xF8, 0xFF, 0xFF, 0xFF], (FATAT + f * FAT) * S);
  putFile(d, "HELLO.TXT", text("Hello! This file was read by your own USB driver.\n"));
  putFile(d, "TODO.TXT", text("1. Plug in the USB keyboard\n2. Type a command with it\n3. Unplug me while copying\n"));
  return d;
}
export function shortName(name) {
  const clean = s => s.toUpperCase().replace(/[^A-Z0-9_-]/g, ""), i = name.lastIndexOf(".");
  const base = clean(i > 0 ? name.slice(0, i) : name).slice(0, 8) || "FILE", ext = i > 0 ? clean(name.slice(i + 1)).slice(0, 3) : "";
  return ext ? `${base}.${ext}` : base;
}
export function putFile(d, name, bytes) {
  const v = new DataView(d.buffer), fat = FATAT * S, need = Math.ceil(bytes.length / (PER * S)), free = [];
  if (!bytes.length || listFiles(d).some(f => f.name === name)) return false;
  for (let c = 2; c < (TOTAL - DATA) / PER + 2 && free.length < need; c++) if (!v.getUint16(fat + c * 2, true)) free.push(c);
  let slot = -1; for (let i = 0; i < ROOT && slot < 0; i++) { const b = d[ROOTAT * S + i * 32]; if (!b || b === 0xE5) slot = ROOTAT * S + i * 32; }
  if (free.length < need || slot < 0) return false;
  free.forEach((c, i) => { d.set(bytes.subarray(i * PER * S, (i + 1) * PER * S), (DATA + (c - 2) * PER) * S); for (const f of [0, 1]) v.setUint16(fat + f * FAT * S + c * 2, free[i + 1] || 0xFFFF, true); });
  const [b, e = ""] = name.split("."); d.fill(0, slot, slot + 32); d.set(text(b.padEnd(8) + e.padEnd(3)), slot); d[slot + 11] = 0x20;
  v.setUint16(slot + 24, 0x5D21, true); v.setUint16(slot + 26, free[0], true); v.setUint32(slot + 28, bytes.length, true);
  return true;
}
export function listFiles(d) {
  const v = new DataView(d.buffer), out = [];
  for (let i = 0; i < ROOT; i++) {
    const at = ROOTAT * S + i * 32; if (!d[at]) break; if (d[at] === 0xE5 || d[at + 11] & 0x18) continue;
    const n = String.fromCharCode(...d.subarray(at, at + 11)), ext = n.slice(8).trim();
    out.push({ name: n.slice(0, 8).trim() + (ext ? "." + ext : ""), size: v.getUint32(at + 28, true), cluster: v.getUint16(at + 26, true) });
  }
  return out;
}
export function readFile(d, f) {
  const v = new DataView(d.buffer), out = new Uint8Array(f.size);
  for (let c = f.cluster, n = 0; n < f.size && c >= 2 && c < 0xFFF0; c = v.getUint16(FATAT * S + c * 2, true), n += PER * S)
    out.set(d.subarray((DATA + (c - 2) * PER) * S, (DATA + (c - 2) * PER) * S + Math.min(PER * S, f.size - n)), n);
  return out;
}
export function removeFile(d, name) {
  const v = new DataView(d.buffer), f = listFiles(d).find(x => x.name === name); if (!f) return;
  for (let c = f.cluster, n; c >= 2 && c < 0xFFF0; c = n) { n = v.getUint16(FATAT * S + c * 2, true); for (const k of [0, 1]) v.setUint16((FATAT + k * FAT) * S + c * 2, 0, true); }
  for (let i = 0; i < ROOT; i++) { const at = ROOTAT * S + i * 32, [b, e = ""] = name.split("."); if (String.fromCharCode(...d.subarray(at, at + 11)) === b.padEnd(8) + e.padEnd(3)) d[at] = 0xE5; }
}
