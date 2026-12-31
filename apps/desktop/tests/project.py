#!/usr/bin/env python3
# Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
# GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
# Tracker projects and .pti instruments in the desktop app: made-up projects
# are opened and saved by headless key sessions, and their files compared.
# Usage: tests/project.py build/tidal-desktop
import os, shutil, socket, struct, subprocess, sys, tempfile, wave

APP = os.path.abspath(sys.argv[1])
failed = 0


def check(what, ok, detail=""):
    global failed
    print(("ok   " if ok else "FAIL ") + what + ("" if ok else "  " + str(detail)))
    failed += not ok


def pti(name, frames=1000, mode=0, slices=(), stereo=False, version=9, volume=50, legacy=False, **kw):
    """A .pti as the Tracker writes it (strInstrument, core/source/mtStructs.h)."""
    b = bytearray(388)
    b[0:4] = b"TI\x01\x00"
    b[4:8] = bytes([1, 5, 0, 1])
    b[8:12] = bytes([version] * 4)
    struct.pack_into("<H", b, 12, 368 if legacy else 372)
    b[16] = 1
    b[20] = kw.get("type", 0)
    b[21:21 + len(name)] = name.encode()
    struct.pack_into("<I", b, 60, kw.get("length", frames))
    b[75:76] = kw.get("stream", b"\0")
    b[76] = mode
    struct.pack_into("<4H", b, 78, *kw.get("points", (0, 1, 65534, 65535)))
    struct.pack_into("<f4HfHBB", b, 92, 1.0, *kw.get("env", (0, 10, 0, 0, 1.0, 1000, 0, 1)))
    struct.pack_into("<ffBBbbB", b, 260, *kw.get("filter", (1.0, 0.0, 0, 0)), *kw.get("tune", (0, 0)), volume)
    struct.pack_into("<h", b, 276, kw.get("pan", 50))
    struct.pack_into("<%dH" % len(slices), b, 280, *slices)
    b[376] = len(slices)
    b[386] = 16
    if legacy:
        b = b[:384]
    left = [(i * 7) % 2000 - 1000 for i in range(frames)]
    pcm = left + ([-v for v in left] if stereo else [])
    return bytes(b) + b"CRC!" + struct.pack("<%dh" % len(pcm), *pcm)


def put(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data if isinstance(data, bytes) else data.encode())


def tree(d):
    out = {}
    for r, _, fs in os.walk(d):
        for f in fs:
            p = os.path.join(r, f)
            out[os.path.relpath(p, d).replace(os.sep, "/")] = open(p, "rb").read()
    return out


def run(*args, keys="msg", backend="print"):
    r = subprocess.run([APP, "--backend", backend, "--keys", keys, *args], capture_output=True, text=True, timeout=30)
    return r.returncode, r.stdout, r.stderr


def settings(path):
    s = {}
    for l in open(path):
        k, _, v = l.strip().partition(" ")
        s[k] = v
    return s


top = tempfile.mkdtemp(prefix="tc-project-").replace(os.sep, "/")
try:
    # paths: a wrong one is an error, not a new file; Windows ones work in WSL
    for what, path in (("a folder", top + "/nowhere"), ("a file in no folder", top + "/nowhere/a.tidal")):
        code, _, err = run(path)
        check("not there: " + what, code == 1 and "no such file or folder" in err, err)
    check("a new .tidal file is fine", run(top + "/new.tidal")[0] == 0)
    if os.name != "nt":
        r = subprocess.run([APP, "--backend", "print", "--keys", "msg", "C:\\No Such\\Song"], capture_output=True, text=True,
                           timeout=30, env=dict(os.environ, WSL_DISTRO_NAME="Test"))
        check("a Windows path in WSL", "/mnt/c/No Such/Song: no such" in r.stderr, r.stderr)
    put(top + "/mt/project.mt", "x")
    code, _, err = run(top + "/mt/project.mt", keys="msg")
    check("project.mt opens its folder", code == 0 and "0 instruments" in err, err)
    # tracker.scd is there even when the project doesn't open
    os.makedirs(top + "/empty")
    code, _, err = run("--mirror", top + "/m0/deep", top + "/empty", backend="engine")
    check("tracker.scd comes first", code == 1 and "isn't a Tracker project" in err and
          os.path.exists(top + "/m0/deep/tracker.scd") and '"%s/m0/deep/tracker.scd".load' % top in err, err)

    # ---- a project as the Tracker saves it
    song = top + "/card/Projects/Song"
    messy = '-- by hand\nd1 $   s "kick*4"   #  gain 1\n'  # not how the editor writes it
    put(song + "/Pages/01-intro.tidal", messy)
    put(song + "/Pages/02-drop.tidal", 'd1 $ s "amen:3 amen"\n\nm1 $ n "0" # s "td3"\n')
    put(song + "/lets.tidal", 'let   beat = "kick*2"\n')
    put(song + "/project.mt", b"\0binary\xff")
    put(song + "/instruments/1 Kick.pti", pti("Kick", points=(6554, 1, 65534, 32768), tune=(-12, 50), volume=100,
                                              filter=(0.5, 1.3, 1, 1), pan=75))
    put(song + "/instruments/2 Amen.pti", pti("Amen", 4000, 5, (0, 16384, 32768), stereo=True))
    put(song + "/instruments/10 Pad 01.pti", pti("Pad 01", 2000, 1, points=(0, 6554, 32768, 65535)))
    put(song + "/instruments/11 wt.pti", pti("wt", 2048, 6, type=1))
    put(song + "/instruments/12 bad.pti", b"nonsense")
    put(song + "/instruments/readme.txt", "not an instrument")
    put(top + "/card/Tidal/Midi/td3.txt", "name td3\nchannel 2\n")
    before = tree(song)
    mirror = top + "/mirror"

    code, out, err = run("--mirror", mirror, song, keys="ctrl+S msg Keypad_* msg Keypad_/ ctrl+S msg")
    check("opens", code == 0, err)
    check("reports memory and problems", "4 instruments, 0.0 MB" in err and "wt: wavetable" in err
          and "bad.pti: not a Tracker instrument" in err, err)
    check("page 2 opens", "page drop (2 of 2)" in out, out)
    check("saving untouched pages writes nothing", tree(song) == before and out.count("nothing changed") == 2, out)

    # ---- instrument banks: B to H in folders, the pages' banks in banks.txt
    put(top + "/banks/Pages/01-a.tidal", 'd1 $ s "kick low"\n')
    put(top + "/banks/Pages/02-b.tidal", 'd1 $ s "low"\n')
    put(top + "/banks/instruments/1 Kick.pti", pti("Kick"))
    put(top + "/banks/instruments/B/2 Low.pti", pti("Low"))
    put(top + "/banks/instruments/H/48 Last.pti", pti("Last"))
    code, out, err = run("--mirror", mirror + "2", top + "/banks", keys="ctrl+Right ctrl+Right msg ctrl+S last")
    check("banks open", code == 0 and "3 instruments" in err, err)
    check("no banks.txt while every page has bank A", not os.path.exists(top + "/banks/banks.txt"), tree(top + "/banks"))
    code, out, err = run("--mirror", mirror + "2", top + "/banks", keys="Keypad_* ctrl+Keypad_* ctrl+S msg")
    check("the page's bank is saved", os.path.exists(top + "/banks/banks.txt") and
          open(top + "/banks/banks.txt").read() == "AB\n", out + err)
    m = mirror + "2/instruments/" + os.listdir(mirror + "2/instruments")[0]
    check("the mirror has every bank", open(m + "/instruments.txt").read() == "01 kick\n50 low\n384 last\n",
          open(m + "/instruments.txt").read())

    # ---- the mirror
    m = mirror + "/instruments/" + os.listdir(mirror + "/instruments")[0]
    check("mirror lists what can play", open(m + "/instruments.txt").read() == "01 kick\n02 amen\n10 pad_01\n",
          open(m + "/instruments.txt").read())
    k = settings(m + "/01/settings.txt")
    check("points", (k["start"], k["end"]) == ("100", "500"), k)
    check("tune, volume, pan", (float(k["tune"]), round(float(k["gain"])), k["pan"]) == (-11.5, 16, "0.75"), k)
    check("filter", k["filter"] == "2" and abs(float(k["cutoff"]) - 20 * 2 ** 4.77) < 0.1 and k["q"] == "2", k)
    a = settings(m + "/02/settings.txt")
    check("slices", a["slices"] == "0 1000 2000" and a["mode"] == "5" and a["channels"] == "2", a)
    with wave.open(m + "/02/audio.wav") as w:
        v = struct.unpack("<8000h", w.readframes(4000))
        check("stereo WAV", w.getparams()[:4] == (2, 2, 44100, 4000) and v[:4] == (-1000, 1000, -993, 993), w.getparams())
    p = settings(m + "/10/settings.txt")
    check("loop", (p["mode"], p["loop1"], p["loop2"]) == ("1", "200", "1000"), p)
    stamps = {f: os.stat(m + "/" + f).st_mtime_ns for f in tree(m)}
    put(song + "/instruments/2 Amen.pti", pti("Amen", 5000, 5, (0, 16384)))
    run("--mirror", mirror, song)
    changed = sorted(f for f in tree(m) if os.stat(m + "/" + f).st_mtime_ns != stamps.get(f))
    check("only a changed .pti is made again", changed == ["02/audio.wav", "02/settings.txt"], changed)
    check("tracker.scd is there to run", os.path.getsize(mirror + "/tracker.scd") > 0)
    before = tree(song)

    # ---- saving one page
    edit = "Up Up Up End text:%20#%20pan%200.2 Return "
    code, out, err = run(song, keys=edit + "ctrl+S msg")
    now = tree(song)
    changed = [f for f in set(before) | set(now) if before.get(f) != now.get(f)]
    check("only the edited page is written", changed == ["Pages/01-intro.tidal"] and "saved 01-intro.tidal" in out,
          (changed, out, err))
    check("the edit is in it", b"pan 0.2" in now["Pages/01-intro.tidal"] and b"by hand" in now["Pages/01-intro.tidal"],
          now["Pages/01-intro.tidal"])

    # ---- the card's copy changed meanwhile: asks once
    def racing(keys, change):
        r = subprocess.Popen([APP, "--backend", "print", "--keys", "wait:1200 " + keys, song], stdout=subprocess.PIPE,
                             stderr=subprocess.DEVNULL, text=True)
        import time
        time.sleep(0.6)
        change()
        return r.communicate(timeout=30)[0]
    other = 'd1 $ s "amen"\n'
    out = racing(edit + "ctrl+S msg", lambda: put(song + "/Pages/01-intro.tidal", other))
    check("a page changed on both sides isn't overwritten", "changed outside the app: Pages/01-intro.tidal" in out
          and tree(song)["Pages/01-intro.tidal"] == other.encode(), out)
    out = racing(edit + "ctrl+S ctrl+S msg", lambda: put(song + "/Pages/01-intro.tidal", 'd1 $ s "kick"\n'))
    check("saving again replaces it", "saved 01-intro.tidal" in out and b"amen" in tree(song)["Pages/01-intro.tidal"], out)

    # ---- names
    put(song + "/Pages/01-intro.tidal", 'd1 $ s "kick cowbell"\n')
    code, out, err = run(song, keys="ctrl+Return msg")
    check("a name the project doesn't have", "not an instrument of this project: cowbell" in out, out)
    put(song + "/Pages/01-intro.tidal", 'd1 $ s "kick" # coarse 4\n')
    code, out, err = run(song, keys="ctrl+Return msg")
    check("a project keeps to what the Tracker plays", "ERROR tracker mode" in out, out)
    put(song + "/Pages/02-drop.tidal", "d1 $ fast (\n")
    put(song + "/Pages/01-intro.tidal", "d1 $ fast (\n")
    before = tree(song)
    code, out, err = run(song, keys="ctrl+S")
    check("a page that doesn't parse: says where, touches nothing", code == 1 and "intro 1:" in err
          and tree(song) == before, err)

    # ---- the 1.0 layout: saved as the Tracker does now, and only after an edit
    old = top + "/Old"
    put(old + "/old.tidal", 'd1 $ s "kick"\n')
    put(old + "/Pages/02.tidal", 'd2 $ s "kick"\n')
    put(old + "/pages.txt", "verse\nchorus\n")
    before = tree(old)
    run(old, keys="ctrl+S")
    check("an old project opened and saved stays as it is", tree(old) == before, tree(old).keys())
    run(old, keys="Up Up End text:%20#%20pan%200.2 Return ctrl+S")
    check("edited, it gets today's layout", sorted(tree(old)) == ["Pages/01-verse.tidal", "Pages/02-chorus.tidal"],
          tree(old).keys())

    # ---- a blank project from a Tracker; not a project; loose .pti files
    put(top + "/Blank/project.mt", b"x")
    code, out, err = run(top + "/Blank", keys="ctrl+S msg text:s%20\"a\" Return ctrl+S")
    check("a blank project", code == 0 and sorted(tree(top + "/Blank")) == ["Pages/01-page1.tidal", "project.mt"],
          (out, err, tree(top + "/Blank").keys()))
    code, out, err = run(top)
    check("some other folder is refused", code == 1 and "isn't a Tracker project" in err, err)
    put(top + "/loose/a.pti", pti("Hat"))
    put(top + "/loose/b.pti", pti("Old", mode=5, version=1, legacy=True, slices=()))  # version 1: 5 = wavetable, now 6
    put(top + "/loose/c.pti", pti("short", 100, length=7000))
    put(top + "/loose/d.pti", pti("..", 100))
    code, out, err = run("--pti", top + "/loose", "--mirror", top + "/m2")
    lm = top + "/m2/instruments/" + os.listdir(top + "/m2/instruments")[0]
    check("loose instruments", open(lm + "/instruments.txt").read() == "01 hat\n03 short\n04 .\n"
          and settings(lm + "/03/settings.txt")["frames"] == "100" and "old: wavetable" in err,
          (err, open(lm + "/instruments.txt").read()))

    # ---- telling SuperCollider
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    s.settimeout(10)
    put(song + "/Pages/01-intro.tidal", 'd1 $ s "KICK"\n')
    r = subprocess.Popen([APP, "--superdirt", "127.0.0.1:%d" % s.getsockname()[1], "--mirror", mirror, "--keys",
                          "wait:1500 msg ctrl+Return wait:1500", song], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                         text=True)

    def osc(t):
        return t.encode() + b"\0" * (4 - len(t) % 4)
    msg, who = s.recvfrom(2000)
    check("/tc/load names the mirror", msg == osc("/tc/load") + osc(",s") + osc(m), msg)
    s.sendto(osc("/tc/loaded") + osc(",si") + osc(m) + struct.pack(">i", 3), who)
    out = r.communicate(timeout=30)[0]
    check("its answer is shown", "msg: SuperCollider has 3 instruments" in out, out)
    s.settimeout(1)
    seen = b""
    try:
        while b"/dirt/play" not in seen:
            seen = s.recv(2000)
    except socket.timeout:
        pass
    check("a name in capitals finds its instrument", b"s\0\0\0kick\0" in seen, seen)
finally:
    shutil.rmtree(top)
sys.exit(1 if failed else 0)
