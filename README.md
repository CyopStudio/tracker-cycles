# Tracker Cycles

**TidalCycles-style live coding on the Original Polyend Tracker.**

Tracker Cycles turns the Original Polyend Tracker into a standalone live-coding instrument. You write patterns in real Tidal syntax (`d1 $ every 4 (fast 2) $ s "bd*2 [~ sd]" # gain 0.9`), edit them with the pads, jog wheel and buttons, and the Tracker's own sample engine and effects play them. You don't need a computer, SuperCollider or GHC.

It is a fork of [Polyend Tracker Community Edition (CE)](https://github.com/polyend/tracker-ce). The step sequencer, pattern editor and song mode have been replaced by a Tidal pattern engine and a structured code editor. The sample engine, instruments, sample loader and editor, mixer, effects and MIDI are the Tracker's own.

* **Hardware:** Original Polyend Tracker (MK66) only. Tracker+ and Tracker Mini are not supported.
* **Version:** 1.2.0. See [`CHANGELOG.md`](CHANGELOG.md).
* Tracker Cycles is inspired by [TidalCycles](https://tidalcycles.org). It is an independent implementation and is not affiliated with the TidalCycles project or with Polyend.

---

## Disclaimer

Tracker Cycles is provided **"AS IS"**, without warranty of any kind (see [`LICENSE`](LICENSE)). Neither Polyend nor the TidalCycles project supports it. Custom firmware is used at your own risk, and hardware problems caused by it are not covered by Polyend's warranty (Polyend offers out-of-warranty repairs). The Tracker's bootloader is separate from the firmware, so you can always flash a known-good firmware again (see [Recovery](#recovery)).

Back up your SD card before flashing. Tracker Cycles has no patterns or songs: it opens a project's instruments, samples and settings, and adds its code (see [Projects](#projects-and-the-sd-card)).

---

## Install

1. Download `PolyendTracker_Cycles_<version>.ptf` from [Releases](../../releases).
2. Copy it to the `/Firmware/` folder on the Tracker's microSD card.
3. On the Tracker: **Config → Firmware → Firmware update**, select the file and confirm.
4. After the reboot, **Config → Firmware** shows `tracker-cycles 1.2.0`.

### Recovery

If a firmware build ever fails to boot:

1. Put a known-good `.ptf` (Tracker Cycles, CE or Polyend's) alone in `/Firmware/` on the card.
2. Insert the card and power on the Tracker.
3. With a paperclip, press the recessed **Reset / bootloader** pinhole on the bottom of the unit. The bootloader flashes the `.ptf` from `/Firmware/`.

`.ptf` file names must start with `PolyendTrac` and be at most 31 characters long, or the updater won't list them.

---

## Quick start

The screen shows your code: a `setcps` line and blocks: `d1` to `d8` and `m1` to `m8`.

* **d1–d8** play the 8 sample tracks (the project's instruments, chosen by name with `s`).
* **m1–m8** send MIDI: m1 on channel 1 through m8 on channel 8. `# s "td3"` plays a device described in `/Tidal/Midi/` on its own channel ([`docs/tidal_midi_identities.md`](docs/tidal_midi_identities.md)), and `# midichan` overrides both. `velocity 1` (the default) is MIDI velocity 127. A pattern with MIDI controls but no `n` / `note` (`ccv "0 64 127" # ccn 74`) sends only those messages, no notes.

1. **Shift + pad 1** goes to `d1`. On an empty slot, press **Instrument** to start a block with `s "<first instrument>"`, or **Note** for `n "0"`.
2. Move with the **arrows**. The editor starts in **cursor mode**: **Left / Right** go token by token, **Up / Down** line by line and on to the blocks around. **Rec** switches to tree mode, where Left / Right step through the code tree and Up / Down go to the parent / first child.
3. Turn the **jog wheel** to change the value under the cursor (numbers, notes, sample names, functions). **Shift + jog** takes bigger steps; on a sample it changes the file index (`bd` → `bd:1` …).
4. In a `"..."` sequence the **pads** enter values (notes on the keyboard layout, or the 48 instruments of the page's bank in an `s` pattern). Holding pads together enters a chord.
5. Press **Play** to evaluate the block. It flashes, and its `dN` turns green.
6. Hold **Pattern** and press pad 1-8 to mute / unmute d1-d8, the pad below it to silence it (Play starts it again); Pattern + pad 12 unmutes all. **Shift + Pattern** alone is `hush`.

### Main controls

| Control | Action |
| :--- | :--- |
| Play | evaluate the block (Shift: silence it) |
| Pattern (held) + pads | a row each: pads 1-8 mute / unmute d1-d8 (Shift: solo), 13-20 silence d1-d8, 25-32 mute m1-m8, 37-44 silence m1-m8; pad 12: unmute all; Shift + Pattern alone: `hush` |
| Pattern (held) + Screen 1–8 | the pages of code ([`docs/tidal_pages.md`](docs/tidal_pages.md)) |
| Perform | Moves: the pads change what plays ([`docs/tidal_perform.md`](docs/tidal_perform.md)); again: Time, hold a part of the bar ([`docs/tidal_time.md`](docs/tidal_time.md)) |
| Shift + pad N | go to dN; the same pad twice in a row: a new dN block |
| Shift + ↑ / ↓ | previous / next block |
| Screen 1 / 2 | menus: functions (`$`), controls (`#`) |
| Screen 3–6 | `[ ]`, `< >`, `{ }%4`, `( )` euclid at once around the step / selection / number (at a gap: a new `[~]` … for the pads) |
| Screen 7 / 8 | `\|` random choice menu; operators: on a control (`# gain 1`) the operators that can replace its `#`, elsewhere add one |
| Rec | cursor mode / tree mode |
| Shift + Screen 1–4 | inside `"..."`: the step `*2` (faster), `/2` (slower), `!2` (repeated), `@2` (longer); again: one more; the jog changes the number |
| Shift + Screen 5 | `,`: another layer: a chord on a step (`[x, x]`), a new layer in a group (`{a b, c}`: a polyrhythm) |
| Shift + Screen 6 | `""`: a number as a pattern (`n 0` → `n "0"`) |
| Shift + Screen 7 | on a step `?` (maybe: `x?0.5`), at a gap between two numbers `..` (`0 .. 7`), elsewhere `\n` (a line break) |
| Shift + Screen 8 | Ctrl+Z (undo) |
| Note / Instrument | jump to the block's `n` / `s` pattern (Shift + Note: chord names) |
| Instrument (held) + Screen 1–8 | the page's bank of instruments, A to H ([`docs/tidal_instruments.md`](docs/tidal_instruments.md)) |
| Shift + FX2 / Shift + FX1 | the lets page / put a let into the block ([`docs/tidal_lets.md`](docs/tidal_lets.md)) |
| FX1 / FX2 | functions (`$`) / effects (the sound `#` controls) |
| Song | Launch: start blocks from any page ([`docs/tidal_launch.md`](docs/tidal_launch.md)); held: launch menu (`dN $`, `jumpMod`, `jumpIn`); Shift + Song: tempo (`setcps`) |
| Copy / Shift + Copy | copy / paste (at a block's top: duplicate the block) |
| Delete / Shift + Delete | delete the token (inside `"..."`: a step becomes `~`; on a function, `$` or `#`: unwrap) / the token to the left (tree mode: unwrap) |
| Insert / Shift + Insert | on a function's name: a `$` function in front; elsewhere a `#` control behind; inside `"..."`: a copy of the step / the block's top |
| Shift + Config | edit the block's comment |
| Shift + File | save the code to the project |
| Shift + Master | status (tempo, audio load, voices, errors) |

The full control reference is in [`tidal/README.md`](tidal/README.md).

**Example project:** coming soon in [`docs/ExampleProject/`](docs/ExampleProject/): a complete project (instruments and code) to unzip onto the card.

---

## What it plays

Tracker Cycles evaluates real Tidal syntax: function application, `$`, `.`, operators and sections, mini-notation strings, lists and pairs. It supports about 140 functions and operators. Each one is type-checked like GHC would, and checked against event lists captured from Tidal 1.10.3. The full list is in [`docs/tidal_code_tree.md`](docs/tidal_code_tree.md) (section 7). Highlights:

* **Time:** `fast` `slow` `hurry` `rev` `iter` `iter'` `ply` `linger` `segment` `every` `every'` `foldEvery` `whenmod` `repeatCycles` `qtrigger` `trigger` `inside` `outside` `within` `within'` `zoom` `compress` `trunc` `fastGap` `swingBy` `press` `rot` `<~` `~>`
* **Structure:** `struct` `mask` `euclid` (and `Inv` / `Full` / `Off`) `sew` `stitch` `while` `wedge` `bite` `squeeze` `select` `run` `scan` `range` `rangex` `quantise` `fix` `unfix` `contrast` `append` `fastAppend` `const`
* **Samples:** `slice` `randslice` `splice` `chew` `loopAt`, sample folders with `s "bd:3"`
* **Random:** `degradeBy` `sometimesBy` (and friends) `someCyclesBy` `shuffle` `scramble` `rand` `irand` `brand` `brandBy` `perlin` `choose` `wchoose` `randcat` `wrandcat`
* **Layering:** `superimpose` `off` `jux` `juxBy` `stut` `stutter` `echo` `echoWith` `ghost` `chunk` `chunk'` `plyWith` `layer` `pickF` `selectF`
* **Harmony:** `scale` `toScale` `arp` `rolled` `rolledBy`, chord names (`"c'maj e'min7"`)
* **Signals:** `sine` `cosine` `saw` `isaw` `tri` `square` `envL` `envLR` `envEq` `envEqR`
* **Controls:** `s` `n` `note` `gain` `pan` `cutoff` `resonance` `hpf` `bandf` `delay` `room` `crush` `shape` `begin` `end` `speed` `legato` `attack` `release` `cut` `djf` `size` `delaytime` `delayfeedback` and more, plus the MIDI controls on m1–m8 (`ccn` / `ccv`, `midibend`, `progNum`, `miditouch`)
* **Operators:** `#` and the `|+|` `|-|` `|*|` `|/|` `|%|` `|**|` `|<|` `|>|` families, `+ - * /`

### Differences from TidalCycles

* **Sound:** the Tracker's sample engine replaces SuperDirt.
  * There are no SuperCollider synths (`superpiano` and so on).
  * Playback rate (`speed`, `loopAt`) is approximated through tuning.
  * The reverb and delay are global: `size`, `delaytime` and `delayfeedback` set them for everything (the last note wins). `coarse` isn't available (use `crush`).
  * `chop` and `striate` are not available on the device yet: the editor accepts them, but evaluating refuses them.
* **Voices:** each track plays one note at a time unless you ask for more with `# voices 2` or `# voices 3` (Tracker Cycles' own control). The editor adds it for you when an edit brings in overlapping notes: `jux`, `superimpose`, `off` (2), `stut` / `echo` / `stutter` / `echoWith` (their count), `ghost`, `rolled`, chords (3), `stack` / `layer` / `"[a, b]"` (one per layer). In total at most 16 notes sound, fewer when the CPU is busy.
* **Samples:** `s` picks one of the project's instruments by name (eight banks of 48). Sample folders (below) bring back Tidal's `s "bd:3"` folder lookup.
* **Language:** `let` names patterns and control chains at the top level only. There are no lambdas, user-defined functions or type annotations. Tuples are pairs only. `echoWith` and `plyWith` are limited to 8 layers.
* **Random values:** they follow Tidal's probabilities but differ from Tidal's actual values.

---

## Projects and the SD card

```
/Projects/<Name>/            a Tracker project (instruments, samples, settings)
/Projects/<Name>/Pages/      the project's code, a .tidal file per page
/Projects/<Name>/lets.tidal  its lets
/Tidal/                      your MIDI devices (Midi/), Templates.txt and Moves.txt, for every project
/Workspace/project.tidal     the working copy (saved ~2 s after every edit)
/Firmware/                   firmware files (.ptf)
/System/                     fonts, themes, hints and Sample Editor effects (from the download)
```

* **File → Save / Save As** saves the instruments, samples and code. **Shift + File** saves only the code.
* Opening a project loads its code. A new project starts with an empty editor.
* Stock projects open with their instruments and samples. Their patterns and songs are not loaded or changed: the files stay in the project folder, so the stock firmware can still open the project.

### Sample folders

Copy your sample folders anywhere on the card, for example `/Samples/bd/` and `/Samples/hh/` with WAV files inside. The Sample Loader builds one instrument from the files you select:

1. Open the **Sample Loader**, open the folder in the list on the left, and choose the instrument slot on the right.
2. Back on the left, press **Select** on each file you want. Small numbers show the order; **Unselect** on a marked file removes it and the later numbers move up. Holding **Shift** while moving selects a run of files, and **Clear selection** clears them all.
   Marked files stay marked when you open another folder, so you can pick from several. A `*` shows the folders with marked files inside.
3. With two or more files selected, **Import** becomes **Beat Slice**. Press it.

* The files are joined in the order of their numbers into one Beat Slice instrument named after the folder of the first file, so `s "bd:3"` (or `s "bd" # n 3`) plays the fourth file, as in SuperDirt. Up to 48 files.
* WAV files of any common format (8–32 bit PCM or 32-bit float, mono or stereo, 8 kHz and up) are converted to 16-bit 44.1 kHz. Files that can't be used are skipped, and a message says how many.
* Large folders take a few seconds, so build instruments before a performance rather than during one.
* Sample memory is about 7.5 MB (around 89 seconds of mono audio), shared with the project's other instruments.
* Sample names come from file names (lower case, other characters become `_`, at most 15 characters). A name needs at least one letter: `808 5.wav` won't work in a pattern, `808 kick 5.wav` does.

The [Dirt-Samples](https://github.com/tidalcycles/Dirt-Samples) set used by SuperDirt has no clear licence. You can copy folders from it onto your own card, but they are not distributed with Tracker Cycles. For shareable sounds, see [Clean-Samples](https://github.com/tidalcycles/Clean-Samples) and its sound packs, which give licence information for each pack.

---

## The desktop app

The same editor on a PC. **Windows:** a folder to unzip and run, with nothing to install ([how to start it, and how to set up SuperCollider for sound](apps/desktop/windows/README.txt)); `make -C apps/desktop windows` builds it (`g++-mingw-w64-x86-64`), and the *Build the Windows desktop app* workflow does for every pull request. **Linux:** `apps/desktop/run.sh` builds and opens it (SDL2 needed). It types code freely, opens Tracker projects, plays through SuperDirt, converts Tidal songs ([`apps/convert/README.md`](apps/convert/README.md)), and shows a connected Tracker's code on a projector or sends it to visuals ([`docs/tidal_mirror.md`](docs/tidal_mirror.md)).

---

## Sample Editor effects (optional)

Add-on effects for the Tracker's **Sample Editor**, inherited from Polyend Tracker CE, come with the SD card content (up to 1.0.1: `PolyendTracker_Cycles_Effects.zip`, for `/Effects`). They have nothing to do with Tidal; they process or create the samples your instruments play. They live in `/System/Effects/*.ptfx`. The Sample Editor lists them after its built-in effects, and an effect from any other folder can be opened with its file browser.

| Plugin | What it does | On the Original Tracker |
| :--- | :--- | :--- |
| `multimode_filter` | low-pass, band-pass, high-pass, notch or peak filter, with drive | ✓ |
| `stereo_delay` | delay with feedback, dry / wet mix and a ring-out tail | ✓ (on mono samples) |
| `transient_shaper` | boosts or cuts a sound's attack and sustain | ✓ |
| `add_silence` | adds 10 ms – 5 s of silence at the start or end | ✓ |
| `analog_kick_gen` | generates an analog-style kick drum (pitch, decay, click) | ✓ |
| `chiptune_gen` | generates chiptune drums and tones (kick, snare, hi-hat, pulse, triangle, noise), with arpeggios | ✓ |
| `haas` | stereo widening (delays one channel) | — Tracker+ / Mini only: the Original Tracker doesn't list it |
| `stereo_to_mono` | turns a stereo sample into mono | — the Original Tracker's samples are always mono |

Writing your own: [`docs/modular_effects_system.md`](docs/modular_effects_system.md) (CE's `.ptfx` SDK).

---

## Building from source

Requirements: GNU Arm Embedded Toolchain 10.3-2021.10 (`arm-none-eabi-gcc`), `make` and `python3`. See [`CLAUDE.md`](CLAUDE.md) for the developer notes.

```bash
make original              # -> build/PolyendTracker_Cycles_1.2.0.ptf
make -C tidal test         # host tests: engine, editor, golden cases from Tidal
make -C tidal smoke        # editor sessions in the desktop prototype
tidal/run_proto.sh         # the desktop prototype (needs GHC + Tidal + SuperDirt for sound)
```

* `tidal/`: the portable engine, editor and tests (host build).
* `core/tidal/`: the firmware glue.
* `docs/tidal_*.md`: the design documents.

---

## Credits & License

Tracker Cycles has two licences:

* **The Tidal parts are GPL-3.0-or-later**, with an extra permission to combine them with Polyend Tracker CE (see [`tidal/LICENSE`](tidal/LICENSE) and [`tidal/COPYING`](tidal/COPYING)). That covers everything written for Tracker Cycles: the pattern engine, the editor, the prototype and tests (`tidal/`), the firmware glue (`core/tidal/`), the editor's screen (`core/interface/tidalEditor/`) and `core/AudioEngine/mtAudioTidal.cpp`. Each of those files says so in its header.
* **Everything inherited from CE keeps CE's licence:** [Polyend Tracker Community Edition](https://github.com/polyend/tracker-ce) by Polyend and contributors, **MIT License with a Wholesale Commercial Clone Restriction** (see [`LICENSE`](LICENSE)). This includes the changes Tracker Cycles made inside CE's own files.
* The compiled firmware combines both. Anyone sharing it must also make the source available, as the GitHub releases do, and nobody may sell it (CE's licence).
* **Inspiration:** [TidalCycles](https://tidalcycles.org) by Alex McLean and contributors. Tracker Cycles implements Tidal's documented behaviour independently and checks it against Tidal's output. No TidalCycles (GPL) or Strudel (AGPL) source code is used.
* **Third-party components:** see [`NOTICE.md`](NOTICE.md).
