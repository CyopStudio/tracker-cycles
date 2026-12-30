# Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
# GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
# Converts made-up songs with made-up samples (sines, so a slice is known by
# its pitch) and checks the pages, the instruments and the report.
import math, os, struct, subprocess, sys, tempfile, wave

tool, dump = (os.path.abspath(a) for a in sys.argv[1:3])
tmp = tempfile.mkdtemp()
passed = failed = 0


def check(what, ok, seen=""):
    global passed, failed
    if ok:
        passed += 1
    else:
        failed += 1
        print("FAILED:", what, "\n", seen)


def wav(path, hz, seconds, rate=44100, channels=1, width=2):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    w = wave.open(path, "wb")
    w.setnchannels(channels), w.setsampwidth(width), w.setframerate(rate)
    data = bytearray()
    for i in range(int(rate * seconds)):
        v = 0.5 * math.sin(2 * math.pi * hz * i / rate)
        b = bytes([int(v * 127) + 128]) if width == 1 else int(v * (1 << (8 * width - 1))).to_bytes(width, "little", signed=True)
        data += b * channels
    w.writeframes(bytes(data))
    w.close()


def aiff(path, hz, seconds, rate=44100):
    n = int(rate * seconds)
    pcm = b"".join(struct.pack(">h", int(16000 * math.sin(2 * math.pi * hz * i / rate))) for i in range(n))
    ext = struct.pack(">HQ", 16383 + 15, rate << (63 - 15))  # 80-bit float
    body = b"COMM" + struct.pack(">IhIh", 18, 1, n, 16) + ext + b"SSND" + struct.pack(">III", len(pcm) + 8, 0, 0) + pcm
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "wb").write(b"FORM" + struct.pack(">I", len(body) + 4) + b"AIFF" + body)


s = tmp + "/samples/"
wav(s + "kit/a.wav", 200, 0.2)
wav(s + "kit/B.wav", 300, 0.2, rate=48000, channels=2, width=3)  # sorts between a and c, as on Windows
wav(s + "kit/c.WAV", 400, 0.2, rate=22050, width=1)
aiff(s + "kit/d.aif", 500, 0.2)
open(s + "kit/notes.txt", "w").write("not a sample")
wav(s + "kick/k.wav", 100, 0.1)
wav(s + "loop/one.wav", 250, 1.0)
wav(s + "loop/two.wav", 350, 3.0)
for i in range(60):
    wav(s + "many/%02d.wav" % i, 200 + 20 * i, 0.03)


def run(name, text, *args):
    os.makedirs(tmp + "/songs", exist_ok=True)
    song = tmp + "/songs/" + name + ".tidal"
    open(song, "w").write(text)
    r = subprocess.run([tool, "--samples", tmp + "/samples", "--out", tmp + "/out", "--force", *args, song], capture_output=True, text=True)
    check(name + " converts", r.returncode == 0, r.stderr)
    return tmp + "/out/" + name


def read(path):
    return open(path).read() if os.path.exists(path) else ""


def pages(p):
    return {f: read(p + "/Pages/" + f) for f in sorted(os.listdir(p + "/Pages"))}


def instruments(p):
    d = p + "/instruments/"
    out = {}
    for f in sorted(os.listdir(d)):
        t = subprocess.run([dump, d + f], capture_output=True, text=True).stdout.split()
        out[t[0]] = t[1:]
    return out


def pitches(v):
    return [int(x.split(":")[1]) for x in v[3:]]


def near(a, b):
    return len(a) == len(b) and all(abs(x - y) <= 0.02 * y for x, y in zip(a, b))


# samples picked by number: one instrument, a slice per file
p = run("beat", 'setcps (120/60/4)\n\nd1 $ s "kick*4"\n\nd2 $ n "0 1 2 7" # s "kit"\n\nd1 silence\n')
r, ins, pg = read(p + "/conversion.txt"), instruments(p), pages(p)["01-beat.tidal"]
check("same notes", "all the same sample, pitch and time" in r, r)
check("kit's slices are its files in order, resampled", near(pitches(ins.get("kit", ["", "", ""])), [200, 300, 400, 500]), ins)
check("kit is sliced", ins["kit"][0] == "mode=4", ins)
check("kick is a one-shot", ins["kick"][0] == "mode=0" and near(pitches(ins["kick"]), [100]), ins)
check("the code is the same", 'd2 $ n "0 1 2 7" # s "kit"' in pg and 'd1 $ s "kick*4"' in pg, pg)
check("setcps", pg.startswith("setcps (120/60/4)"), pg)
check("project.mt", os.path.getsize(p + "/project.mt") == 2324)
check("the song is kept", 'd1 silence' in read(p + "/original/beat.txt"))

# loops and slices of a sample: its own one-shot, at the page's tempo
p = run("loops", 'setcps 0.5\n\nd1 $ loopAt 2 $ splice 8 "0 3 [2 1] 7" $ s "loop:1"\n\nd2 $ slice 4 "0 2" $ s "loop"\n')
r, ins, pg = read(p + "/conversion.txt"), instruments(p), pages(p)["01-loops.tidal"]
check("loops play the same", "all the same sample, pitch and time" in r, r)
check("a loop is a one-shot", ins["loop1"][0] == "mode=0" and near(pitches(ins["loop1"]), [350]), ins)
check("a long one streams", ins["loop1"][1] == "streamed=1" and ins["loop0"][1] == "streamed=0", ins)
check("3 s at 0.5 cycles a second", '"loop1" # speed 1.5' in pg, pg)

# more files than an instrument has slices
p = run("lots", 'd1 $ n "0 47 48 59" # s "many"\n')
r, ins = read(p + "/conversion.txt"), instruments(p)
check("many files", "all the same sample, pitch and time" in r and len(pitches(ins["many"])) <= 48, r)

# synths, their controls, and things a Tracker doesn't have
p = run("synth", '''d1 $ every' 4 3 (const $ n "0 12") $ n "0 0 3"
  -- a comment in the middle
  # s "tb303" # ffreq (range 200 2000 sine) # res 0.5 # slide "0 1"
  # wave 1 # sawcurve 0.4 # orbit 2

d2 $ jux (# squiz 2) $ s "kick" # squiz 3

d12 $ note "c'min'i" # s "superpiano" # room 0.5

d10 $ s "nosuch kick"
''')
r, pg = read(p + "/conversion.txt"), pages(p)["01-synth.tidal"]
check("synth notes", "all the same sample, pitch and time" in r, r)
check("tb303", 'm1 $ sew "<0!3 1>" (n "0 12") $ n "0 0 3"' in pg and '# s "acd"' in pg and "# cutoff (range 42 84 sine)" in pg
      and "# resonance 64" in pg and '# slid "0 1"' in pg and "wave" not in pg, pg)
check("dropped controls are listed", "sawcurve" in r and "squiz" in r, r)
check("squiz is gone", 'd2 $ s "kick"' in pg, pg)
check("d12 with a synth is a MIDI track", 'm4 $ note "[3, 7, 12]"' in pg and '"wtfm"' in pg and "# room 64" in pg, pg)
check("d10 finds a free track", 'd1 $ s "nosuch kick"' in pg and "plays on d1" in r, pg)
check("the missing folder is named", "found for: nosuch" in r, r)
check("engine files", sorted(os.listdir(p + "/Midi")) == ["acd.txt", "wtfm.txt"])

# scraps are listed, the rest converts
p = run("scrap", 'd1 $ s "kick"\n\nd2 $ foo bar $ s "kick"\n\n:t jumpMod\n\nd3 $\n')
r = read(p + "/conversion.txt")
check("scraps", "line 3:" in r and "line 5:" in r and "line 7:" in r and "1 blocks" in r, r)

# a do block is a scene: its own page and tempo
p = run("scenes", 'setcps 0.5\n\nd1 $ s "kick"\n\ndo {\n  jumpMod 1 4 $ s "kick*2";\n  jumpMod 2 4 $ s "kit:1" # cps (150/60/4)\n}\n')
pg = pages(p)
check("a page per scene", list(pg) == ["01-scenes.tidal", "02-scenes 1.tidal"], pg)
check("the scene's tempo", pg["02-scenes 1.tidal"].startswith("setcps (150/60/4)") and "# cps" not in pg["02-scenes 1.tidal"], pg)

# several songs in one project share their sounds, each with its tempo
other = tmp + "/songs/beat.tidal"
p = run("second", 'setcps 0.75\n\nd1 $ s "kick kick"\n', "--into", "set", other)
p = tmp + "/out/set"
pg, ins = pages(p), instruments(p)
check("a page per song", list(pg) == ["01-beat.tidal", "02-second.tidal"], pg)
check("tempos", pg["01-beat.tidal"].startswith("setcps (120/60/4)") and pg["02-second.tidal"].startswith("setcps 0.75"), pg)
check("shared sounds", sorted(ins) == ["kick", "kit"], ins)

# a folder that isn't ours is never written over
os.makedirs(tmp + "/out/mine")
open(tmp + "/out/mine/keep.txt", "w").write("x")
open(tmp + "/songs/mine.tidal", "w").write('d1 $ s "kick"\n')
r = subprocess.run([tool, "--samples", tmp + "/samples", "--out", tmp + "/out", "--force", tmp + "/songs/mine.tidal"], capture_output=True, text=True)
check("someone's folder is left alone", r.returncode == 1 and os.listdir(tmp + "/out/mine") == ["keep.txt"], r.stderr)

print("%d passed, %d failed" % (passed, failed))
sys.exit(failed > 0)
