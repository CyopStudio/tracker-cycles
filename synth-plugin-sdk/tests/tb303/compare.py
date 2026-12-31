#!/usr/bin/env python3
"""Compares the CP303 engine with the SuperCollider synth it comes from.

    compare.py <tb303.scd> [--wav DIR] [--tbff DIR]

Needs sclang, scsynth, g++ and numpy. Renders the same steps with both and prints, for each case,
how far the level and the spectrum of each note are apart. --tbff is a folder with a TBFF.so built
for this machine (its class has to be in SuperCollider's Extensions folder); without it the diode
filter is not compared.

Held notes die away in the engine and not in the SynthDef: 0.9 dB by the end of a sixteenth here.
"""
import argparse
import os
import re
import struct
import subprocess
import sys
import tempfile
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
RATE = 44100
STEP = 0.125
# note, accent, slide into the next, as in the SynthDef's example
LINE = [(36, 0, 0), (36, 0, 0), (48, 1, 0), (36, 0, 1), (39, 0, 0), (36, 1, 0), (31, 0, 1), (48, 1, 0),
        (36, 1, 0), (36, 1, 0), (43, 0, 1), (34, 0, 1), (46, 0, 0), (36, 0, 0), (60, 1, 1), (24, 0, 0)]
STILL = {"drift": 0, "quirk": 0}
CASES = {
    "defaults": {},
    "defaults, no quirk": STILL,
    "low resonance": {**STILL, "ffreq": 700, "res": 0.2, "env": 0.5, "dec": 0.3},
    "open": {**STILL, "ffreq": 2400, "res": 0.6, "env": 0.6, "dec": 0.4, "asym": 0.15},
    "square": {**STILL, "wave": 1, "ffreq": 400, "res": 0.8, "env": 0.5, "dec": 0.3},
    "square, biased": {**STILL, "wave": 1, "sqbias": 0.5, "sqslope": 0.5, "ffreq": 1400, "drive": 2},
    "driven": {**STILL, "drive": 8, "ffreq": 500, "res": 0.9, "env": 0.2, "dec": 0.9, "accamt": 0.4},
    "diode": {**STILL, "ftype": 1, "ffreq": 400, "res": 0.5, "env": 0.5, "dec": 0.3},
    "diode, resonant": {**STILL, "ftype": 1, "ffreq": 300, "res": 0.85, "env": 0.4, "dec": 0.5},
    "diode, driven": {**STILL, "ftype": 1, "fdrive": 7, "drive": 2, "ffreq": 800, "res": 0.8,
                      "env": 0.1, "dec": 0.1, "accamt": 0.5},
}
GATE = 0.6


def osc_string(text):
    data = text.encode() + b"\0"
    return data + b"\0" * (-len(data) % 4)


def message(address, *args):
    tags, data = ",", b""
    for a in args:
        if isinstance(a, str):
            tags, data = tags + "s", data + osc_string(a)
        elif isinstance(a, int):
            tags, data = tags + "i", data + struct.pack(">i", a)
        else:
            tags, data = tags + "f", data + struct.pack(">f", a)
    return osc_string(address) + osc_string(tags) + data


def bundle(time, messages):
    data = b"#bundle\0" + struct.pack(">Q", int(time * 2**32))
    for m in messages:
        data += struct.pack(">i", len(m)) + m
    return struct.pack(">i", len(data)) + data


def compile_defs(scd, folder):
    """The SynthDefs as they are in the file, but mono and without SuperDirt."""
    text = open(scd).read()
    code = text[text.index("(\n~tb303Bus"):text.index("  ---------------- TIDAL")]
    code = code[1:code.rindex(")\n\n")]
    code = re.sub(r"fork \{ s\.sync;.*?\};\n", "", code)
    code = code.replace("~tb303Bus.setn([60, 0, 0, 0, 0]);", "")
    code, found = re.subn(r"DirtPan\.ar\(shaped, ~dirt\.numChannels, pan, (.*)\)\);", r"shaped * (\1));", code)
    assert found == 1, "the output line has changed"
    code = code.replace("}).add;", '}).writeDefFile("%s");' % folder)
    path = os.path.join(folder, "defs.scd")
    with open(path, "w") as f:
        f.write("(\n" + code + "\n0.exit;\n)\n")
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QTWEBENGINE_DISABLE_SANDBOX="1")
    done = subprocess.run(["sclang", path], env=env, capture_output=True, text=True, timeout=100)
    if not os.path.exists(os.path.join(folder, "tb303.scsyndef")):
        sys.exit(done.stdout[-2000:])


def supercollider(folder, params, tbff):
    load = [message("/d_load", f"{folder}/{n}.scsyndef") for n in ("tb303", "tb303drift")]
    events = [(0.0, load + [message("/c_setn", 0, 5, 60.0, 0.0, 0.0, 0.0, 0.0),
                            message("/s_new", "tb303drift", 100, 0, 0, "bus", 5, "seed", 303)])]
    extra = [x for k, v in params.items() for x in (k, float(v))]
    for i, (note, accent, slide) in enumerate(LINE):
        freq = 440 * 2 ** ((note - 69) / 12)
        events.append((0.1 + i * STEP, [message(
            "/s_new", "tb303", 1000 + i, 1, 0, "freq", freq, "sustain", STEP, "acc", accent,
            "slide", slide, "gatelen", GATE, *extra)]))
    end = 0.1 + len(LINE) * STEP + 0.2
    with open(f"{folder}/score.osc", "wb") as f:
        for time, messages in events:
            f.write(bundle(time, messages))
        f.write(bundle(end, [message("/c_set", 50, 0.0)]))
    path = "/usr/lib/SuperCollider/plugins" + (":" + tbff if tbff else "")
    subprocess.run(["scsynth", "-N", f"{folder}/score.osc", "_", f"{folder}/sc.raw", str(RATE), "RAW",
                    "float", "-o", "1", "-U", path], check=True, capture_output=True)
    return np.fromfile(f"{folder}/sc.raw", "<f4").astype(float)


def engine(folder, params):
    # The SynthDef's amp is 0.4, the engine's level at 100 % is 0.6.
    lines = [f"rate {RATE}", f"set volume {0.4 / 0.6}"] + [f"set {k} {v}" for k, v in params.items()]
    slid = 0
    for i, (note, accent, slide) in enumerate(LINE):
        at = 0.1 + i * STEP
        lines.append(f"on {at} {note} {accent} {slid}")
        if not slide:
            lines.append(f"off {at + STEP * GATE - 0.004}")
        slid = slide
    lines.append(f"end {0.1 + len(LINE) * STEP + 0.2}")
    data = subprocess.run([f"{folder}/render"], input=("\n".join(lines) + "\n").encode(),
                          capture_output=True, check=True)
    return np.frombuffer(data.stdout, "<f4").astype(float)


def bands(x):
    """Level in thirds of an octave, in dB."""
    power = np.abs(np.fft.rfft(x * np.hanning(len(x)), 8192)) ** 2
    freq = np.fft.rfftfreq(8192, 1 / RATE)
    edges = 40 * 2 ** (np.arange(0, 28) / 3)
    return np.array([10 * np.log10(power[(freq >= a) & (freq < b)].sum() + 1e-9)
                     for a, b in zip(edges, edges[1:])])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("scd")
    parser.add_argument("--wav", help="also write both as .wav files here")
    parser.add_argument("--tbff", default="")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        subprocess.run(["g++", "-O2", "-std=c++20", "-o", f"{folder}/render", f"{HERE}/render.cpp"], check=True)
        compile_defs(args.scd, folder)
        print(f"{'case':22} {'level':>7} {'worst note':>11} {'spectrum':>9} {'worst note':>11}   (dB)")
        for name, params in CASES.items():
            if params.get("ftype") and not args.tbff:
                continue
            sc, mine = supercollider(folder, params, args.tbff), engine(folder, params)
            level, spectrum = [], []
            for i in range(len(LINE)):
                a = int((0.1 + i * STEP) * RATE)
                b = a + int(STEP * GATE * RATE)
                x, y = sc[a:b], mine[a:b]
                level.append(20 * np.log10(y.std() / x.std()))
                p, q = bands(x), bands(y)
                loud = p > p.max() - 40
                spectrum.append(np.abs(p - q)[loud].mean())
            level, spectrum = np.array(level), np.array(spectrum)
            print(f"{name:22} {level.mean():+7.2f} {level[np.abs(level).argmax()]:+11.2f} "
                  f"{spectrum.mean():9.2f} {spectrum.max():11.2f}")
            if args.wav:
                os.makedirs(args.wav, exist_ok=True)
                for who, x in (("sc", sc), ("engine", mine)):
                    file = f"{args.wav}/{name.replace(', ', '-').replace(' ', '-')}.{who}.wav"
                    with wave.open(file, "wb") as f:
                        f.setparams((1, 2, RATE, 0, "NONE", ""))
                        f.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())


main()
