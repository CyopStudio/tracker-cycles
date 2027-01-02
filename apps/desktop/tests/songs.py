#!/usr/bin/env python3
# Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
# GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
# Open / import Tidal song in the desktop app: its page is driven by headless
# key sessions, with a made-up song and samples.
# Usage: tests/songs.py build/tidal-desktop
import math, os, shutil, struct, subprocess, sys, tempfile, wave

APP = os.path.abspath(sys.argv[1])
failed = 0


def check(what, ok, detail=""):
    global failed
    print(("ok   " if ok else "FAIL ") + what + ("" if ok else "  " + str(detail)))
    failed += not ok


def wav(path, hz):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setparams((1, 2, 44100, 0, "NONE", ""))
        w.writeframes(b"".join(struct.pack("<h", int(9000 * math.sin(i * hz / 7018))) for i in range(4000)))


def tree(d):
    return {os.path.relpath(os.path.join(r, f), d).replace(os.sep, "/"): open(os.path.join(r, f), "rb").read() for r, _, fs in os.walk(d) for f in fs}


tmp = tempfile.mkdtemp().replace(os.sep, "/")
EDIT = "End text:%20#%20pan%200.2 Return "
samples, songs, projects = tmp + "/samples", tmp + "/songs", tmp + "/projects"
wav(samples + "/kick/a.wav", 100)
wav(samples + "/kit/a.wav", 200)
wav(samples + "/kit/b.wav", 300)
os.makedirs(songs)
open(songs + "/alpha.tidal", "w").write('setcps 0.6\n\nd1 $ s "kick*4"\n\nd2 $ foo bar\n')
open(songs + "/beta.tidal", "w").write('setcps 0.7\n\nd1 $ s "kit:1 kick"\n')
open(songs + "/gamma.tidal", "w").write('d1 $ foo bar\n')


def app(file, keys, *options):
    r = subprocess.run([APP, "--backend", "print", "--samples", samples, "--songs", songs, "--projects", projects, *options,
                        *([file] if file else []), "--keys", keys], capture_output=True, text=True, timeout=60)
    return r.stdout + r.stderr


# from nothing: the first song is selected
o = app("", "opensong songpage:%s/page.png songkey:Return last msg songpage:%s/report.png" % (tmp, tmp))
p = projects + "/alpha"
check("open: a project", os.path.exists(p + "/Pages/01-alpha.tidal") and os.path.exists(p + "/conversion.txt"), o)
check("open: it is in the editor", "converted" in o, o)

# the same song again gets a name of its own
app("", "opensong songkey:Return")
check("open: never over another", os.path.isdir(projects + "/alpha 2") and sorted(os.listdir(projects)) == ["alpha", "alpha 2"], os.listdir(projects))

# into the open project, which has an unsaved edit: that is saved, the rest stays
before = tree(p)
o = app(p, EDIT + "importsong songkey:Down songkey:Return songpage:%s/unsaved.png songkey:Return msg" % tmp)
after = tree(p)
gone = [f for f in before if before[f] != after.get(f) and f != "conversion.txt"]
check("import: a new page", "Pages/02-beta.tidal" in after, o)
check("import: what was there stays, with the edit saved", gone == ["Pages/01-alpha.tidal"] and b"# pan 0.2" in after[gone[0]], gone)
check("import: the sound it had is used", sum(f.endswith("kick.pti") for f in after) == 1 and any(f.endswith("kit.pti") for f in after), sorted(after))

# the new page is the one on the screen: saving an edit there changes only it
before = after
o = app(p, "importsong songkey:Down songkey:Return " + EDIT + "ctrl+S msg")
after = tree(p)
check("import: once more", "Pages/03-beta.tidal" in after and not [f for f in before if before[f] != after.get(f)], o)
check("import: it is the page on the screen", after["Pages/03-beta.tidal"] != before["Pages/02-beta.tidal"], after["Pages/03-beta.tidal"])

# SuperDirt's synths become Tracker Synths engines, which the editor then knows
os.makedirs(tmp + "/synths")
open(tmp + "/synths/delta.tidal", "w").write('d1 $ n "0 3" # s "tb303" # ffreq 1000 # res 0.5\n\nd2 $ n "0" # s "superpiano" # muffle 0.5\n\nd3 $ n "0" # s "superfm"\n')
o = app("", "opensong songkey:Return Ctrl+Return msg", "--songs", tmp + "/synths")
d = projects + "/delta"
code = open(d + "/Pages/01-delta.tidal").read() if os.path.isdir(d) else ""
check("synths: cp303, cpiano and cx7", all(c in code for c in ('# s "cp303" # cutoff 85 # res 0.5', '# s "cpiano" # muffle 0.5', '# s "cx7"')), code + o)
check("synths: their MIDI files", os.path.isdir(d) and sorted(os.listdir(d + "/Midi")) == ["cp303.txt", "cpiano.txt", "cx7.txt"], o)
check("synths: a block plays", "m1 evaluated" in o, o)
shutil.rmtree(d)

# a song with nothing in it: the reason, and nothing written
before = after
o = app(p, "importsong songkey:End songkey:Return songpage:%s/problem.png msg" % tmp)
check("import: nothing to convert", tree(p) == before and "nothing in it could be converted" in o, o)

# an empty project, then songs marked in the order of their pages
o = app("", "newproject songtext:My%%20s/et songpage:%s/new.png songkey:Return msg songpage:%s/empty.png" % (tmp, tmp))
e = projects + "/My set"
check("empty: a project with no code", os.path.exists(e + "/project.mt") and os.listdir(e + "/Pages") == [] and "new project: My set" in o, o)
o = app("", "newproject songtext:My%20set songkey:Return")
check("empty: never over another", sorted(os.listdir(e)) == ["Pages", "instruments", "project.mt"] and "My set 2" not in os.listdir(projects), o)
o = app(e, "ctrl+S msg")
check("empty: opens, and saving it makes no page", os.listdir(e + "/Pages") == [] and "nothing changed" in o, o)
shutil.rmtree(e)
o = app("", "newproject songtext:My%%20set songkey:Return songkey:Down songkey:Space songkey:Home songkey:Down songkey:Space songpage:%s/marked.png songkey:Return %s ctrl+S msg" % (tmp, EDIT))
pages = sorted(os.listdir(e + "/Pages"))
check("empty: the songs fill it, in the order marked", pages == ["01-beta.tidal", "02-alpha.tidal"], str(pages) + o)
check("empty: page 1 is on the screen", "# pan 0.2" in open(e + "/Pages/01-beta.tidal").read(), o)
check("empty: they share their sounds", sum(f.endswith("kick.pti") for f in tree(e)) == 1, sorted(tree(e)))
shutil.rmtree(e)
o = app("", "newproject songtext:My%20set songkey:Return songkey:Escape " + "text:s%20%22kick%22 Return ".replace("%22", '"') + "ctrl+S msg importsong songkey:Return")
check("empty: code written first stays page 1", sorted(os.listdir(e + "/Pages"))[1:] == ["02-alpha.tidal"], o)
shutil.rmtree(e)
o = app("", "opensong songkey:Space songkey:Space songkey:Return")
check("open: marked songs become one project", sorted(os.listdir(projects + "/alpha 3/Pages")) == ["01-alpha.tidal", "02-beta.tidal"], o)
shutil.rmtree(projects + "/alpha 3")

# no sample folder: asked about before a project without sounds is made
o = subprocess.run(
    [APP, "--backend", "print", "--samples", tmp + "/nowhere", "--songs", songs, "--projects", projects, "--keys",
     "opensong songkey:Return songpage:%s/nosamples.png" % tmp], capture_output=True, text=True).stderr
check("open: no sample folder is said first", sorted(os.listdir(projects)) == ["alpha", "alpha 2"], o)

# no project: importing opens one instead
shutil.rmtree(projects)
app("", "importsong songkey:Return")
check("import without a project makes one", os.path.isdir(projects + "/alpha"))

# a plain .tidal file with a change is saved before the song replaces it
plain = tmp + "/live.tidal"
open(plain, "w").write('d1 $ s "bd"\n')
text = open(plain).read()
o = app(plain, "opensong songkey:Return")
check("open: an unchanged file isn't written", open(plain).read() == text, o)
o = app(plain, EDIT + "opensong songkey:Return")
check("open: with unsaved changes it asks first", open(plain).read() == text and len(os.listdir(projects)) == 2, o)
o = app(plain, EDIT + "opensong songkey:Return songkey:Return")
check("open: a changed one is saved first", open(plain).read() != text and len(os.listdir(projects)) == 3, o)
print("%s" % ("all ok" if not failed else "%d failed" % failed))
if len(sys.argv) > 2:
    for f in ("page", "report", "problem", "unsaved", "nosamples", "new", "empty", "marked"):
        shutil.copy(tmp + "/" + f + ".png", sys.argv[2])
shutil.rmtree(tmp)
sys.exit(failed > 0)
