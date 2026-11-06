#!/usr/bin/env python3
"""
时光映射 WebUI 本地预览服务器（不需要 ESP32）。

用法：
    python tools/web_preview.py --port 8765

打开 http://127.0.0.1:8765/ 即可预览完整 WebUI。
所有 /api/* 都是内存 mock，修改不会落盘；用于调整页面和演示。
"""
import argparse
import json
import os
import posixpath
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
WEB = os.path.join(ROOT, 'components', 'tm_web', 'www')

DEFAULT_PROFILE = {
    "schema": 1, "name": "FPS 默认", "rotation": 0,
    "wheel": {
        "enabled": True, "center": {"x": 0.18, "y": 0.72}, "radius": 0.075,
        "sprintRadius": 0.145, "up": "W", "down": "S", "left": "A", "right": "D",
        "sprint": "LSHIFT", "sprintMode": "hold",
    },
    "view": {
        "enabled": True, "center": {"x": 0.74, "y": 0.44}, "w": 0.34, "h": 0.46,
        "sensX": 1, "sensY": 1, "releaseMs": 90, "activate": "always", "activateKey": "RMB",
    },
    "keys": [
        {"key":"B","x":0.55,"y":0.82,"radius":0.040,"mode":"tap","holdMs":45,"repeatMs":0,"priority":24},
        {"key":"C","x":0.64,"y":0.88,"radius":0.040,"mode":"tap","holdMs":45,"repeatMs":0,"priority":23},
        {"key":"E","x":0.79,"y":0.27,"radius":0.036,"mode":"tap","holdMs":45,"repeatMs":0,"priority":22},
        {"key":"Q","x":0.86,"y":0.27,"radius":0.036,"mode":"tap","holdMs":45,"repeatMs":0,"priority":21},
        {"key":"R","x":0.91,"y":0.69,"radius":0.038,"mode":"tap","holdMs":45,"repeatMs":0,"priority":15},
        {"key":"SPACE","x":0.82,"y":0.90,"radius":0.045,"mode":"hold","holdMs":45,"repeatMs":0,"priority":35},
        {"key":"LMB","x":0.91,"y":0.80,"radius":0.052,"mode":"hold","holdMs":45,"repeatMs":0,"priority":80},
        {"key":"RMB","x":0.94,"y":0.39,"radius":0.045,"mode":"hold","holdMs":45,"repeatMs":0,"priority":25},
    ],
    "rapid": {"enabled": False, "toggle": "V", "intervalMs": 90, "pressMs": 35},
    "recoil": {"enabled": False, "hold": "RMB", "strength": 0.08},
}

CONFIG = {
    "schema": 1, "target": "android", "pollingHz": 500,
    "activeProfile": "FPS 默认", "iosNativeCursor": True, "iosTouch": True, "iosMaxContacts": 5, "iosSensitivity": 1,
    "wifi": {"ssid": "TimeMapping", "channel": 6},
}
PROFILES = {"FPS 默认": DEFAULT_PROFILE}


def status():
    return {
        "product": "TimeMapping", "version": "0.1.0-mvp", "role": "main",
        "uptimeS": 123, "freeHeap": 183000,
        "target": CONFIG["target"], "pollingHz": CONFIG["pollingHz"],
        "activeProfile": CONFIG["activeProfile"],
        "link": {"online": True, "rxFrames": 4218, "txFrames": 0, "crcErrors": 0,
                 "badFrames": 0, "lastRxMs": 123000},
        "usb": {"mounted": True, "touchReports": 301, "mouseReports": 12,
                "keyboardReports": 3, "sendErrors": 0, "touchCount": 3},
        "engine": {"ticks": 61500, "paused": False, "touchCount": 3, "bindings": 8, "evictions": 0, "pointerMode": CONFIG.get("pointerMode", False), "pointerSupported": CONFIG.get("target") in ("android", "ios")},
        "storage": {"total": 1966080, "used": 41000},
        "wifi": {"ssid": "TimeMapping-AB12", "ip": "192.168.4.1", "clients": 1, "up": True},
    }


class Handler(BaseHTTPRequestHandler):
    server_version = "TimeMappingPreview/0.1"

    def log_message(self, fmt, *args):
        print("[preview]", fmt % args)

    def _send(self, code, body, ctype="application/json; charset=utf-8"):
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _json(self, obj, code=200):
        self._send(code, json.dumps(obj, ensure_ascii=False))

    def _body(self):
        n = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(n) if n else b""
        return json.loads(raw.decode("utf-8")) if raw else {}

    def _static(self, path):
        if path in ("/", "/index.html"):
            f = "index.html"
        elif path in ("/app.js", "/app.css"):
            f = path.lstrip("/")
        else:
            self._send(404, "not found", "text/plain")
            return
        p = os.path.join(WEB, f)
        try:
            with open(p, "rb") as fh:
                data = fh.read()
        except OSError:
            self._send(404, "not found", "text/plain")
            return
        ctype = "text/html; charset=utf-8" if f.endswith(".html") else (
            "text/css; charset=utf-8" if f.endswith(".css") else "application/javascript; charset=utf-8")
        self._send(200, data, ctype)

    def do_GET(self):
        parsed = urllib.parse.urlparse(self.path)
        path = parsed.path
        if path == "/api/status":
            return self._json(status())
        if path == "/api/config":
            c = json.loads(json.dumps(CONFIG))
            c["wifi"]["passwordSet"] = True
            return self._json(c)
        if path == "/api/profiles":
            return self._json({"active": CONFIG["activeProfile"], "profiles": list(PROFILES)})
        if path.startswith("/api/profiles/"):
            name = urllib.parse.unquote(path[len("/api/profiles/"):])
            if name in PROFILES:
                return self._json(PROFILES[name])
            return self._json({"error": "not found"}, 404)
        if path == "/api/device":
            return self._json({"product": "TimeMapping", "version": "0.1.0-mvp", "chip": "esp32s3"})
        return self._static(path)

    def do_PUT(self):
        path = urllib.parse.urlparse(self.path).path
        if path == "/api/config":
            body = self._body()
            body.setdefault("wifi", {})
            old = {k: CONFIG.get(k) for k in ("target", "iosTouch", "iosMaxContacts")}
            CONFIG.update({k: body[k] for k in ("target", "pollingHz", "activeProfile",
                                                "iosNativeCursor", "iosTouch", "iosMaxContacts", "iosSensitivity") if k in body})
            if body["wifi"].get("ssid"):
                CONFIG["wifi"]["ssid"] = body["wifi"]["ssid"]
            if body["wifi"].get("channel"):
                CONFIG["wifi"]["channel"] = body["wifi"]["channel"]
            changed = any(old[k] != CONFIG.get(k) for k in old)
            resp = {"ok": True, "rebootRequired": changed}
            if changed:
                resp["rebootReason"] = "iOS 目标、触屏/光标模式或触点数已修改；重启后 USB 描述符和触点预算才会生效。"
            return self._json(resp)
        if path.startswith("/api/profiles/"):
            name = urllib.parse.unquote(path[len("/api/profiles/"):])
            body = self._body()
            body["name"] = name
            PROFILES[name] = body
            return self._json({"ok": True, "name": name})
        return self._json({"error": "not found"}, 404)

    def do_POST(self):
        path = urllib.parse.urlparse(self.path).path
        if path == "/api/action":
            body = self._body()
            act = body.get("action") if isinstance(body, dict) else ""
            if act == "toggle-pointer":
                CONFIG["pointerMode"] = not CONFIG.get("pointerMode", False)
                return self._json({"ok": True, "pointerMode": CONFIG["pointerMode"]})
            return self._json({"ok": True})
        if path.startswith("/api/profiles/") and path.endswith("/activate"):
            name = urllib.parse.unquote(path[len("/api/profiles/"):-len("/activate")])
            if name not in PROFILES:
                return self._json({"error": "not found"}, 404)
            CONFIG["activeProfile"] = name
            return self._json({"ok": True, "active": name})
        return self._json({"error": "not found"}, 404)

    def do_DELETE(self):
        path = urllib.parse.urlparse(self.path).path
        if path.startswith("/api/profiles/"):
            name = urllib.parse.unquote(path[len("/api/profiles/"):])
            if name in PROFILES and name != "FPS 默认":
                del PROFILES[name]
                return self._json({"ok": True})
            return self._json({"error": "cannot delete"}, 409)
        return self._json({"error": "not found"}, 404)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=8765)
    args = ap.parse_args()
    srv = ThreadingHTTPServer((args.host, args.port), Handler)
    print(f"TimeMapping preview: http://{args.host}:{args.port}/")
    print("Mock API; edits are in-memory only. Ctrl+C to stop.")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
