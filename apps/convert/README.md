# tidal2tracker: Tidal songs to Tracker Cycles projects

Reads `.tidal` files written for SuperDirt, finds the samples they play in your
sample folders and writes projects for the Tracker: pages of code, `.pti`
instruments, `project.mt`. It never changes the songs or the samples.

```
make -C apps/convert
cd apps/convert/build
./tidal2tracker \
  --samples /mnt/c/tidal/samples \
  --samples "/mnt/c/Users/<you>/AppData/Local/SuperCollider/downloaded-quarks/Dirt-Samples" \
  --out /mnt/c/tidal/tracker /mnt/c/tidal/cycles
```

That makes a project per song. Copy the folders to `/Projects` on the card.

| Option | |
| :--- | :--- |
| `--into NAME` | all songs in one project: a page or more each, sharing their samples, each page with its own tempo (up to 32 pages, 384 instruments) |
| `--synth NAME=ENGINE` | which engine plays a synth: `acd chip cp303 cpiano cx7 dirt fat perc phz vap wtfm` |
| `--used-only` | only the samples the code plays, not all of a small folder |
| `--cycles N` | how many cycles are read and compared (128) |
| `--add-to PROJECT` | new pages in a project you have already. Its pages, instruments, lets and `Midi` files aren't changed; a sound that is there just the same is used again, and an edited one is left alone (the song's gets a number: `kit2`). The song and its report go in the project's `original` folder |
| `--tidal DIR` | the card's `Tidal` folder: its MIDI files are used before the ones here |
| `--new NAME` | makes a project with no code yet in `--out`, to fill with `--add-to` (no songs then) |
| `--new-name` | if the project's folder exists, a number after the name |
| `--force` | write a converted project again (only one this tool made) |

The desktop app has this built in: Ctrl+N opens a Tidal song as a new project,
Ctrl+I imports one as new pages of the open project, and Ctrl+Shift+N makes an
empty project to import into (apps/desktop). Space marks several songs; their
pages come in the order they were marked.

Several songs in one project is this tool's job: run it again with `--into`, or
add them to a project with `--add-to`.

## What it makes

- A page per song. Each `do { ... }` is a page of its own, as a scene. Several
  blocks for one `dN` stay as they are; `silence` and `hush` lines go.
- A folder used by number (`n "0 3"`, `s "bd:3"`) is one instrument with a slice
  per file, in SuperDirt's order (by name), so the numbers stay the same. More
  than 48 files: only the ones used, on slices the same `n` still finds.
- A sample that is cut up (`splice`, `slice`, `loopAt`, `begin`) or is long is
  an instrument of its own: `A-Z:8` is `a-z8`. The Tracker's `loopAt` doesn't
  know how long a sample is, so `# speed` gives that at the page's tempo:
  change it along with `setcps`.
- A Tracker track plays one note at a time, so a block whose notes overlap
  (`jux`, `off`, `superimpose`, `stack`, chords) gets `# voices 2` or `3`. One
  with `cut` doesn't, and neither do a loop's slices running into each other.
- Silence at the start and end of each sample goes (60 dB under its peak), in
  one-shots and in every slice; pauses inside it stay. A sample that the code
  cuts up or loops (`loopAt`, `splice`, `slice`, `begin`...) keeps its
  full length, as its timing depends on it.
- Synths become MIDI blocks (`m1` to `m8`) for the Tracker Synths engines, which
  run on a Mini or Tracker+. The project has the engines' MIDI files.
  - `tb303` is CP303, with the same controls and values; only `ffreq` becomes
    `cutoff`, 0 to 127. A note carries 8 controls: of a longer list, the ones
    that never change are for the patch, and `conversion.txt` has their values.
  - `superpiano` is CPiano, with the same controls.
  - `superfm` is CX7. Its sound (`amp`, `ratio`, `mod`, `eg`...) is a patch:
    Tracker Synths' `cx7_banks.html` makes one from those settings.
  - The others get the nearest engine (`--synth` changes it), and their sound
    is the patch set there.
  - CP303, CPiano and CX7 aren't among the module's first eight engines: put them
    on a synth there. CX7 and CHIP share channel 9 until you move one.
- What the Tracker has no control for (`squiz`, `orbit`...) goes.
- `conversion.txt` lists all of that, and the code that couldn't be converted,
  with its line. `original/` keeps the song.

## The check

The original and the converted code are both played by our engine; the converted
notes go through the Tracker's own mapper to the new instruments. Every note
must play the same file, from the same point, at the same pitch and time.
Differences are marked in `conversion.txt`. It doesn't compare effects or loudness,
and random choices (`?`, `|`, `degradeBy`) are the Tracker's, not GHCi's.

`make test` does this with made-up songs and samples.
