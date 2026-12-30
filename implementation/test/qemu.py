"""QEMU를 띄우고, 가상 USB 장치를 꽂고 빼고, 드라이버의 명령창과 대화한다."""
import atexit, json, os, re, socket, subprocess, tempfile, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

class Machine:
    def __init__(self, flash, sticks=(), cold=(), ports=5, display="none"):
        self.dir = tempfile.mkdtemp(prefix="usbdrv")
        ser, qmp = self.dir + "/serial", self.dir + "/qmp"
        cmd = ["qemu-system-x86_64", "-m", "128", "-kernel", ROOT + "/build/driver.elf", "-display", display, "-no-reboot",
               "-drive", f"if=ide,format=raw,file={flash}", "-device", f"pci-ohci,id=ohci,num-ports={ports}",
               "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
               "-serial", f"unix:{ser},server=on,wait=on", "-qmp", f"unix:{qmp},server=on,wait=off"]
        for name, path in sticks:
            cmd += ["-blockdev", f"driver=raw,node-name={name},file.driver=file,file.filename={path}"]
        for d in cold: cmd += ["-device", d]
        self.p = subprocess.Popen(cmd, stderr=subprocess.PIPE, text=True)
        atexit.register(self.p.kill)                 # 테스트가 중간에 죽어도 QEMU를 남기지 않는다
        self.serial = self._connect(ser); self.serial.settimeout(0.05)
        self.q = self._connect(qmp).makefile("rw"); self.q.readline(); self.qmp("qmp_capabilities")
        self.log = ""
    def _connect(self, path):
        for _ in range(100):
            try: s = socket.socket(socket.AF_UNIX); s.connect(path); return s
            except OSError: time.sleep(0.05)
        raise RuntimeError("QEMU did not start: " + (self.p.stderr.read() if self.p.poll() is not None else ""))
    def qmp(self, cmd, **args):
        self.q.write(json.dumps({"execute": cmd, "arguments": args}) + "\n"); self.q.flush()
        while True:
            r = json.loads(self.q.readline())
            if "error" in r: raise RuntimeError(f"{cmd}: {r['error']['desc']}")
            if "return" in r: return r["return"]
    def pump(self):
        try: self.log += self.serial.recv(65536).decode("latin1").replace("\r", "")
        except (TimeoutError, socket.timeout): pass
    def expect(self, pattern, start=0, timeout=10):
        end = time.time() + timeout
        while time.time() < end:
            m = re.search(pattern, self.log[start:], re.S)
            if m: return m
            self.pump()
        raise AssertionError(f"expected /{pattern}/ but got:\n{self.log[start:][-1800:]}")
    def settle(self, seconds=0.3):
        end = time.time() + seconds
        while time.time() < end: self.pump()
    def mark(self): self.settle(0.05); return len(self.log)
    def send(self, line, pattern=None, timeout=20):
        at = self.mark(); self.serial.sendall((line + "\n").encode())
        return self.expect(pattern, at, timeout) if pattern else None
    def plug(self, driver, id, port, **kw):
        if driver == "usb-storage": kw.setdefault("drive", id)
        self.qmp("device_add", driver=driver, id=id, bus=kw.pop("bus", "ohci.0"), port=str(port), **kw)
    def unplug(self, id): self.qmp("device_del", id=id)
    def key(self, *codes):
        self.qmp("send-key", keys=[{"type": "qcode", "data": c} for c in codes], **{"hold-time": 40}); time.sleep(0.1); self.pump()
    def type(self, text):
        names = {" ": "spc", ".": "dot", "\n": "ret"}
        for ch in text: self.key(*(["shift"] if ch.isupper() else []), names.get(ch, ch.lower()))
    def screenshot(self, png):
        self.qmp("screendump", filename=png, format="png")
    def close(self):
        self.p.kill(); self.p.wait()

def make_flash(path): open(path, "wb").write(bytes(1 << 20))
def make_stick(path, mb=32, files=None):
    open(path, "wb").write(bytes(mb << 20))
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "MYUSB", path], check=True, capture_output=True)
    for name, data in (files or {}).items():
        subprocess.run(["mcopy", "-i", path, "-", "::" + name], input=data, check=True)
def read_stick(path, name): return subprocess.run(["mtype", "-i", path, "::" + name], check=True, capture_output=True).stdout
