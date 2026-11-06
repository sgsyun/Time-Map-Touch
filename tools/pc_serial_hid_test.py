#!/usr/bin/env python3
"""PC keyboard/mouse -> input board UART0 (COM4) test bridge.

This bypasses the input board's USB Host port, so it can be used when no
USB-C OTG hub is available.  It sends the same K/M link command lines that the
input firmware accepts, so the rest of the chain (input board -> UART link ->
main board -> phone HID) is exercised.

Windows-only (uses msvcrt/ctypes).  Run:
  python tools/pc_serial_hid_test.py --port COM4

Press F12 or Ctrl+C to stop.  Keys are captured globally while the script is
running; mouse movement is sent as relative view movement.
"""
from __future__ import annotations

import argparse
import ctypes
import sys
import threading
import time
from ctypes import wintypes

import serial

user32 = ctypes.windll.user32

# HID keyboard usages for the keys we care about.
VK_TO_HID = {
    # letters
    0x41: 0x04, 0x42: 0x05, 0x43: 0x06, 0x44: 0x07, 0x45: 0x08,
    0x46: 0x09, 0x47: 0x0A, 0x48: 0x0B, 0x49: 0x0C, 0x4A: 0x0D,
    0x4B: 0x0E, 0x4C: 0x0F, 0x4D: 0x10, 0x4E: 0x11, 0x4F: 0x12,
    0x50: 0x13, 0x51: 0x14, 0x52: 0x15, 0x53: 0x16, 0x54: 0x17,
    0x55: 0x18, 0x56: 0x19, 0x57: 0x1A, 0x58: 0x1B, 0x59: 0x1C,
    0x5A: 0x1D,
    # digits row
    0x31: 0x1E, 0x32: 0x1F, 0x33: 0x20, 0x34: 0x21, 0x35: 0x22,
    0x36: 0x23, 0x37: 0x24, 0x38: 0x25, 0x39: 0x26, 0x30: 0x27,
    # controls
    0x0D: 0x28, 0x1B: 0x29, 0x08: 0x2A, 0x09: 0x2B, 0x20: 0x2C,
    0xBD: 0x2D, 0xBB: 0x2E, 0xDB: 0x2F, 0xDD: 0x30, 0xDC: 0x31,
    0xBA: 0x33, 0xDE: 0x34, 0xC0: 0x35, 0xBC: 0x36, 0xBE: 0x37,
    0xBF: 0x38, 0x14: 0x39,
    # modifiers (specific left/right VKs)
    0xA0: 0xE1, 0xA1: 0xE5, 0xA2: 0xE0, 0xA3: 0xE4,
    0xA4: 0xE2, 0xA5: 0xE6, 0x5B: 0xE3, 0x5C: 0xE7,
    # arrows / nav
    0x25: 0x50, 0x26: 0x52, 0x27: 0x4F, 0x28: 0x51,
    0x2D: 0x49, 0x24: 0x4A, 0x21: 0x4B, 0x2E: 0x4C,
    0x23: 0x4D, 0x22: 0x4E,
}
for i in range(12):  # F1..F12
    VK_TO_HID[0x70 + i] = 0x3A + i

VK_F9 = 0x78
VK_F12 = 0x7B
VK_LBUTTON, VK_RBUTTON, VK_MBUTTON = 0x01, 0x02, 0x04


class POINT(ctypes.Structure):
    _fields_ = [("x", wintypes.LONG), ("y", wintypes.LONG)]


def down(vk: int) -> bool:
    return bool(user32.GetAsyncKeyState(vk) & 0x8000)


def clamp16(v: int) -> int:
    return max(-32768, min(32767, v))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="COM4")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--seconds", type=float, default=0,
                    help="auto stop after N seconds (0 = until F12)")
    ap.add_argument("--verbose", action="store_true",
                    help="print keyboard/button transitions")
    args = ap.parse_args()

    try:
        ser = serial.Serial(args.port, args.baud, timeout=0, write_timeout=0.5)
    except Exception as exc:
        print(f"open {args.port} failed: {exc}")
        return 2

    print("PC -> input board serial HID test")
    print(f"  port: {args.port} @ {args.baud}")
    print("  WASD/letters/mouse are captured globally; move PC mouse to turn view")
    print("  F12 or Ctrl+C to stop")
    if args.seconds > 0:
        print(f"  auto-stop after {args.seconds:.0f}s")
    print("  note: this bypasses the input board USB Host port; it tests UART/link/main/phone")

    stop_reader = threading.Event()
    def board_reader():
        while not stop_reader.is_set():
            try:
                data = ser.read(4096)
            except Exception:
                break
            if data:
                text = data.decode("utf-8", "replace").rstrip()
                if text:
                    print(text, flush=True)
            time.sleep(0.01)
    threading.Thread(target=board_reader, daemon=True).start()

    deadline = time.time() + args.seconds if args.seconds > 0 else None

    pressed: set[int] = set()
    f9_prev = False
    pt = POINT()
    user32.GetCursorPos(ctypes.byref(pt))
    last_x, last_y = pt.x, pt.y
    last_buttons = 0

    def send(line: str) -> None:
        try:
            ser.write((line + "\n").encode("ascii"))
        except Exception:
            pass
        if args.verbose and line.startswith("K "):
            print("  ->", line, flush=True)

    # Clear any key state left by a previous run, then release with F9 on demand.
    for usage in set(VK_TO_HID.values()):
        send(f"K {usage} 0")

    try:
        while True:
            if deadline is not None and time.time() >= deadline:
                print("auto-stop timer reached", flush=True)
                break
            if down(VK_F12):
                break
            f9 = down(VK_F9)
            if f9 and not f9_prev:
                for usage in set(VK_TO_HID.values()):
                    send(f"K {usage} 0")
                pressed.clear()
                print("  F9: released all keys", flush=True)
            f9_prev = f9

            # Keyboard state polling: catches down/up transitions.
            for vk, usage in VK_TO_HID.items():
                if vk == VK_F9:
                    continue
                is_down = down(vk)
                if is_down and usage not in pressed:
                    pressed.add(usage)
                    send(f"K {usage} 1")
                elif not is_down and usage in pressed:
                    pressed.remove(usage)
                    send(f"K {usage} 0")

            # Mouse relative movement + buttons.
            user32.GetCursorPos(ctypes.byref(pt))
            dx = pt.x - last_x
            dy = pt.y - last_y
            last_x, last_y = pt.x, pt.y
            buttons = 0
            if down(VK_LBUTTON):
                buttons |= 1
            if down(VK_RBUTTON):
                buttons |= 2
            if down(VK_MBUTTON):
                buttons |= 4
            if dx or dy or buttons != last_buttons:
                send(f"M {clamp16(dx)} {clamp16(dy)} {buttons} 0")
                last_buttons = buttons

            time.sleep(1.0 / 60.0)
    except KeyboardInterrupt:
        pass
    finally:
        for usage in list(pressed):
            send(f"K {usage} 0")
        send("M 0 0 0 0")
        stop_reader.set()
        try:
            ser.close()
        except Exception:
            pass
        print("stopped; released keys/mouse")
    return 0


if __name__ == "__main__":
    sys.exit(main())
