#!/usr/bin/env python3
"""Compares the CPiano engine with SuperCollider's MdaPiano, which SuperDirt's superpiano plays.

    compare.py [--wav DIR]

Needs sclang, scsynth, the sc3-plugins, g++ and numpy. Plays the same notes on both and prints, for
each case, how far apart the levels and the spectrums (in thirds of an octave) are, and how large the
difference between the two waveforms is.
"""
import argparse
import os
import struct
import subprocess
import tempfile
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
RATE = 44100
SECONDS = 1.5
# superpiano's, for a velocity of 1 and a note of one second
SUPERPIANO = {"hard": 0.8, "velhard": 0.8, "muffle": 0.8, "velmuff": 0.8, "velcurve": 0.8, "stereo": 0.2,
              "decay": 0.1, "release": 0.8, "random": 0.05, "stretch": 0.1}
NOTES = [24, 36, 41, 48, 55, 60, 67, 72, 79, 84, 96, 105]
CASES = {
    "superpiano": (100, {}),
    "velocity 0.5": (50, {"hard": 0.4}),
    "velocity 1.2": (120, {"hard": 0.96}),
    "long": (100, {"decay": 0.4}),
    "mda's defaults": (100, {"hard": 0.5, "velhard": 0.5, "muffle": 1.0, "velmuff": 0.5, "velcurve": 0.33,
                             "stereo": 0.5, "decay": 0.5, "random": 0.0, "stretch": 0.5}),
    "muffled": (60, {"muffle": 0.2, "velmuff": 0.2}),
    "wide": (100, {"stereo": 1.0}),
    "detuned": (100, {"random": 0.7, "stretch": 0.9}),
}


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


def compile_def(folder):
    names = list(SUPERPIANO)
    args = ", ".join(f"{n}=0" for n in names)
    pass_on = ", ".join(f"{n}: {n}" for n in names)
    with open(f"{folder}/def.scd", "w") as f:
        # A key is found from the frequency, which rounds down without the 0.01.
        f.write(f'SynthDef(\\mda, {{ |freq=440, vel=100, {args}| Out.ar(0, '
                f'MdaPiano.ar(freq + 0.01, vel: vel, {pass_on})) }}).writeDefFile("{folder}"); 0.exit;\n')
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QTWEBENGINE_DISABLE_SANDBOX="1")
    done = subprocess.run(["sclang", f"{folder}/def.scd"], env=env, capture_output=True, text=True, timeout=100)
    assert os.path.exists(f"{folder}/mda.scsyndef"), done.stdout[-2000:]


def supercollider(folder, velocity, params):
    extra = [x for k, v in params.items() for x in (k, float(v))]
    out = []
    with open(f"{folder}/score.osc", "wb") as f:
        f.write(bundle(0, [message("/d_load", f"{folder}/mda.scsyndef")]))
        for i, note in enumerate(NOTES):
            at = i * SECONDS + 0.1
            f.write(bundle(at, [message("/s_new", "mda", 1000 + i, 0, 0, "freq", 440 * 2 ** ((note - 69) / 12),
                                        "vel", float(velocity), *extra)]))
            f.write(bundle(at + SECONDS - 0.05, [message("/n_free", 1000 + i)]))
        f.write(bundle(len(NOTES) * SECONDS + 0.2, [message("/c_set", 50, 0.0)]))
    subprocess.run(["scsynth", "-N", f"{folder}/score.osc", "_", f"{folder}/sc.raw", str(RATE), "RAW",
                    "float", "-o", "2"], check=True, capture_output=True)
    data = np.fromfile(f"{folder}/sc.raw", "<f4").reshape(-1, 2).astype(float)
    for i in range(len(NOTES)):
        start = int((i * SECONDS + 0.1) * RATE)
        out.append(data[start - 64:start + int((SECONDS - 0.05) * RATE) - 200])
    return out


def engine(folder, velocity, params):
    out = []
    for note in NOTES:
        data = subprocess.run([f"{folder}/render", f"{HERE}/../../engines/piano_samples.bin", str(SECONDS), "99",
                               str(note), str(velocity)] + [f"{k}={v}" for k, v in params.items()],
                              capture_output=True, check=True)
        out.append(np.frombuffer(data.stdout, "<f4").reshape(-1, 2).astype(float))
    return out


def align(sc, mine):
    """SuperCollider starts notes on its own blocks."""
    size = 2048
    skip = next(i for i in range(len(sc)) if np.abs(sc[i]).max() > 0)
    best = min(range(max(skip - 8, 0), skip + 9),
               key=lambda o: ((sc[o:o + size] - mine[:size]) ** 2).sum())
    length = min(len(sc) - best, len(mine))
    return sc[best:best + length], mine[:length]


def bands(x):
    power = (np.abs(np.fft.rfft(x * np.hanning(len(x))[:, None], axis=0)) ** 2).sum(axis=1)
    freq = np.fft.rfftfreq(len(x), 1 / RATE)
    edges = 25 * 2 ** (np.arange(0, 30) / 3)
    return np.array([10 * np.log10(power[(freq >= a) & (freq < b)].sum() + 1e-9)
                     for a, b in zip(edges, edges[1:])])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--wav", help="also write both as .wav files here")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        subprocess.run(["g++", "-O2", "-std=c++20", "-o", f"{folder}/render", f"{HERE}/render.cpp"], check=True)
        compile_def(folder)
        print(f"{'case':16} {'level':>6} {'worst':>6} {'spectrum':>9} {'worst':>6} {'difference':>11} {'worst':>6}   (dB)")
        for name, (velocity, changes) in CASES.items():
            params = {**SUPERPIANO, **changes}
            level, spectrum, difference = [], [], []
            pairs = [align(x, y) for x, y in
                     zip(supercollider(folder, velocity, params), engine(folder, velocity, params))]
            for x, y in pairs:
                level.append(20 * np.log10(y.std() / x.std()))
                p, q = bands(x), bands(y)
                loud = p > p.max() - 50
                spectrum.append(np.abs(p - q)[loud].mean())
                difference.append(20 * np.log10((x - y).std() / x.std() + 1e-9))
            level = np.array(level)
            print(f"{name:16} {level.mean():+6.2f} {level[np.abs(level).argmax()]:+6.2f} {np.mean(spectrum):9.2f} "
                  f"{max(spectrum):6.2f} {np.mean(difference):11.1f} {max(difference):6.1f}")
            if args.wav:
                os.makedirs(args.wav, exist_ok=True)
                for which, who in enumerate(("sc", "engine")):
                    data = np.concatenate([pair[which] for pair in pairs])
                    with wave.open(f"{args.wav}/{name.replace(' ', '-')}.{who}.wav", "wb") as f:
                        f.setparams((2, 2, RATE, 0, "NONE", ""))
                        f.writeframes((np.clip(data, -1, 1) * 32767).astype("<i2").tobytes())


main()
