#!/usr/bin/env python3
"""
Mapping engine model tests (independent Python mirror of the C behavior).

Run: python tests/test_engine_model.py
This is not a substitute for on-device testing; it documents and protects the
expected MVP behavior (wheel, view, bindings, priority, iOS split).
"""
import math
import sys

FAIL = 0


def check(cond, msg, extra=""):
    global FAIL
    print(("  ok  : " if cond else "  FAIL: ") + msg + (("   " + extra) if extra else ""))
    if not cond:
        FAIL += 1


class Engine:
    def __init__(self):
        self.slots = {}          # owner -> {x,y,prio,until}
        self.keys = set()
        self.mouse = 0
        self.dx = self.dy = 0
        self.target = 'android'
        self.ios_touch = True
        self.wheel = {'enabled': True, 'center': (0.18, 0.72), 'radius': 0.075,
                      'sprintRadius': 0.145, 'up': 0x1A, 'down': 0x16,
                      'left': 0x04, 'right': 0x07, 'sprint': 0xE1}
        self.view = {'enabled': True, 'center': (0.74, 0.44), 'w': 0.34, 'h': 0.46,
                     'sens': 1.0, 'release': 90, 'last': 0}
        self.bindings = [{'key': 0x05, 'x': 0.55, 'y': 0.82, 'mode': 'tap',
                          'hold': 45, 'prio': 25}, {'key': 0x0A, 'x': 0.79, 'y': 0.27,
                          'mode': 'hold', 'hold': 45, 'prio': 23}]
        self.prev = [False] * len(self.bindings)
        self.ios_dx = 0

    def acquire(self, owner, prio, x, y, until=0):
        if owner in self.slots:
            self.slots[owner].update(x=x, y=y, until=until)
            return True
        if len(self.slots) < 10:
            self.slots[owner] = {'x': x, 'y': y, 'prio': prio, 'until': until}
            return True
        victim = min(self.slots, key=lambda k: self.slots[k]['prio'])
        if self.slots[victim]['prio'] < prio:
            del self.slots[victim]
            self.slots[owner] = {'x': x, 'y': y, 'prio': prio, 'until': until}
            return True
        return False

    def key(self, usage, down):
        if down:
            self.keys.add(usage)
        else:
            self.keys.discard(usage)

    def tick(self, now):
        if self.target == 'ios' and not self.ios_touch:
            sens = self.view['sens'] if self.view['enabled'] else 1.0
            self.ios_dx = int(self.dx * sens)
            self.dx = self.dy = 0
            return
        self.slots.pop(250, None)
        ix = (1 if self.wheel['right'] in self.keys else 0) - (1 if self.wheel['left'] in self.keys else 0)
        iy = (1 if self.wheel['down'] in self.keys else 0) - (1 if self.wheel['up'] in self.keys else 0)
        if self.wheel['enabled'] and (ix or iy):
            ln = math.hypot(ix, iy)
            r = self.wheel['radius']
            self.acquire(250, 70, self.wheel['center'][0] + ix / ln * r,
                         self.wheel['center'][1] + iy / ln * r)
        for i, b in enumerate(self.bindings):
            down = b['key'] in self.keys
            if down and not self.prev[i]:
                self.acquire(1 + i, 20 + b['prio'], b['x'], b['y'],
                             now + b['hold'] if b['mode'] == 'tap' else 0)
            elif not down and self.prev[i]:
                if b['mode'] == 'hold':
                    self.slots.pop(1 + i, None)
            self.prev[i] = down
        for owner in list(self.slots):
            s = self.slots[owner]
            if s['until'] and now >= s['until']:
                del self.slots[owner]
        if self.view['enabled'] and (self.dx or self.dy):
            if 251 not in self.slots:
                self.acquire(251, 60, *self.view['center'])
                self.view['last'] = now
            s = self.slots[251]
            s['x'] += self.dx * self.view['sens'] * 0.00008
            s['y'] += self.dy * self.view['sens'] * 0.00008
            halfw, halfh = self.view['w'] / 2, self.view['h'] / 2
            minx, maxx = self.view['center'][0] - halfw, self.view['center'][0] + halfw
            miny, maxy = self.view['center'][1] - halfh, self.view['center'][1] + halfh
            if not (minx <= s['x'] <= maxx and miny <= s['y'] <= maxy):
                self.slots.pop(251, None)
            self.view['last'] = now
        if 251 in self.slots and now - self.view['last'] > self.view['release']:
            del self.slots[251]
        self.dx = self.dy = 0


def test_wheel():
    print("[WASD wheel]")
    e = Engine()
    e.key(0x1A, True)  # W
    e.tick(0)
    s = e.slots[250]
    check(abs(s['x'] - 0.18) < 1e-6, "W keeps X at center", f"{s['x']:.4f}")
    check(abs(s['y'] - (0.72 - 0.075)) < 1e-6, "W moves touch up", f"{s['y']:.4f}")
    e.key(0x1A, False)
    e.tick(1)
    check(250 not in e.slots, "release W releases wheel")

    e.key(0x1A, True); e.key(0x07, True)  # W + D
    e.tick(2)
    s = e.slots[250]
    r = 0.075
    check(abs(math.hypot(s['x'] - 0.18, s['y'] - 0.72) - r) < 1e-5,
          "diagonal magnitude equals radius")


def test_view():
    print("[view area]")
    e = Engine()
    e.dx = 100
    e.tick(0)
    s = e.slots.get(251)
    check(s is not None, "mouse move creates view contact")
    if s:
        check(abs(s['x'] - (0.74 + 100 * 0.00008)) < 1e-6, "view X moves by sensitivity")
    e.tick(100)
    check(251 not in e.slots, "view released after releaseMs idle")

    e = Engine()
    e.dx = 100000
    e.tick(0)
    check(251 not in e.slots, "huge move is clamped/released, not out of bounds")


def test_bindings():
    print("[bindings]")
    e = Engine()
    e.key(0x05, True)  # B tap
    e.tick(0)
    check(1 in e.slots, "tap binding down")
    e.key(0x05, False)
    e.tick(44)
    check(1 in e.slots, "tap still held before holdMs")
    e.tick(46)
    check(1 not in e.slots, "tap auto releases")

    e = Engine()
    e.key(0x0A, True)  # E hold
    e.tick(0)
    check(2 in e.slots, "hold binding down")
    e.key(0x0A, False)
    e.tick(1)
    check(2 not in e.slots, "hold binding releases on key up")


def test_priority():
    print("[touch budget]")
    e = Engine()
    for i in range(10):
        e.acquire(10 + i, 20 + i, 0.5, 0.5)
    ok = e.acquire(99, 100, 0.6, 0.6)
    check(ok and 99 in e.slots, "high priority evicts lowest")
    check(10 not in e.slots, "lowest priority victim removed")


def test_ios():
    print("[iOS touch vs native cursor]")
    e = Engine()
    e.target = 'ios'
    e.ios_touch = True
    e.dx = 50
    e.tick(0)
    check(251 in e.slots, "iOS touch mode creates view contact")
    check(e.ios_dx == 0, "iOS touch mode does not emit relative mouse")

    e = Engine()
    e.target = 'ios'
    e.ios_touch = False
    e.dx = 50
    e.tick(0)
    check(not e.slots, "iOS native mode does not create touch contacts")
    check(e.ios_dx == 50, "iOS native mode emits relative mouse dx", str(e.ios_dx))

    e = Engine()
    e.target = 'ios'
    e.ios_touch = False
    e.view['enabled'] = False
    e.dx = 50
    e.tick(0)
    check(e.ios_dx == 50, "iOS pointer still works when view toggle is off")

    e = Engine()
    e.target = 'ios'
    e.ios_touch = True
    e.key(0x05, True)  # B action
    e.tick(0)
    check(1 in e.slots, "iOS touch mode maps action keys")


if __name__ == '__main__':
    test_wheel()
    test_view()
    test_bindings()
    test_priority()
    test_ios()
    print("\n=== ALL PASSED ===" if not FAIL else "\n=== FAILED ===")
    sys.exit(1 if FAIL else 0)
