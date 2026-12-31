#!/usr/bin/env python3
"""Writes the CX7 engine's patches to sd-card/System/Synths/Patches/CX7. All of them are our own.

  make_patches.py                    these patches
  make_patches.py bank.syx folder    the 32 voices of a DX7 bank, as tools/cx7_banks.html does it
"""
import os
import re
import struct
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../..")
OUT = os.path.join(ROOT, "sd-card/System/Synths/Patches/CX7")

# The engine's parameters: 145 settings with the numbers of the DX7's voice data, then ours.
SETTINGS = 145
VOLUME, FM, ATTACK, DECAY, RELEASE, MODULATION, OUT_LEVEL, COUNT = 145, 146, 147, 148, 149, 150, 186, 192
PITCH_RATE, PITCH_LEVEL, ALGORITHM, FEEDBACK, SYNC = 126, 130, 134, 135, 136
SPEED, DELAY, PMD, AMD, LFO_SYNC, WAVE, PMS, TRANSPOSE = range(137, 145)
TRIANGLE, SINE = 0, 4
FREE = 32
MACROS = [("FM", FM, True), ("Feedback", FEEDBACK, True), ("Attack", ATTACK, True), ("Decay", DECAY, True),
          ("Algorithm", ALGORITHM, True), ("Vibrato", PMD, False)]


def init():
    values = [0.0] * COUNT
    for i in range(6):
        values[i * 21:i * 21 + 21] = [99, 99, 99, 99, 99, 99, 99, 0, 39, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 7]
    values[5 * 21 + 16] = 99
    values[PITCH_RATE:PITCH_RATE + 8] = [99] * 4 + [50] * 4
    values[SYNC] = values[LFO_SYNC] = 1
    values[SPEED], values[PMS], values[TRANSPOSE] = 35, 3, 24
    values[VOLUME] = values[FM] = 1
    values[OUT_LEVEL] = 1
    return values


def op(level, ratio=1.0, rates=(99, 50, 30, 60), levels=(99, 95, 90, 0), vel=2, detune=0, scale=0, am=0,
       right=0, fixed=None):
    """An operator. `right` is how much quieter it gets towards the top, from C3 up."""
    coarse = 0 if ratio < 1 else int(ratio)
    fine = round((ratio / (coarse or 0.5) - 1) * 100)
    mode = 0
    if fixed:
        mode, coarse, fine = 1, *fixed
    return [*rates, *levels, 39, 0, right, 0, 0, scale, am, vel, level, mode, coarse, fine, detune + 7]


def voice(algorithm, ops, feedback=0, volume=1.0, **more):
    """`ops` are operators 1 to 6."""
    values = init()
    for number, settings in enumerate(ops):
        values[(5 - number) * 21:(5 - number) * 21 + 21] = settings
    values[ALGORITHM], values[FEEDBACK], values[VOLUME] = algorithm - 1, feedback, volume
    for name, value in more.items():
        values[globals()[name.upper()]] = value
    return values


def free(ops, modulation, outs, volume=1.0, **more):
    """`modulation` is {(to, from): radians}, by the operators' numbers."""
    values = voice(FREE + 1, ops, 0, volume, **more)
    for (to, source), amount in modulation.items():
        values[MODULATION + (to - 1) * 6 + source - 1] = amount
    values[OUT_LEVEL:OUT_LEVEL + 6] = outs
    return values


OFF = op(0)
PLUCK = dict(rates=(97, 32, 24, 55), levels=(99, 80, 0, 0))
TINE = dict(rates=(99, 58, 30, 60), levels=(99, 60, 0, 0))
HOLD = dict(rates=(90, 60, 40, 62), levels=(99, 98, 96, 0))
SLOW = dict(rates=(50, 40, 30, 42), levels=(99, 97, 95, 0))
BLOW = dict(rates=(68, 45, 30, 60), levels=(99, 92, 88, 0))
DRUM = dict(rates=(99, 60, 40, 60), levels=(99, 40, 0, 0))

PATCHES = {
    "Tine Piano": voice(5, [op(97, 1, vel=2, scale=2, **PLUCK), op(62, 14, vel=6, scale=3, right=20, **TINE),
                            op(95, 1, vel=2, scale=2, detune=2, **PLUCK), op(76, 1, vel=5, scale=2, right=12, **PLUCK),
                            op(90, 1, vel=2, scale=2, detune=-3, **PLUCK), op(74, 1, vel=5, scale=2, right=12, **PLUCK)],
                       feedback=5),
    "Rubber Bass": voice(18, [op(99, 1, vel=2, rates=(99, 40, 28, 70), levels=(99, 92, 70, 0)),
                              op(80, 1, vel=5, rates=(99, 52, 35, 70), levels=(99, 72, 40, 0)),
                              op(78, 0.5, vel=3, rates=(99, 60, 35, 70), levels=(99, 65, 30, 0)),
                              op(66, 2, vel=4, rates=(99, 66, 35, 70), levels=(99, 50, 0, 0)), OFF, OFF],
                         feedback=6, transpose=12),
    "Solid Bass": voice(1, [op(99, 1, rates=(99, 45, 25, 72), levels=(99, 94, 85, 0)),
                            op(84, 1, vel=4, rates=(99, 48, 30, 72), levels=(99, 80, 60, 0)),
                            op(94, 0.5, rates=(99, 45, 25, 72), levels=(99, 94, 85, 0)),
                            op(72, 3, vel=5, rates=(99, 62, 30, 72), levels=(99, 55, 20, 0)), OFF, OFF],
                        transpose=12),
    "Bell": voice(5, [op(95, 1, vel=2, rates=(99, 28, 20, 44), levels=(99, 80, 0, 0)),
                      op(80, 3.5, vel=3, rates=(99, 30, 20, 44), levels=(99, 75, 0, 0)),
                      op(88, 2, vel=2, rates=(99, 35, 22, 46), levels=(99, 70, 0, 0)),
                      op(74, 7, vel=4, rates=(99, 38, 22, 46), levels=(99, 60, 0, 0)),
                      op(82, 1, vel=2, detune=5, rates=(99, 24, 18, 42), levels=(99, 85, 0, 0)),
                      op(66, 1.41, vel=3, rates=(99, 30, 20, 44), levels=(99, 70, 0, 0))]),
    "Mallet": voice(7, [op(99, 1, vel=2, scale=3, rates=(99, 42, 35, 45), levels=(99, 60, 0, 0)),
                        op(70, 4, vel=5, scale=3, right=15, **DRUM), op(86, 4, vel=4, scale=4, **DRUM),
                        op(60, 10, vel=5, scale=4, right=20, **DRUM), OFF, OFF]),
    "Brass": voice(22, [op(98, 1, vel=2, **BLOW),
                        op(82, 1, vel=3, rates=(58, 40, 30, 60), levels=(99, 88, 82, 0)),
                        op(94, 1, vel=2, detune=3, **BLOW), op(94, 1, vel=2, detune=-3, **BLOW),
                        op(90, 1, vel=2, detune=1, **BLOW),
                        op(80, 1, vel=3, rates=(54, 40, 30, 60), levels=(99, 88, 80, 0))],
                   feedback=6, volume=0.8),
    "Organ": voice(32, [op(92, 0.5, vel=0, **HOLD), op(94, 1, vel=0, **HOLD), op(88, 1.5, vel=0, **HOLD),
                        op(84, 2, vel=0, **HOLD), op(76, 3, vel=0, **HOLD),
                        op(74, 4, vel=2, rates=(99, 62, 50, 70), levels=(99, 60, 40, 0))],
                   feedback=3, volume=0.75, speed=42, pmd=4, pms=2),
    "Strings": voice(2, [op(96, 1, vel=1, detune=4, **SLOW), op(74, 1, vel=2, **SLOW),
                         op(94, 1, vel=1, detune=-4, **SLOW), op(76, 2, vel=2, detune=2, **SLOW),
                         op(58, 3, vel=2, detune=-2, **SLOW), OFF],
                     speed=38, delay=45, pmd=9, pms=3, wave=SINE),
    "Glass Pad": voice(5, [op(94, 1, vel=1, detune=-5, rates=(50, 30, 25, 42), levels=(99, 97, 94, 0)),
                           op(64, 5, vel=2, rates=(60, 22, 20, 42), levels=(99, 70, 60, 0), am=2),
                           op(94, 1, vel=1, detune=5, rates=(47, 30, 25, 42), levels=(99, 97, 94, 0)),
                           op(62, 2, vel=2, rates=(40, 25, 22, 42), levels=(99, 85, 75, 0), am=1),
                           op(80, 2, vel=1, rates=(45, 30, 25, 42), levels=(99, 95, 90, 0)),
                           op(52, 9, vel=3, rates=(45, 25, 20, 42), levels=(99, 60, 45, 0))],
                       feedback=2, speed=18, amd=50, wave=TRIANGLE),
    "Clav": voice(3, [op(99, 1, vel=2, scale=2, rates=(99, 42, 30, 78), levels=(99, 85, 0, 0)),
                      op(82, 3, vel=3, scale=1, right=12, rates=(99, 40, 28, 78), levels=(99, 86, 50, 0)),
                      op(74, 1, vel=3, rates=(99, 45, 30, 78), levels=(99, 80, 40, 0)), OFF, OFF, OFF]),
    "Lead": voice(8, [op(99, 1, vel=1, **HOLD), op(78, 1, vel=2, **HOLD), op(93, 1, vel=1, detune=4, **HOLD),
                      op(82, 1, vel=2, **HOLD), OFF, OFF],
                  feedback=7, speed=36, delay=50, pmd=12, pms=3, wave=SINE),
    "Metal Hit": voice(16, [op(99, 1, vel=2, rates=(99, 45, 38, 45), levels=(99, 65, 0, 0)),
                            op(82, 1.73, vel=2, **DRUM), op(80, 3.14, vel=2, **DRUM), op(76, 7.13, vel=3, **DRUM),
                            op(84, 5.41, vel=2, **DRUM), op(80, 11.5, vel=3, **DRUM)], feedback=7),
    # Algorithm 33: each operator modulates any other
    "Free Ring": free([op(99, 1, vel=1, rates=(99, 35, 25, 45), levels=(99, 88, 60, 0)),
                       op(99, 1, vel=2, rates=(99, 45, 30, 45), levels=(99, 80, 60, 0)),
                       op(99, 2.01, vel=2, rates=(99, 40, 28, 45), levels=(99, 75, 50, 0)), OFF, OFF, OFF],
                      {(1, 2): 2.4, (2, 3): 1.6, (3, 1): 1.2}, [1, 0, 0.3, 0, 0, 0]),
    "Free Growl": free([op(99, 1, vel=1, **HOLD), op(99, 0.5, vel=2, **HOLD),
                        op(99, 1, vel=2, rates=(99, 38, 28, 60), levels=(99, 80, 65, 0)),
                        op(99, 1, vel=1, detune=5, **HOLD), OFF, OFF],
                       {(1, 2): 3.0, (2, 1): 1.5, (1, 3): 2.2, (3, 3): 1.0, (4, 2): 2.5, (4, 3): 1.4},
                       [0.8, 0, 0, 0.8, 0, 0], transpose=12),
}


def varint(n):
    out = b""
    while n > 127:
        out += bytes([n & 127 | 128])
        n >>= 7
    return out + bytes([n])


def field(number, data):
    return varint(number << 3 | 2) + varint(len(data)) + data


def number(index, value):
    return varint(index << 3 | 5) + struct.pack("<f", value)


def patch(values):
    assert len(values) == COUNT
    data = b"".join(field(6, number(1, v)) for v in values)
    data += field(7, b"") * 4
    for name, param, bipolar in MACROS + [("Velocity", None, False), ("Pressure", None, False)]:
        macro = field(1, name.encode())
        modifiers = [b""] * 6
        if param is not None:
            modifiers[0] = (b"\x08" + varint(param) if param else b"") + number(2, 1.0)
            macro += (b"\x10\x01" if bipolar else b"") + b"\x18\x01"  # bipolar, one modifier
        data += field(8, macro + b"".join(field(4, m) for m in modifiers))
    return data


def unpack(v):
    """A voice of a bank, 128 bytes, to the settings and the name."""
    values = []
    for i in range(6):
        b = v[i * 17:i * 17 + 17]
        values += [*b[:11], b[11] & 3, b[11] >> 2 & 3, b[12] & 7, b[13] & 3, b[13] >> 2 & 7, b[14], b[15] & 1,
                   b[15] >> 1 & 31, b[16], b[12] >> 3 & 15]
    values += [*v[102:110], v[110] & 31, v[111] & 7, v[111] >> 3 & 1, *v[112:116], v[116] & 1, v[116] >> 1 & 7,
               v[116] >> 4 & 7, v[117]]
    most = ([99] * 11 + [3, 3, 7, 3, 7, 99, 1, 31, 99, 14]) * 6 + [99] * 8 + [31, 7, 1, 99, 99, 99, 99, 1, 5, 7, 48]
    name = bytes(c if 32 <= c < 127 else 32 for c in v[118:128]).decode()
    return [min(a, b) for a, b in zip(values, most)], name


def convert(bank, folder):
    data = open(bank, "rb").read()
    start = data.find(b"\xf0\x43")
    voices = data[start + 6:start + 6 + 4096] if start >= 0 and data[start + 3] == 9 else data[:4096]
    assert len(voices) == 4096, "not a bank of 32 voices"
    os.makedirs(folder, exist_ok=True)
    for i in range(32):
        settings, name = unpack(voices[i * 128:i * 128 + 128])
        values = init()
        values[:SETTINGS] = settings
        name = " ".join(re.sub(r'[\\/:*?"<>|.]', " ", name).split()) or "Voice"
        with open(os.path.join(folder, f"{i + 1:02} {name}.patch"), "wb") as f:
            f.write(patch(values))


if __name__ == "__main__":
    if len(sys.argv) == 3:
        convert(*sys.argv[1:])
    else:
        os.makedirs(OUT, exist_ok=True)
        for title, values in PATCHES.items():
            with open(os.path.join(OUT, title + ".patch"), "wb") as f:
                f.write(patch(values))
        print(len(PATCHES), "patches in", os.path.normpath(OUT))
