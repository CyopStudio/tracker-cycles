#!/usr/bin/env python3
"""Writes the TB303 patches to sd-card/System/Synths/Patches/TB303.

The numbers are the SynthDef's, so that a Tidal line can be copied over: its fixed values, and the
middle of what it sweeps. Update PARAMS when the engine's parameters change.
"""
import os
import struct

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../..")
OUT = os.path.join(ROOT, "sd-card/System/Synths/Patches/TB303")

# In the order of Tb303ParamId, with the defaults.
PARAMS = {
    "wave": 0, "tune": 0, "sawcurve": 0.3, "sqbias": 0.2, "sqslope": 0.25,
    "ftype": 0, "ffreq": 200, "res": 0.8, "fdrive": 1.2, "resmax": 0.1,
    "env": 0.2, "dec": 0.9, "fatk": 0.004,
    "accamt": 0.8, "accbuild": 0.7, "accfrom": 101, "slidetime": 0.06,
    "drive": 1.8, "asym": 0.6,
    "drift": 0.5, "quirk": 0.8, "unit": 0, "volume": 1,
    "slide": 0, "accstep": 0, "octave": 0, "gate": 101,
}
MACROS = [("Cutoff", "ffreq"), ("Resonance", "res"), ("Env Mod", "env"), ("Slide", "slide"),
          ("Accent", "accstep"), ("Octave", "octave")]
ONE_WAY = ("Slide", "Accent")  # from 0 up, the others from the middle
HALF = {"sawcurve": 0.5, "sqbias": 0.5, "sqslope": 0.5}  # what higher values were limited to

PATCHES = {
    "Cyop 303": {},
    # From the songs
    "Acid Cycles": {"ffreq": 320, "res": 0.25, "env": 0.5, "dec": 0.5},
    "Am En": {"wave": 1, "ffreq": 500, "res": 0.5, "env": 0.5, "dec": 0.5, "drive": 1.5, "quirk": 0.7,
              **HALF},
    "Clarkey Kat": {"wave": 1, "sqbias": 0.5, "sqslope": 0.5, "ffreq": 600, "res": 0.5, "env": 0.5,
                    "dec": 0.5, "drive": 2, "quirk": 1},
    "Fast Bel": {"ffreq": 300, "res": 0.65, "env": 0.2, "dec": 0.9, "accamt": 0.4, "drive": 8},
    "Take Care": {"ffreq": 900, "res": 0.5, "env": 0.5, "dec": 0.5},
    "TB Fair": {"ftype": 1, "fdrive": 7, "drive": 2, "ffreq": 800, "res": 0.8, "env": 0.1, "dec": 0.1,
                "accamt": 0.5, "drift": 0.1, **HALF},
    # Others
    "Diode Howl": {"ftype": 1, "ffreq": 300, "res": 0.95, "resmax": 0.06, "env": 0.5, "dec": 0.4,
                   "drive": 2.5},
    "Diode Square": {"ftype": 1, "wave": 1, "sqbias": 0, "ffreq": 260, "res": 0.75, "env": 0.55,
                     "dec": 0.3, "asym": 0.2},
    "Rubber": {"ffreq": 150, "res": 0.4, "env": 0.4, "dec": 0.25, "asym": 0.15, "drive": 1.5,
               "quirk": 0.3, "accamt": 0.5},
    "Clean Unit": {"ffreq": 400, "res": 0.7, "env": 0.5, "dec": 0.3, "asym": 0.0, "drive": 1.2,
                   "drift": 0, "quirk": 0},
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


def patch(changes):
    values = {**PARAMS, **changes}
    assert len(values) == len(PARAMS), changes
    data = b"".join(field(6, number(1, v)) for v in values.values())
    data += field(7, b"") * 4
    for name, param in MACROS + [("Velocity", None), ("Pressure", None)]:
        macro = field(1, name.encode())
        modifiers = [b""] * 6
        if param:
            index = list(PARAMS).index(param)
            modifiers[0] = (b"\x08" + varint(index) if index else b"") + number(2, 1.0)
            macro += (b"" if name in ONE_WAY else b"\x10\x01") + b"\x18\x01"  # bipolar, one modifier
        data += field(8, macro + b"".join(field(4, m) for m in modifiers))
    return data


os.makedirs(OUT, exist_ok=True)
for title, changes in PATCHES.items():
    with open(os.path.join(OUT, title + ".patch"), "wb") as f:
        f.write(patch(changes))
print(len(PATCHES), "patches in", os.path.normpath(OUT))
