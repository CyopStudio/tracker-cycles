#!/usr/bin/env python3
"""Writes the CPiano patches to sd-card/System/Synths/Patches/CPiano.

Update PARAMS when the engine's parameters change.
"""
import os
import struct

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../..")
OUT = os.path.join(ROOT, "sd-card/System/Synths/Patches/CPiano")

# In the order of PianoParamId, with the defaults.
PARAMS = {
    "tune": 0, "dynamics": 0.8, "volume": 1, "hard": 0.8, "velhard": 0.8, "tone": 0.8, "veltone": 0.8,
    "decay": 0.1, "release": 0, "pedal": 0, "width": 0.2, "fine": 0, "random": 0.05, "stretch": 0.1,
}
MACROS = [("Tone", "tone"), ("Hardness", "hard"), ("Decay", "decay"), ("Release", "release"),
          ("Width", "width"), ("Pedal", "pedal")]
ONE_WAY = ("Pedal",)  # from 0 up, the others from the middle


def mda(decay, release, hard, velhard, tone, veltone, dynamics, width, fine, random, stretch, volume=1):
    """A program of mda Piano, in its order (without the polyphony)."""
    return {"decay": decay, "release": release, "hard": hard, "velhard": velhard, "tone": tone,
            "veltone": veltone, "dynamics": dynamics, "width": width, "fine": fine - 0.5,
            "random": random, "stretch": stretch, "volume": volume}


PATCHES = {
    "SuperPiano": {},
    "SuperPiano Ring": {"decay": 0.5, "release": 0.4},
    # mda Piano's own
    "mda Piano": mda(0.5, 0.5, 0.5, 0.5, 0.803, 0.251, 0.376, 0.5, 0.5, 0.246, 0.5),
    "Plain": mda(0.5, 0.5, 0.5, 0.5, 0.751, 0, 0.452, 0, 0.5, 0, 0.5),
    "Compressed": mda(0.902, 0.399, 0.623, 0.5, 1, 0.331, 0.299, 0.499, 0.5, 0, 0.5),
    "Dance": mda(0.399, 0.251, 1, 0.5, 0.672, 0.124, 0.127, 0.249, 0.5, 0.283, 0.667),
    "Concert": mda(0.648, 0.5, 0.5, 0.5, 0.298, 0.602, 0.55, 0.85, 0.5, 0.339, 0.66),
    "Dark": mda(0.5, 0.602, 0, 0.5, 0.304, 0.2, 0.336, 0.651, 0.5, 0.317, 0.5),
    "School": mda(0.45, 0.598, 0.626, 0.5, 0.603, 0.5, 0.174, 0.331, 0.5, 0.421, 0.801),
    "Broken": mda(0.05, 0.957, 0.5, 0.5, 0.299, 1, 0, 0.5, 0.45, 0.718, 0),
    # Others
    "Soft Felt": {"hard": 0, "velhard": 0.4, "tone": 0.15, "veltone": 0.2, "dynamics": 0.4,
                  "decay": 0.45, "release": 0.3, "width": 0.4, "stretch": 0.5, "volume": 1.5},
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
