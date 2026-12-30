"""문서의 유스케이스(UC_01~08)와 성능 요구(NFR_01, 02)를 실제로 돌려 확인한다."""
import hashlib, os, re, sys, tempfile, time, traceback
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Machine, make_flash, make_stick, read_stick

T = tempfile.mkdtemp(prefix="usbtest"); results = []; tests = []
READY = r"addr (\d+) ready in (\d+) ms( \(known device, fast track\))?:"

def test(name):
    def deco(f): tests.append((name, f)); return f
    return deco
def fresh(n=0, files=None, **kw):
    flash = T + "/flash.img"; make_flash(flash); sticks = []
    for i in range(n):
        p = f"{T}/stick{i+1}.img"; make_stick(p, files=files); sticks.append((f"stick{i+1}", p))
    return Machine(flash, sticks, **kw)
def boot(m): return m.expect(r"INITIATED at (\d+) us", timeout=15)
def plug(m, *a, timeout=10, **kw):
    at = m.mark(); m.plug(*a, **kw); r = m.expect(READY, at, timeout); return int(r[1]), int(r[2]), bool(r[3])
def leds(m):
    f = T + "/vga"; m.qmp("pmemsave", val=0xB8000, size=4000, filename=f); d = open(f, "rb").read()
    return [d[(3 * 80 + 8 + i * 15) * 2] == 0xDB for i in range(5)]
def steady(m, want):
    for _ in range(30):
        m.settle(0.15)
        if [leds(m) for _ in range(3)] == [want] * 3: return
    raise AssertionError(f"LED {leds(m)} != {want}")

@test("UC_01 시작 / NFR_02 부팅 100ms 이내에 LED 점멸")
def _():
    m = fresh()
    try:
        boot(m); us = int(re.search(r"LED on at (\d+) us", m.log)[1]); assert us < 100_000
        seen = {tuple(leds(m)) for _ in range(40) if not time.sleep(0.03)}
        assert (True,) * 5 in seen and (False,) * 5 in seen, seen
        steady(m, [False] * 5); return f"{us/1000:.1f} ms"
    finally: m.close()

@test("UC_03 연결 / NFR_01 설정 500ms 이내 / 이력 장치는 재부팅 뒤에도 빠른 연결")
def _():
    m = fresh(1)
    try:
        boot(m); _, first, known = plug(m, "usb-storage", "stick1", 2); assert first < 500 and not known
        m.expect("storage, 32 MB"); steady(m, [False, True, False, False, False])
        m.unplug("stick1"); m.expect("addr 1 released"); steady(m, [False] * 5)
        _, second, known = plug(m, "usb-storage", "stick1", 2); assert known; m.settle(0.5)
    finally: m.close()
    m = Machine(T + "/flash.img", [("stick1", T + "/stick1.img")])
    try:
        boot(m); m.expect("loaded 1 entries into KnownDevice"); _, third, known = plug(m, "usb-storage", "stick1", 1); assert known
        return f"처음 {first} ms, 다시 {second} ms, 재부팅 후 {third} ms"
    finally: m.close()

@test("UC_06 장치 정보 조회")
def _():
    m = fresh(1)
    try:
        boot(m); plug(m, "usb-storage", "stick1", 1); plug(m, "usb-kbd", "kbd", 3)
        r = m.send("devices", r"addr   2 .*?addr   1 .*?\n"); assert "Storage" in r[0] and "HID" in r[0] and "slot 3" in r[0]
    finally: m.close()

@test("UC_07 읽기 + UC_08 쓰기: 3MB 파일을 USB 안에서 복사한 뒤 PC에서 비교")
def _():
    blob = os.urandom(3_000_123); m = fresh(1, {"SRC.BIN": blob, "HELLO.TXT": b"hello from the stick"})
    try:
        boot(m); plug(m, "usb-storage", "stick1", 1); m.expect("storage, 32 MB")
        m.send("cat 1 HELLO.TXT", "hello from the stick")
        m.send("write 1 NOTE.TXT written by my own usb driver", "saved")
        m.send("copy 1 SRC.BIN DST.BIN", r"  copied", timeout=90)
        rate = m.send("bench 1 4096", r"bench: ok.*?(\d+) KB/s", timeout=60)[1]; slow = m.send("bench 1 256 64", r"bench: ok.*?(\d+) KB/s", timeout=60)[1]
    finally: m.close()
    p = T + "/stick1.img"
    assert read_stick(p, "NOTE.TXT") == b"written by my own usb driver"
    assert hashlib.sha256(read_stick(p, "DST.BIN")).digest() == hashlib.sha256(blob).digest()
    assert os.system(f"fsck.fat -n {p} >/dev/null") == 0
    return f"sha256 일치. 4096바이트씩 {rate} KB/s, 64바이트씩 {slow} KB/s"

@test("USB 키보드로 명령을 직접 타이핑")
def _():
    m = fresh(1, {"HELLO.TXT": b"typed on usb keyboard"})
    try:
        boot(m); plug(m, "usb-storage", "stick1", 1); plug(m, "usb-kbd", "kbd", 2); m.settle(0.3); m.type("cat 1 hello.txt\n"); m.expect("typed on usb keyboard", timeout=5)
    finally: m.close()

@test("UC_04 안전하게 제거 후 다시 꽂기")
def _():
    m = fresh(1)
    try:
        boot(m); plug(m, "usb-storage", "stick1", 1); m.expect("storage, 32 MB")
        m.send("eject 1", r"detach requested \(OK\).*addr 1 released, 0 device\(s\) left, 0 pipe"); steady(m, [False] * 5)
        m.send("ls 1", "no storage at address 1"); m.unplug("stick1"); m.settle(0.3); plug(m, "usb-storage", "stick1", 1); m.expect("storage, 32 MB.*storage, 32 MB")
    finally: m.close()

@test("UC_05 복사 도중 갑자기 뽑아도 멈추지 않고, 기존 파일도 무사")
def _():
    blob = os.urandom(3_000_000); m = fresh(1, {"SRC.BIN": blob})
    try:
        boot(m); plug(m, "usb-storage", "stick1", 1); m.expect("storage, 32 MB"); at = m.mark()
        m.serial.sendall(b"copy 1 SRC.BIN DST.BIN\n"); m.settle(1.0); assert "copied" not in m.log[at:], "복사가 먼저 끝나버림"
        m.unplug("stick1"); m.expect("copy failed.*unplugged.*addr 1 released, 0 device", at, 30)
        plug(m, "usb-storage", "stick1", 1); m.expect("storage, 32 MB", at)
    finally: m.close()
    assert read_stick(T + "/stick1.img", "SRC.BIN") == blob

@test("허브: 자식 장치 인식, 조상 슬롯 LED, 허브째 뽑으면 자식도 정리")
def _():
    m = fresh(1)
    try:
        boot(m); plug(m, "usb-hub", "hub", 4); at = m.mark(); plug(m, "usb-storage", "stick1", "4.1"); m.expect("storage, 32 MB", at); plug(m, "usb-kbd", "kbd", "4.3")
        m.send("devices", r"slot 4 \(hub\).*slot 4 \(hub\)"); steady(m, [False, False, False, True, False])
        m.unplug("hub"); m.expect(r"released, 0 device\(s\) left, 0 pipe"); steady(m, [False] * 5)
    finally: m.close()

@test("OS가 허용하지 않은 클래스(스마트카드)는 거부")
def _():
    m = fresh()
    try: boot(m); m.plug("usb-ccid", "card", 1); m.expect("rejected device .* class is not allowed"); plug(m, "usb-kbd", "k", 2)
    finally: m.close()

@test("차단 목록: 재부팅 뒤에도 거부")
def _():
    m = fresh()
    try: boot(m); plug(m, "usb-kbd", "k", 1); m.send("block 1", "blacklist.*released"); m.unplug("k"); m.settle(0.3); m.plug("usb-kbd", "k", 1); m.expect("rejected device .* blacklist"); m.settle(0.5)
    finally: m.close()
    m = Machine(T + "/flash.img")
    try: boot(m); m.plug("usb-kbd", "k", 1); m.expect("rejected device .* blacklist")
    finally: m.close()

@test("전력이 부족하면 거부, 확보되면 연결")
def _():
    m = fresh()
    try:
        boot(m); m.send("power 150", "150 mA available"); plug(m, "usb-kbd", "k1", 1); m.plug("usb-kbd", "k2", 2); m.expect("rejected device .* not enough power")
        m.unplug("k1"); m.unplug("k2"); m.expect("released, 0 dev"); m.settle(0.3); plug(m, "usb-kbd", "k3", 2)
    finally: m.close()

@test("VID/PID가 같은 키보드와 마우스를 구분")
def _():
    m = fresh()
    try: boot(m); plug(m, "usb-kbd", "k", 1); _, _, known = plug(m, "usb-mouse", "ms", 2); r = m.send("devices", r"addr   2  (\S{4}:\S{4}) .*?addr   1  (\S{4}:\S{4}) "); assert r[1] == r[2] and not known; return r[1]
    finally: m.close()

@test("같은 USB 메모리 모델 5개를 꽂은 채 부팅: 모두 500ms 이내")
def _():
    m = fresh(5, cold=[f"usb-storage,drive=stick{i},id=s{i},bus=ohci.0,port={i}" for i in range(1, 6)])
    try:
        for _ in range(100):
            m.settle(0.1); t = [int(x[1]) for x in re.findall(READY, m.log)]
            if len(t) == 5: break
        assert len(t) == 5 and max(t) < 500, t; return f"{t} ms"
    finally: m.close()

@test("135회 꽂고 빼기: 주소가 127 다음 1로 돌아오고 새는 자원 없음")
def _():
    m = fresh()
    try:
        boot(m); got = []
        for _ in range(135):
            got.append(plug(m, "usb-kbd", "k", 1)[0]); at = m.mark(); m.unplug("k"); m.expect(r"released, 0 device\(s\) left, 0 pipe buffer\(s\) lent", at)
        assert got == [i % 127 + 1 for i in range(135)], got
    finally: m.close()

@test("QA_05 허브를 엮어 127대 동시 연결, 128번째는 거절")
def _():
    m = fresh()
    try:
        boot(m); n = 0; roots = []
        def add(kind, port):
            nonlocal n; n += 1; at = m.mark(); m.plug(kind, f"d{n}", port); m.expect(READY, at, 15)
            if kind == "usb-hub": m.expect("has 8 ports", at)
        for r in range(1, 6):
            add("usb-hub", r); roots.append(f"d{n}")
            for p in range(1, 9):
                if p <= 2 or (r == 1 and p == 3):
                    add("usb-hub", f"{r}.{p}")
                    for q in range(1, 3 if p == 3 else 9): add("usb-kbd", f"{r}.{p}.{q}")
                else: add("usb-kbd", f"{r}.{p}")
        assert n == 127, n
        m.plug("usb-kbd", "extra", "1.3.3"); m.expect("rejected device .* 127 addresses")
        at = m.mark()
        m.send("devices", r"addr   1 ", timeout=20)
        for d in roots: m.unplug(d)
        m.expect(r"released, 0 device\(s\) left, 0 pipe", at, 60); return "127대"
    finally: m.close()

@test("UC_02 종료: 모든 장치 해제, LED 꺼짐")
def _():
    m = fresh(1)
    try:
        boot(m); plug(m, "usb-hub", "h", 1); plug(m, "usb-kbd", "k", "1.1"); plug(m, "usb-storage", "stick1", 2); m.settle(3)
        m.send("halt", r"released, 0 device\(s\) left, 0 pipe.*HALTED"); steady(m, [False] * 5)
    finally: m.close()

want = sys.argv[1] if len(sys.argv) > 1 else ""
for name, f in tests:
    if want not in name: continue
    t = time.time()
    try: note = f() or ""; ok = True
    except Exception as e: ok = False; note = str(e) if isinstance(e, AssertionError) else traceback.format_exc()
    results.append(ok); print(f"{'PASS' if ok else 'FAIL'}  {name}  [{time.time()-t:.1f}s]  {note}", flush=True)
print(f"\n{sum(results)}/{len(results)} passed"); sys.exit(not all(results))
