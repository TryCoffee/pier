#!/usr/bin/env python3
"""Pier test tool: inject pointer and key input into a NESTED kwin through org_kde_kwin_fake_input.
Never point it at the real session (it refuses sockets not named pier-test*).

usage: fakeinput.py SOCKET ACTION...
  m:X,Y   move the pointer to X,Y (compositor coordinates)
  l / r   left / right click          p / u   left press / release (drags)
  k:CODE  press+release an evdev key (1 Esc, 28 Enter, 108 Down)
  w:SEC   wait                        hold    stay connected until killed
Bindings: PIER_FI_PROTO = dir with pywayland's fake_input module (session.sh generates it).
"""
import os
import signal
import sys
import time

sys.path.insert(0, os.environ["PIER_FI_PROTO"])
from pywayland.client import Display  # noqa: E402
from fake_input import OrgKdeKwinFakeInput  # noqa: E402

sock = sys.argv[1]
if not sock.startswith("pier-test"):
    sys.exit("refusing: %r is not a nested test socket" % sock)
display = Display(sock)
display.connect()
found = {}


def on_global(registry, name, interface, version):
    if interface == "org_kde_kwin_fake_input":
        found["fi"] = registry.bind(name, OrgKdeKwinFakeInput, min(version, 4))


registry = display.get_registry()
registry.dispatcher["global"] = on_global
display.roundtrip()
fi = found["fi"]
fi.authenticate("pier-test", "nested test input")


def sync():
    display.flush()
    display.roundtrip()


for a in sys.argv[2:]:
    if a.startswith("m:"):
        x, y = (float(v) for v in a[2:].split(","))
        fi.pointer_motion_absolute(x, y)
    elif a in ("l", "r"):
        button = 0x110 if a == "l" else 0x111
        fi.button(button, 1)
        sync()
        time.sleep(0.06)
        fi.button(button, 0)
    elif a in ("p", "u"):
        fi.button(0x110, 1 if a == "p" else 0)
    elif a.startswith("k:"):
        code = int(a[2:])
        fi.keyboard_key(code, 1)
        sync()
        time.sleep(0.04)
        fi.keyboard_key(code, 0)
    elif a.startswith("w:"):
        sync()
        time.sleep(float(a[2:]))
    elif a == "hold":
        sync()
        signal.pause()
    else:
        sys.exit("unknown action %r" % a)
    sync()
display.disconnect()
