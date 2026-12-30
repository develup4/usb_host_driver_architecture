#!/usr/bin/env python3
"""드라이버를 켜고 직접 만져본다.  python3 run.py [--no-window]"""
import os, select, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "test"))
from qemu import Machine, ROOT, make_flash, make_stick

HELP = """
  plug stick 1     USB 메모리를 1번 슬롯에 꽂기      plug kbd 2     USB 키보드
  plug mouse 3     USB 마우스                        plug hub 4     USB 허브 (다음엔 4.1, 4.2 ... 에 꽂기)
  plug card 5      허용되지 않은 장치                unplug stick   뽑기
  그 밖의 입력은 드라이버로 전달: help, devices, ls 1, cat 1 HELLO.TXT, write 1 A.TXT hi, eject 1, threads, halt
  quit             끝내기
"""
KINDS = {"stick": "usb-storage", "kbd": "usb-kbd", "mouse": "usb-mouse", "hub": "usb-hub", "card": "usb-ccid"}
data = os.path.join(ROOT, "data"); os.makedirs(data, exist_ok=True)
flash, stick = data + "/flash.img", data + "/stick.img"
if not os.path.exists(flash): make_flash(flash)
if not os.path.exists(stick): make_stick(stick, files={"HELLO.TXT": b"Hello! This file was read by your own USB driver.\n"})
window = "none" if "--no-window" in sys.argv else "cocoa" if sys.platform == "darwin" else "gtk"
m = Machine(flash, [("stick", stick)], display=window); shown = 0
print(HELP)
try:
    while m.p.poll() is None:
        try: m.pump()
        except OSError: break
        if len(m.log) > shown: sys.stdout.write(m.log[shown:]); sys.stdout.flush(); shown = len(m.log)
        if not select.select([sys.stdin], [], [], 0)[0]: continue
        line = sys.stdin.readline()
        if not line or line.strip() == "quit": break
        w = line.split()
        try:
            if len(w) == 3 and w[0] == "plug" and w[1] in KINDS: m.plug(KINDS[w[1]], w[1], w[2], **({"drive": "stick"} if w[1] == "stick" else {}))
            elif len(w) == 2 and w[0] == "unplug": m.unplug(w[1])
            else: m.serial.sendall(line.encode())
        except RuntimeError as e: print("  !", e)
finally: m.close()
