#!/usr/bin/env python3
# Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
# GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
# supercollider/tracker.scd without SuperDirt: notes are rendered offline from a
# sample whose values are its frame numbers, so the output says which frames
# played; then the function SuperDirt calls is given a few events.
# Skipped without sclang (Ubuntu: supercollider-language supercollider-server).
import os, re, shutil, struct, subprocess, sys, tempfile, wave

SCD = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "supercollider", "tracker.scd")
if not shutil.which("sclang"):
    print("skip tests/supercollider.py: no sclang")
    sys.exit(0)

LOOP = "start: 100, loop1: 200, loop2: 400, end: 900"
# what, instrument settings, the note, frames expected at these times (in frames after the start)
CASES = [
    ("one-shot, start to end", "start: 100, end: 500", "delta: 1", {60: 160, 300: 400, 450: 0}),
    ("backwards", "start: 100, end: 500", "delta: 1, speed: -1", {60: 439, 300: 199, 450: 0}),
    ("n is pitch", "", "delta: 1, n: 12", {60: 120, 300: 600}),
    ("n picks a slice", "mode: 4, slices: [0, 300, 600]", "delta: 1, n: 4", {60: 360, 250: 550, 350: 0}),
    ("slices: note is pitch", "mode: 4, slices: [0, 300, 600]", "delta: 1, n: 1, note: 12", {60: 420, 200: 0}),
    ("beat slices keep their pitch", "mode: 5, slices: [0, 300, 600]", "delta: 1, n: -1, note: 12", {60: 660, 300: 900}),
    ("a slice that plays through", "mode: 4, slices: [0, 300, 600], through: 1", "delta: 1, n: 1", {60: 360, 500: 800}),
    ("loop forward", "mode: 1, " + LOOP, "delta: 0.02", {60: 160, 350: 250, 550: 250, 1100: 0}),
    ("loop backward", "mode: 2, " + LOOP, "delta: 0.02", {60: 160, 350: 350, 450: 250, 550: 350}),
    ("ping-pong", "mode: 3, " + LOOP, "delta: 0.02", {60: 160, 350: 350, 450: 250, 550: 250}),
    ("loop, reversed", "mode: 1, " + LOOP, "delta: 0.03, speed: -1", {60: 839, 750: 349, 950: 349}),
    ("begin and end", "", "delta: 1, begin: 0.5, end: 0.75", {60: 560, 200: 700, 300: 0}),
    ("volume, legato", "gain: 0.5", "delta: 0.01, legato: 0.5", {60: 30, 200: 100, 400: 0}),
    ("sustain", "", "delta: 1, sustain: 0.005", {200: 200, 400: 0}),
    ("attack from the pattern", "", "delta: 1, attack: 0.02", {441: 220}),
]
top = tempfile.mkdtemp(prefix="tc-sc-")
try:
    with wave.open(top + "/ramp.wav", "wb") as w:
        w.setparams((1, 2, 44100, 0, "NONE", ""))
        w.writeframes(struct.pack("<1000h", *[i * 16 for i in range(1000)]))
    with open(top + "/run.scd", "w") as f:
        f.write("""(
var orbit = (defaultParentEvent: (speed: 1, begin: 0, end: 1, pan: 0.5, sustain: 9, diversion: { ~mine })), score, ins;
~dirt = (server: Server.default, numChannels: 2, orbits: [orbit]);
2.do { "%s".load };
ins = { |over| (channels: 1, mode: 0, frames: 1000, start: 0, loop1: 0, loop2: 1000, end: 1000, slices: [], tune: 0, gain: 1,
	pan: 0.75, env: 1, delay: 0, attack: 0, hold: 0, decay: 0, sustain: 1, release: 0.003, filter: 0, cutoff: 1000, q: 0.7,
	rate: 44100, buffer: 0).putAll(over) };
~tcInstruments[\\kick] = ins.(());
// as SuperDirt 1.7.4 does it: a note without n has n = \\none, the diversion is
// asked again before the synth starts, and cut finds what to stop by hash
[(s: \\kick, n: 3, delta: 0.5, speed: 2), (s: \\bd, n: 3, mine: 7), (s: \\kick, speed: 0, delta: 1),
	(s: \\kick, n: \\none, delta: 0.5, legato: 0.1, cutoff: 300, pan: 0.2)].do { |e|
	e.parent = orbit.defaultParentEvent;
	e.use { ("EVENT" + ~diversion.(\\x) + ~s + ~sustain.round(0.0001) + ~pan + ~tcFilter + e.keys.includes(\\speed)
		+ (~tcRate ? 0).round(0.001) + (~hash == \\kick.identityHash) + ~diversion.value).postln };
};
score = [[0, [\\d_recv, SynthDescLib.global[\\tcInstrument1].def.asBytes]], [0, [\\b_allocRead, 0, "%s/ramp.wav"]]];
[%s].do { |c, i|
	var e = ~tcNote.(ins.(c[0]), c[1]), args = [], at = 0.1 + (i * 0.1);
	e.keysValuesDo { |k, v| if(k.asString.beginsWith("tc")) { args = args ++ [k, v] } };
	score = score ++ [[at, [\\s_new, \\tcInstrument1, 1000 + i, 0, 0, \\out, 0, \\pan, 0] ++ args],
		[at + min(e[\\total], 0.09), [\\n_free, 1000 + i]]];
};
score = score.add([3, [\\c_set, 0, 0]]);
Score(score.sort { |a, b| a[0] <= b[0] }).recordNRT("%s/o.osc", "%s/o.wav", nil, 44100, "WAV", "float",
	ServerOptions.new.numOutputBusChannels_(2).blockSize_(1), action: { 0.exit });
)
""" % (os.path.abspath(SCD), top, ", ".join("[(%s), (%s)]" % (c[1], c[2]) for c in CASES), top, top))
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QTWEBENGINE_DISABLE_SANDBOX="1", HOME=top)
    r = subprocess.run(["sclang", top + "/run.scd"], env=env, capture_output=True, text=True, timeout=50)
    failed = 0

    def check(what, ok, detail):
        global failed
        failed += not ok
        print("ok   " + what if ok else "FAIL %s  %s" % (what, detail))
    events = re.findall(r"^EVENT (.*)$", r.stdout, re.M)
    check("SuperDirt's events", events == ["nil tcInstrument1 0.0095 0.75 0 false 2.378 true nil", "7 bd 9.0 0.5 nil false 0.0 false 7",
                                           "true kick 9.0 0.5 nil false 0.0 false nil", "nil tcInstrument1 0.0227 0.2 0 false 1.0 true nil"],
          events or r.stdout[-2000:])
    b = open(top + "/o.wav", "rb").read()
    at = b.index(b"data") + 8
    v = struct.unpack("<%df" % ((len(b) - at) // 4), b[at:at + (len(b) - at) // 4 * 4])[::2]
    for i, (what, _, _, want) in enumerate(CASES):
        s = round((0.1 + 0.1 * i) * 44100)
        got = {t: round(v[s + t] * 2 ** 0.5 * 2048) for t in want}
        check(what, all(abs(got[t] - want[t]) <= 4 for t in want), (want, got))
finally:
    shutil.rmtree(top)
sys.exit(1 if failed else 0)
