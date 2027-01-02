# Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
# GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
# Converts made-up songs with made-up samples (sines, so a slice is known by
# its pitch) and checks the pages, the instruments and the report.
import math, os, re, struct, subprocess, sys, tempfile, wave, zlib

tool, dump = (os.path.abspath(a) for a in sys.argv[1:3])
midi = next(d for d in (os.path.dirname(tool) + "/midi", os.path.dirname(tool) + "/../midi") if os.path.isdir(d))
tmp = tempfile.mkdtemp().replace(os.sep, "/")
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
mt = open(p + "/project.mt", "rb").read()
src = open(os.path.dirname(os.path.abspath(__file__)) + "/../../../core/source/mtStructs.h").read()
types = re.search(r"enum fileType\s*{(.*?)}", src, re.S).group(1).replace(" ", "").replace("\n", "").split(",")
version = int(re.search(r"PROJECT_FILE_VERSION = (\d+)", src).group(1))
# what the firmware checks before it opens one (loadProjectFileFormFileStruct)
check("project.mt", len(mt) == 2324 and mt[:2] == b"MT" and struct.unpack_from("<H", mt, 2)[0] == types.index("fileTypeProject")
      and mt[8] == version and struct.unpack_from("<H", mt, 12)[0] == len(mt) and struct.unpack_from("<I", mt, 2320)[0] == zlib.crc32(mt[:2320]), mt[:16])
check("the song is kept", 'd1 silence' in read(p + "/original/beat.txt"))

# loops and slices of a sample: its own one-shot, at the page's tempo
p = run("loops", 'setcps 0.5\n\nd1 $ loopAt 2 $ splice 8 "0 3 [2 1] 7" $ s "loop:1"\n\nd2 $ slice 4 "0 2" $ s "loop"\n')
r, ins, pg = read(p + "/conversion.txt"), instruments(p), pages(p)["01-loops.tidal"]
check("loops play the same", "all the same sample, pitch and time" in r, r)
check("a loop is a one-shot", ins["loop1"][0] == "mode=0" and near(pitches(ins["loop1"]), [350]), ins)
check("a long one streams", ins["loop1"][1] == "streamed=1" and ins["loop0"][1] == "streamed=0", ins)
check("3 s at 0.5 cycles a second", '"loop1" # speed 1.5' in pg, pg)

# layered notes sound together; a cut, or slices that just run into each other, don't
def voices(name, code):
    return read(run(name, "setcps 0.5\n\nd1 $ " + code + "\n") + "/Pages/01-" + name + ".tidal")
LOOP = 'slice 8 "0 1 2 <3 [0 0/2]>" $ s "loop"'
check("a plain loop: one voice", "voices" not in voices("vloop", "loopAt 1 $ " + LOOP))
check("jux in a loop", "# voices 2" in voices("vjux", "loopAt 1 $ every 3 (jux rev) $ " + LOOP))
check("off in a loop", "# voices 2" in voices("voff", "loopAt 1 $ off 0.0625 (# gain 0.6) $ " + LOOP))
check("superimpose", "# voices 2" in voices("vsup", 'superimpose (# up 7) $ s "bd*4"'))
check("stack", "# voices 3" in voices("vstack", 'stack [s "bd*4", s "bd*2" # up 5, s "bd" # up 7]'))
check("jux with cut: as it was", "voices" not in voices("vcut", "loopAt 1 $ jux rev $ " + LOOP + " # cut 1"))
check("cut without a loop", "voices" not in voices("vcut2", 'superimpose (# up 7) $ s "bd*4" # cut 1'))

# silence at the ends of a sample goes, a pause in it stays; what the code cuts up or loops is left alone
def parts(path, *seconds):  # silence and sound by turns
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setparams((1, 2, 44100, 0, "NONE", ""))
        for k, n in enumerate(seconds):
            w.writeframes(b"".join(struct.pack("<h", int(9000 * math.sin(i / 20)) if k % 2 else i % 3 - 1) for i in range(int(n * 44100))))
def lengths(v):
    return [int(x.split(":")[0]) / 44100 for x in v[3:]]
def about(a, b):
    return len(a) == len(b) and all(0 <= x - y < 0.025 for x, y in zip(a, b))
parts(s + "pad/a.wav", 0.3, 0.1, 0.05, 0.1, 0.4)
parts(s + "pad/b.wav", 0.2, 0.1, 0.3)
parts(s + "pad/c.wav", 0.5)
p = run("trim", 'd1 $ s "pad"\n')
check("trim: a one-shot, with its pause", about(lengths(instruments(p)["pad"]), [0.25]), instruments(p))
check("trim: in the report", "Silence at the start and end is gone: 0.68 s, from 1 sample." in read(p + "/conversion.txt"), read(p + "/conversion.txt"))
p = run("trims", 'd1 $ n "0 1 2" # s "pad"\n')
check("trim: every slice", about(lengths(instruments(p)["pad"]), [0.25, 0.1, 0]), instruments(p))
p = run("trimloop", 'setcps 0.5\n\nd1 $ loopAt 1 $ splice 4 "0 1 2 3" $ s "pad"\n\nd2 $ s "pad:1"\n\nd3 $ s "pad"\n')
r, ins = read(p + "/conversion.txt"), instruments(p)
check("trim: a loop keeps its length", about(lengths(ins["pad0"]), [0.95]) and about(lengths(ins["pad"]), [0.25, 0.1, 0]), ins)
check("trim: and the report says so", "Kept at full length, because the code cuts them up or loops them: pad0" in r and "all the same sample" in r, r)

# more files than an instrument has slices
p = run("lots", 'd1 $ n "0 47 48 59" # s "many"\n')
r, ins = read(p + "/conversion.txt"), instruments(p)
check("many files", "all the same sample, pitch and time" in r and len(pitches(ins["many"])) <= 48, r)

# synths, their controls, and things a Tracker doesn't have
p = run("synth", '''d1 $ every' 4 3 (const $ n "0 12") $ n "0 0 3"
  -- a comment in the middle
  # s "tb303" # ffreq (range 200 2400 sine) # res 0.5 # slide "0 1"
  # wave 1 # sawcurve 0.4 # orbit 2

d2 $ jux (# squiz 2) $ s "kick" # squiz 3

d12 $ note "c'min'i" # s "superpiano" # room 0.5

d10 $ s "nosuch kick"
''')
r, pg = read(p + "/conversion.txt"), pages(p)["01-synth.tidal"]
check("synth notes", "all the same sample, pitch and time" in r, r)
check("tb303", 'm1 $ sew "<0!3 1>" (n "0 12") $ n "0 0 3"' in pg and '# s "cp303"' in pg and "# cutoff (range 54 101 sine)" in pg
      and "# res 0.5" in pg and '# slid "0 1"' in pg and "# wave 1" in pg and "# sawcurve 0.4" in pg, pg)
check("dropped controls are listed", "orbit" in r and "squiz" in r, r)
check("squiz is gone", 'd2 $ s "kick"' in pg, pg)
check("d12 with a synth is a MIDI track", 'm4 $ note "[3, 7, 12]"' in pg and '"cpiano"' in pg and "# room 64" in pg, pg)
check("d10 finds a free track", 'd1 $ s "nosuch kick"' in pg and "plays on d1" in r, pg)
check("the missing folder is named", "SILENT" in r and "found for: nosuch" in r, r)
check("engine files", sorted(os.listdir(p + "/Midi")) == ["cp303.txt", "cpiano.txt"])

check("the module's extra engines", "cp303 isn't one of the module's first eight engines" in r and "on channel 8" in r and "on channel 10" in r, r)

# a synth's sound beyond what a note carries, and one that is a patch
p = run("sounds", '''d1 $ n "0 3" # s "tb303" # acc "0 1" # oct 1 # unit 2 # wave 1 # sawcurve 0.4 # sqbias 0.2 # sqslope 0.3
  # quirk "0.1 0.7" # fatk 0.01 # ftype 1 # fdrive 2 # drive 2 # asym 0.3 # drift 0.1 # accamt 0.5 # accbuild 0.6
  # ffreq (range 100 1000 sine) # res 0.5 # env 0.4 # dec 0.3 # gatelen 0.6 # room 0.2 # delay 0.1 # sz 0.7 # delayfb 0.2 # shape 0.3 # lock 1

d2 $ note "0 7" # s "superfm" # amp2 1 # mod12 "1 2" # ratio2 1.5 # voice 0 # room 0.5 # lpf 2000

d3 $ n "0" # s "superpiano" # muffle 0.5 # stereo 0.3 # detune 0.2

d4 $ n "0" # s "superchip"
''')
r, pg = read(p + "/conversion.txt"), pages(p)["01-sounds.tidal"]
tb = pg.split("m2 $")[0]
check("tb303: 8 controls a note", all("# " + c in tb for c in ("cutoff (range 40 85 sine)", "res 0.5", "env 0.4", "dec 0.3", 'quirk "0.1 0.7"', "room 25", "delay 13", "legato 0.6"))
      and "unitnr" not in tb and "asym" not in tb and "more effects" not in r, tb + r)
check("tb303: the rest is for the patch", "cp303 patch: " in r and "unitnr 2" in r and "sqslope 0.3" in r, r)
check("superfm: its sound is a patch", '# s "cx7" # room 64' in pg and "cx7_banks.html" in r, pg + r)
check("superpiano: superpiano's values", '# s "cpiano" # muffle 0.5 # stereo 0.3 # detune 0.2' in pg, pg)
check("two on one channel", "cx7 and chip are both on channel 9" in r or "chip and cx7 are both on channel 9" in r, r)
p = run("acd", 'd1 $ n "0" # s "tb303" # ffreq 200 # res 0.5 # wave 1\n', "--synth", "tb303=acd")
check("another engine by --synth", '# s "acd" # cutoff 42 # resonance 64' in pages(p)["01-acd.tidal"], pages(p))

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

# --- adding to a project that is there already ---


def tree(d):
    return {os.path.relpath(os.path.join(r, f), d).replace(os.sep, "/"): open(os.path.join(r, f), "rb").read() for r, _, fs in os.walk(d) for f in fs}


def add(project, name, song, *options):
    path = tmp + "/songs/" + name + ".tidal"
    open(path, "w").write(song)
    return subprocess.run([tool, "--samples", tmp + "/samples", "--add-to", project, *options, path], capture_output=True, text=True)


def kept(old, new, but=()):
    return [f for f in old if f not in but and old[f] != new.get(f)]


run("mine", 'd1 $ s "kick kit"\n', "--into", "edited")
home = tmp + "/out/edited"
os.remove(home + "/conversion.txt")
open(home + "/lets.tidal", "w").write('let fill = "x*4"\n')
open(home + "/Pages/02-verse.tidal", "w").write('d1 $ s "kick*8"\n')
kit = [n for n in os.listdir(home + "/instruments") if n.endswith(" kit.pti")][0]
b = bytearray(open(home + "/instruments/" + kit, "rb").read())
b[272] ^= 1  # an edited sound: a new one of this name can't stand in for it
open(home + "/instruments/" + kit, "wb").write(b)
os.makedirs(home + "/Midi")
open(home + "/Midi/cp303.txt", "wb").write(open(midi + "/cp303.txt", "rb").read() + b"\n-- my own\n")
before = tree(home)
r = add(home, "extra", 'setcps 0.7\n\nd1 $ s "kick kit loop:1"\n\nd2 $ n "0 3" # s "tb303"\n\nd3 $ note "0" # s "superpiano"\n')
after = tree(home)
check("add: works", r.returncode == 0 and "page: 3" in r.stdout, r.stdout + r.stderr)
check("add: nothing there is changed", not kept(before, after), kept(before, after))
fresh = sorted(set(after) - set(before))
check("add: the new page", "Pages/03-extra.tidal" in fresh, fresh)
check("add: the same sound is used again", not any(f.endswith(" kick.pti") for f in fresh), fresh)
check("add: an edited one is not", any(f.endswith(" kit2.pti") for f in fresh) and b'kit2' in after["Pages/03-extra.tidal"], fresh)
check("add: only the missing engine file", "Midi/cpiano.txt" in fresh and "Midi/cp303.txt" not in fresh, fresh)
check("add: the song and the report", "original/extra.txt" in fresh and "original/extra-conversion.txt" in fresh and "conversion.txt" not in after, fresh)
check("add: the report says what was there", "the project has it already" in after["original/extra-conversion.txt"].decode())

before = after
r = add(home, "extra", 'd1 $ s "kit"\n')
after = tree(home)
fresh = sorted(set(after) - set(before))
check("add: again is another page", fresh == ["Pages/04-extra.tidal", "original/extra 2-conversion.txt", "original/extra 2.txt"] and not kept(before, after), fresh)

# a full bank A: the next goes to B, and the pages say so
for i in range(48):
    if not any(n.startswith("%d " % (i + 1)) for n in os.listdir(home + "/instruments")):
        open(home + "/instruments/%d x%d.pti" % (i + 1, i), "w").write("not one")  # even an unreadable one keeps its slot
before = tree(home)
r = add(home, "banked", 'd1 $ s "many"\n')
after = tree(home)
check("add: bank B", "instruments/B/1 many.pti" in after and not kept(before, after), r.stderr)
check("add: banks.txt", after.get("banks.txt") == b"AAAAB\n", after.get("banks.txt"))
r = add(home, "third", 'd1 $ s "kick"\n')
check("add: banks.txt grows", tree(home).get("banks.txt") == b"AAAABA\n", tree(home).get("banks.txt"))

# what can't be done leaves the project as it was
before = tree(home)
r = add(home, "nothing", 'd1 $ foo bar\n')
check("add: nothing to convert", r.returncode == 1 and tree(home) == before, r.stdout + r.stderr)
r = add(tmp + "/samples", "wrong", 'd1 $ s "kick"\n')
check("add: not a project", r.returncode == 1 and "isn't a Tracker project" in r.stderr, r.stderr)
for i in range(7, 33):
    open(home + "/Pages/%02d-p.tidal" % i, "w").write('d1 $ s "kick"\n')
before = tree(home)
r = add(home, "full", 'd1 $ s "kick"\n')
check("add: 32 pages are the most", r.returncode == 1 and "32 pages" in r.stderr and tree(home) == before, r.stderr)
old = tmp + "/out/old"
os.makedirs(old + "/instruments")
open(old + "/song.tidal", "w").write('d1 $ s "kick"\n')
r = add(old, "late", 'd1 $ s "kick"\n')
check("add: an earlier layout", r.returncode == 1 and "earlier version" in r.stderr and os.listdir(old + "/instruments") == [], r.stderr)

# a new project beside the one of the same name; the card's own engine files count
card = tmp + "/card/Midi"
os.makedirs(card)
open(card + "/cp303.txt", "wb").write(open(midi + "/cp303.txt", "rb").read())
path = tmp + "/songs/synth.tidal"
r = subprocess.run([tool, "--samples", tmp + "/samples", "--out", tmp + "/out", "--new-name", "--tidal", tmp + "/card", path], capture_output=True, text=True)
check("new name", r.returncode == 0 and "project: " + tmp + "/out/synth 2\n" in r.stdout, r.stdout + r.stderr)
check("the card's engine file isn't copied", os.listdir(tmp + "/out/synth 2/Midi") == ["cpiano.txt"])

# no samples: said on the screen as well, and a wrong folder is an error
r = subprocess.run([tool, "--out", tmp + "/out", "--new-name", tmp + "/songs/mine.tidal"], capture_output=True, text=True)
check("no sample folders is said", "silent, no sample folder found for: kick" in r.stdout, r.stdout + r.stderr)
r = subprocess.run([tool, "--samples", tmp + "/nowhere", "--out", tmp + "/out", tmp + "/songs/mine.tidal"], capture_output=True, text=True)
check("a wrong samples folder", r.returncode == 1 and "no such folder" in r.stderr, r.stderr)

print("%d passed, %d failed" % (passed, failed))
sys.exit(failed > 0)
