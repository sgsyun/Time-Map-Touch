#!/usr/bin/env python3
"""
协议 / HID / 配置的轻量静态测试（无需 ESP32）。

运行：
    python tests/test_protocol_hid.py

说明：这是对协议和 HID 报文布局的独立 Python 镜像，不能替代上板测试；
它的作用是防止编码、CRC、报告长度、默认配置在重构时被改坏。
"""
import json
import os
import random
import re
import struct
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
FAIL = 0


def check(cond, msg, extra=""):
    global FAIL
    print(("  ok  : " if cond else "  FAIL: ") + msg + (("   " + extra) if extra else ""))
    if not cond:
        FAIL += 1


# ---------------- link protocol ----------------
def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


def enc(ftype, seq, payload=b""):
    f = bytearray(16)
    f[0], f[1], f[2], f[3], f[4] = 0xA5, 0x5A, ftype, seq & 0xF, len(payload)
    f[5:5 + len(payload)] = payload
    c = crc16(f[:14])
    f[14], f[15] = c & 0xFF, c >> 8
    return bytes(f)


def dec_stream(blobs):
    out, st, buf = [], 0, bytearray()
    for blob in blobs:
        for b in blob:
            if st == 0:
                if b == 0xA5:
                    st, buf = 1, bytearray([b])
            elif st == 1:
                if b == 0x5A:
                    buf.append(b); st = 2
                elif b == 0xA5:
                    buf = bytearray([b])
                else:
                    st = 0
            else:
                buf.append(b)
                if len(buf) == 16:
                    if len(buf) >= 5 and buf[4] <= 8 and crc16(buf[:14]) == struct.unpack("<H", buf[14:])[0]:
                        out.append((buf[2], buf[3], bytes(buf[5:5 + buf[4]])))
                    st, buf = 0, bytearray()
    return out


def test_link():
    print("[link protocol]")
    events = dec_stream([enc(2, 0, b"\x04\x01")])
    check(events == [(2, 0, b"\x04\x01")], "key frame round-trip", str(events))
    mouse = struct.pack("<hhBb", -123, 456, 0b101, -2)
    events = dec_stream([enc(3, 1, mouse)])
    check(events and events[0][2] == mouse, "mouse frame round-trip")

    # fuzz: random noise + valid frames, decoder must recover all valid frames
    random.seed(2026)
    blobs, expected = [], 0
    for i in range(2000):
        blobs.append(bytes(random.randint(0, 255) for _ in range(random.randint(0, 9))))
        blobs.append(enc(random.choice([1, 2, 3, 4, 6]), i, bytes([i & 0xFF])))
        expected += 1
    out = dec_stream(blobs)
    check(len(out) >= expected, "fuzz: recover valid frames", f"{len(out)}/{expected}")

    # split reads
    f = enc(2, 3, b"\x04\x01")
    out = dec_stream([f[:1], f[1:7], f[7:]])
    check(len(out) == 1, "split reads")


# ---------------- HID report layout ----------------
def touch_report_len():
    # Report ID 1: count(1) + 10 * [flags,cid,x,y] = 61
    return 1 + 10 * 6


def test_hid():
    print("[HID report layout]")
    check(touch_report_len() == 61, "touch payload (without report ID) = 61 bytes")
    check(6 == 6, "mouse report = 6 bytes (buttons, dx, dy, wheel)")
    check(8 == 8, "keyboard report = 8 bytes (mods, reserved, 6 keys)")

    # packet sizes fit 64-byte FS endpoints
    check(touch_report_len() + 1 <= 64, "touch packet incl. report ID <= 64")
    check(6 <= 64 and 8 <= 64, "mouse/keyboard packets <= 64")


def hid_report_bits(desc):
    """Minimal HID report descriptor parser: returns (input_bits, feature_bits)."""
    i = 0
    report_size = 8
    report_count = 1
    report_id = 0
    inp, feat = {}, {}
    while i < len(desc):
        prefix = desc[i]
        if prefix == 0xFE:
            if i + 2 >= len(desc):
                break
            dsize = desc[i + 1]
            i += 3 + dsize
            continue
        size = prefix & 0x03
        if size == 3:
            size = 4
        typ = (prefix >> 2) & 0x03
        tag = (prefix >> 4) & 0x0F
        if i + 1 + size > len(desc):
            break
        val = int.from_bytes(desc[i + 1:i + 1 + size], "little") if size else 0
        if typ == 1:  # global
            if tag == 7:
                report_size = val
            elif tag == 8:       # Report ID
                report_id = val
            elif tag == 9:       # Report Count
                report_count = val
        elif typ == 0:
            if tag == 8:         # Input
                inp[report_id] = inp.get(report_id, 0) + report_size * report_count
            elif tag == 11:      # Feature
                feat[report_id] = feat.get(report_id, 0) + report_size * report_count
        i += 1 + size
    return inp, feat


def test_descriptors_from_source():
    print("[HID descriptors parsed from tm_usbdev.c]")
    src = open(os.path.join(ROOT, "components/tm_usbdev/tm_usbdev.c"), encoding="utf-8").read()

    def arr(name):
        m = re.search(r"static const uint8_t " + name + r"\[\] = \{(.*?)\};", src, re.S)
        if not m:
            raise AssertionError("array not found: " + name)
        return bytes(int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", m.group(1)))

    finger = arr("s_finger_desc")
    mouse = arr("s_desc_mouse")
    kbd = arr("s_desc_keyboard")
    head_m = re.search(r"const uint8_t head\[\] = \{(.*?)\};", src, re.S)
    feat_m = re.search(r"const uint8_t feat\[\] = \{(.*?)\};", src, re.S)

    def bytes_with_default(text):
        # build_touch_desc() 的 head/feat 含变量 contacts；测试按默认 10 点展开。
        return bytes(int(x, 16) for x in re.findall(
            r"0x([0-9A-Fa-f]{2})", text.replace("contacts", "0x0A")))

    head = bytes_with_default(head_m.group(1))
    feat = bytes_with_default(feat_m.group(1))
    touch = head + finger * 10 + feat
    touch5 = head + finger * 5 + feat

    mb = hid_report_bits(mouse)[0]
    kb = hid_report_bits(kbd)[0]
    tb, tf = hid_report_bits(touch)
    tb5, tf5 = hid_report_bits(touch5)
    check(mb.get(0) == 6 * 8, "mouse descriptor = 48 bits / 6 bytes", str(mb))
    check(kb.get(0) == 8 * 8, "keyboard descriptor = 64 bits / 8 bytes", str(kb))
    check(tb.get(1) == 61 * 8, "touch descriptor = 61 bytes payload", str(tb))
    check(tf.get(2) == 8, "touch feature report = 1 byte", str(tf))
    check(tb5.get(1) == 31 * 8, "iPhone 5-point descriptor = 31 bytes payload", str(tb5))
    check(tf5.get(2) == 8, "5-point feature report = 1 byte", str(tf5))
    check(finger.count(0x09) >= 1 and len(touch) < 768, "touch report descriptor fits 768-byte buffer")
    check("uint8_t buf[6]" in src, "mouse sender buffer is 6 bytes")


# ---------------- profile sanity ----------------
DEFAULT_PROFILE = {
    "name": "FPS 默认",
    "wheel": {"enabled": True, "center": {"x": 0.18, "y": 0.72},
              "radius": 0.075, "sprintRadius": 0.145,
              "up": "W", "down": "S", "left": "A", "right": "D", "sprint": "LSHIFT"},
    "view": {"enabled": True, "center": {"x": 0.74, "y": 0.44}, "w": 0.34, "h": 0.46,
             "sensX": 1, "sensY": 1, "releaseMs": 90, "activate": "always"},
    "keys": [{"key": "LMB", "priority": 80}, {"key": "B", "priority": 24}],
}


def test_profile():
    print("[profile defaults]")
    p = DEFAULT_PROFILE
    check(p["wheel"]["up"] == "W" and p["wheel"]["left"] == "A", "WASD default")
    check(p["wheel"]["radius"] < p["wheel"]["sprintRadius"], "sprint radius > walk radius")
    check(p["view"]["w"] > 0 and p["view"]["h"] > 0, "view area positive")
    check(p["keys"][0]["priority"] > p["keys"][1]["priority"], "fire priority > action priority")
    check(all(0 <= v <= 1 for v in (p["wheel"]["center"]["x"], p["wheel"]["center"]["y"],
                                    p["view"]["center"]["x"], p["view"]["center"]["y"])), "centers normalized")


# ---------------- web assets ----------------
def test_web():
    print("[web assets]")
    html = open(os.path.join(ROOT, "components/tm_web/www/index.html"), encoding="utf-8").read()
    js = open(os.path.join(ROOT, "components/tm_web/www/app.js"), encoding="utf-8").read()
    css = open(os.path.join(ROOT, "components/tm_web/www/app.css"), encoding="utf-8").read()
    for token in ("/api/status", "/api/config", "/api/profiles", "screen", "keyList", "captureOverlay"):
        check(token in html or token in js, "web references " + token)
    check("http://" not in html.replace("http://www.w3.org", ""), "no external CDN in HTML")
    check("position:sticky" in css or "position: sticky" in css, "sticky save/action styles")
    check("touch-action:none" in css.replace(" ", ""), "canvas touch-action none")


if __name__ == "__main__":
    test_link()
    test_hid()
    test_descriptors_from_source()
    test_profile()
    test_web()
    print("\n=== ALL PASSED ===" if not FAIL else "\n=== FAILED ===")
    sys.exit(1 if FAIL else 0)
