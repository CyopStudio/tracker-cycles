#!/usr/bin/env python3
# Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
# GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
"""The app's own playing as OSC for visuals (docs/tidal_mirror.md): the same
messages, by --osc, as tests/mirror_test.cpp checks for a Tracker's."""
import os
import socket
import struct
import subprocess
import sys
import tempfile
import threading


def text(b, i):
    e = b.index(b"\0", i)
    return b[i:e].decode(), (e + 4) & ~3


def message(b):
    address, i = text(b, 0)
    tags, i = text(b, i)
    out = [address]
    for t in tags[1:]:
        if t == "s":
            v, i = text(b, i)
        else:
            v = round(struct.unpack(">" + t, b[i:i + 4])[0], 2)
            i += 4
        out.append(v)
    return out


got = []
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind(("127.0.0.1", 0))
sock.settimeout(8)


def listen():
    while True:
        try:
            b = sock.recv(65536)
        except socket.timeout:
            return
        if b == b"end":
            return
        if b.startswith(b"#bundle"):
            i = 16
            while i < len(b):
                n = struct.unpack(">I", b[i:i + 4])[0]
                got.append(message(b[i + 4:i + 4 + n]))
                i += 4 + n
        else:
            got.append(message(b))


reader = threading.Thread(target=listen)
reader.start()
with tempfile.TemporaryDirectory() as d:
    path = os.path.join(d, "t.tidal")
    with open(path, "w") as f:
        f.write('d1 $ s "bd*4" # room 0.25\n\nd2 $ s "nosuchsound*4" # legato 0.5\n')
    subprocess.run([sys.argv[1], path, "--superdirt", "127.0.0.1:9", "--osc", "127.0.0.1:%d" % sock.getsockname()[1],
                    "--keys", "ctrl+Return ctrl+2 ctrl+Return wait:2900 ctrl+E Q wait:300"],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=30, check=True)
socket.socket(socket.AF_INET, socket.SOCK_DGRAM).sendto(b"end", sock.getsockname())
reader.join()

status = 0
for want in (["/tc/note/d1", "bd", 60.0], ["/tc/fx/d1/room", 0.25], ["/tc/note/d2", "nosuchsound"], ["/tc/eval", "d2", 1],
             ["/tc/track/d1", 1, 0, 0], ["/tc/code/d1", 'd1 $ s "bd*4" # room 0.25'], ["/tc/lit", "d1"], ["/tc/clock", 1],
             ["/tc/button", "perform", 1, 0], ["/tc/pad", 13, 1, 0], ["/tc/perform", 1], ["/tc/move", "ply 3 $ silence", "d2"]):
    ok = any(m[:len(want)] == want for m in got)
    print("ok  " if ok else "FAIL", "osc", *want)
    status |= not ok
sys.exit(status)
