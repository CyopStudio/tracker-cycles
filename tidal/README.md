# tidal/ — Tracker Cycles host code

Plan steps 0–1 (see `../CLAUDE.md` and `../docs/tidal_code_tree.md`).

| Directory | What | Runs on |
| :--- | :--- | :--- |
| `core/` | Code tree, function library, parser, renderer, type checker, and the query engine (`engine.*`, `qtime.h`: tree -> events, 32-bit rational time). The scheduler (`scheduler.*`, docs/tidal_scheduler.md): queries ahead into per-slot rings that an audio-interrupt tick() plays. No heap, fixed pools. Will be shared with the firmware. | host + MK66 |
| `editor/` | The editor model (plan 4d, docs/tidal_device_editor.md): cursor, menus, edits, undo, keyboard screen; no heap (fixed strings / vectors in `fixed.h`), in-place edits with checkpoints, output through `EditorOutput`. The caller provides the Program, Checkpoint and undo arena. Sources: `editor.cpp` (core: actions, undo, the edit machinery, evaluate, highlights), `editor_menus.cpp`, `editor_edits.cpp` (delete / unwrap / gaps / copy / paste), `editor_wrap.cpp` (structure keys, `$` / `#` wraps), `editor_pads.cpp`, `editor_nav.cpp` (tree mode), `editor_jog.cpp`, `editor_keyboard.cpp`, `cursor.cpp` (cursor mode); helpers they share are declared in `editor_impl.h` (namespace `tc::ed`). `controls.*`: the Tracker control -> editor mapping (`controlCommand()`, `press()`), shared with the device. `layout.*`: the code area as styled lines, drawn by the prototype view and the device's FT812 view. | host + MK66 |
| `proto/` | Editor prototype (step 1): 800×480 view drawn with the firmware's own fonts, backends (print / GHCi / our engine) behind `BackendOutput` (`output.*`: Tidal statements, Save, highlight mapping), optional SDL window. | host |
| `tests/` | Core tests (`test_core.cpp`) and scripted editor sessions (`proto/*.keys`). | host |
| `golden/` | Golden cases captured from real Tidal (see below). | host |

## Build

```bash
cd tidal
make            # core, tests, headless prototype
make test       # core checks
make smoke      # scripted editor sessions
make arm        # cross-compile core + editor for the Cortex-M4 and print sizes
make golden     # recapture golden events from real Tidal (needs GHCi)
make bench      # engine: events, arena peak and time per query, heavy patterns
```

### Golden tests

`golden/cases.txt` lists patterns (`name cycles code`, code is what follows
`d1 $`). `make golden` runs `golden/capture.py`, which queries each one in
real Tidal 1.10.3 (`queryArc` over cycles 0..N) and writes
`golden/expected.txt`: exact rational times (whole and part) and every
control value with its Tidal type. It also writes `golden/types.txt`, the
GHCi `:t` of every library entry. Both are committed; rerun after editing
`cases.txt`.

`make test` checks every case parses, type-checks and renders stably here,
that `expected.txt` matches `cases.txt`, that all times fit 32-bit
rationals, and runs the query engine on every case: its events must match
the captured ones (exact times, exact strings, numbers within 1e-9).
Cases listed in `golden/engine_pass.txt` must keep matching (a ratchet);
`run_tests` names cases that newly match so you can add them.
`GOLDEN_VERBOSE= ./build/run_tests` shows why each other case differs
(`GOLDEN_VERBOSE=stut` limits it to names containing "stut").

Engine status: all 127 cases pass: 113 match Tidal's events exactly, and
the 14 random ones (`?`, `|`, `degradeBy`, `sometimes`..., `rand`,
`irand`) pass the property checks in `golden/random.txt`. Our random
numbers are deterministic like Tidal's (a hash of exact time and a seed)
but not Tidal's values: its generator is only defined in GPL source
(CLAUDE.md "Licensing"). So random cases check behaviour instead: events
are a subset of a reference pattern, counts, the share of events `f` was
applied to, value ranges.

Engine on the MK66 (`make arm`, `make bench`): events are 212 B, the
arena holds 1024 (212 KB, meant for SDRAM: `TC_ENGINE_ARENA_ATTR`), the
engine is ~34 KB of code at -Os (default on ARM; `-DTC_ENGINE_O2` for
-O2, ~67 KB). Values are float or exact rationals, never double. A query
that needs more than the arena fails with "too many events in one query";
the scheduler should then query a shorter window.

Things the captures show the engine must do:
- Control aliases: `hpf` arrives as `hcutoff`.
- Fragments: `|+`, `+|` etc. split events into parts sharing one whole
  (`op_plus_left`); match them, or compare onsets only.
- Floats: compare values with a tolerance (`0.5000000000000001`).
- Signals with no structure (`pan sine` alone) give events without a whole.

Quickest way to open the window (rebuilds first if anything changed):

```bash
tidal/run_proto.sh                     # opens tidal/work.tidal (yours, not in git)
tidal/run_proto.sh my.tidal --backend ghci --boot proto/boot.ghci
make -C tidal run                      # same as the first line
tidal/run_proto.sh --install-shortcut  # "Tracker Cycles" shortcut; on WSL2 on
                                       # the Windows Desktop + Start menu
```

`work.tidal` starts as a copy of `proto/example.tidal`; Ctrl+S saves it.
When started from the shortcut, output goes to `build-sdl/launch.log`.

Building by hand (needs SDL2; one-time `sudo apt install libsdl2-dev`):

```bash
make proto SDL=1 BUILD=build-sdl
./build-sdl/tidal_proto --window proto/example.tidal
```

`BUILD=build-sdl` keeps the SDL build apart from the headless one.

## Run

```bash
# headless: run editor actions, print what would be sent, save a screenshot
./build/tidal_proto proto/example.tidal \
    --keys "down right right right wrap menu:5 ok eval print" --shot /tmp/shot.png

# with real Tidal: needs GHC + Tidal 1.10.3 (docs/host_setup.md) and SuperDirt
./build-sdl/tidal_proto --window --backend ghci --boot proto/boot.ghci my.tidal

# with our engine + scheduler (step 3): OSC straight to SuperDirt, no GHC
./build-sdl/tidal_proto --window --backend engine --osc 127.0.0.1:57120 my.tidal
```

Edit `oAddress` in `proto/boot.ghci` to point at SuperDirt (see
`docs/host_setup.md` section 4). `--backend print` (default) just prints
statements; `--backend none` sends nothing. `--send STMT` (repeatable)
sends a statement at startup, e.g. for scripted runs.

`--backend engine` (host/engine_backend.cpp) runs the scheduler like the
device: a main-loop thread calls `update()`, an audio thread calls
`tick()` every 128 samples (44117.647 Hz) and sends each due event as a
`/dirt/play` bundle at its exact time + `--latency` (default 0.1 s, as
boot.ghci). `dN $` starts at the next cycle (spec 2.1; Tidal starts
mid-cycle).

`golden/osc_compare.py` checks it against real Tidal: it runs GHCi (with
`streamResetCycles`) and `tidal_proto --backend engine` on the same
statements, captures both OSC streams on local UDP ports (no SuperDirt
needed) and compares every message per slot and cycle (keys, types,
values) plus timing jitter (bundle time - nudge - cycle / cps). Default
statements cover 6 slots; `--stmts FILE` for others, `--keep DIR` saves
both captures. Random functions differ by design (own randomness).

## Controls (window)

The window shows a **mock Original Tracker panel** around the 800×480
screen: 8 screen buttons, the 25 function buttons, jog wheel and 48 pads.
Each control shows its name, what it does right now, and the keyboard key
that reaches it (purple `S:` = with Shift). Click a control to press it;
click Shift to latch it for the next press. The bottom line shows the last
input, e.g. `key r -> Screen 1 [interfaceButton0] -> Replace`.
`--no-panel` gives the bare screen.

Every key goes through a Tracker control (`editor/controls.cpp`, the mapping
the device editor will use), so the keyboard can't do anything the
hardware can't.

**Two modes (UI v3 D):** cursor mode (at start) and tree mode; **Rec**
switches (key `m`). The table below is the tree mode. Cursor mode differs
only in these keys, the rest (jog, pads, menus, Screen keys) is the same:

| Cursor mode | |
| :--- | :--- |
| ← → | previous / next token in text order (names, numbers, a string's quotes, its steps and the gaps between them, brackets, `*2` …, `$` / `#` / operators and a bar before each of them; the block's own `$` after `dN`; the `dN` top); stays in the block. On a bracket or quote only it is the cursor, its partner is marked. On the bar before `$` / `#`: Insert adds a `$` function / `#` control right there, Delete unwraps the symbol |
| ↑ ↓ | the token at the same column on the line above / below, as the screen shows it (line breaks and wrapped lines); past the first / last line: the block above (its last line) / below (its first line) |
| Delete | the token under the cursor: a step becomes `~` (a `~` goes); a function's name: unwrap it (a control behind an operator, `# gain 1`, goes with its operator); `$` / `#` / an operator: unwrap; `[` / `<` / `{`: the brackets go, the steps stay; `*` / `?` / `(`: unwrap; an argument: what it belongs to is unwrapped (never a `??`); the `dN` top: the block |
| Shift + Delete | Backspace: the same for the token to the left (in a gap: the step before it); never the `dN` top; with a selection: removes it, as Delete |
| Insert | on a function's name, or on the block's `$` (the stop between `dN` and the pattern): the `$` modifiers menu (FX1) around it (Screen 1 too); inside `"..."`: a copy of the step after it (at a gap: of the step before); at the `dN` top: a new block (slot pad); elsewhere: the `#` FX menu (FX2) at the end of the operator chain |

The prototype starts in cursor mode; `--mode tree` starts in tree mode
(the smoke sessions do, unless their `.args` say `--mode cursor`).

| Tracker control | Editing | In a menu | Key |
| :--- | :--- | :--- | :--- |
| ← → | previous / next sibling; on a leaf, or with no sibling on that side: on to the previous / next leaf of the text (into and out of subtrees and `"..."`, whose first / last gap is a stop; within the block); inside `"..."`: step, gap, step, gap … (the gap is a thin bar: pads insert steps there and stay in the gap, Screen 3–7 insert a bracket / alternation / polymeter / Euclid / choice, Delete removes the step before it, ↑ leaves it); inside a Haskell list (`stack [a, b]`, `cat`, `fastcat`, `slowcat`): element, gap, element … (Insert puts a copy of the element before the gap there, Shift+Copy pastes the clipboard there, Shift+Screen 1 opens the Replace list as an "insert" menu, Delete removes the element before the gap (a list keeps one); the new element is selected) | previous / next item | ← → |
| ↑ ↓ | parent / first child; at a block's top (`dN $`) or on an empty placeholder: previous / next block | previous / next item | ↑ ↓ |
| Shift + ↑ ↓ | previous / next block (its top; setcps above the first) | | Shift + ↑ ↓ |
| ← → at a block's first / last item | on into the block above / below (the leaf walk crosses blocks) | | ← → |
| → at a block's top | into the block's expression | | → |
| Jog wheel | change value (number, note, sample, function) | move | wheel, `+` `-`, PgUp/PgDn |
| Shift + jog | bigger step (×10, octave, sample `:n`) | ±8 items | Shift + wheel |
| Shift + Screen 1–4 | step marks inside `"..."` (on a step, or the step before a gap): `*2`, `/2`, `!2`, `@2`; pressed again on such a step `*` `/` `!` count one more, `@` goes to its number; the cursor on the number for the jog (RC19 notes; `qgain` … `qshape` keep the old quick controls as actions) | | F1–F4 |
| Shift + Screen 5 | `,` another layer: in `[ ]` / `< >` / `{ }` a new layer with a copy of the step (`{ }%n` loses its `%n`: a polyrhythm), on a plain step a chord `[x, x]`; `# voices` follows | | F5 |
| Shift + Screen 6 | `""`: a plain number becomes a pattern (`n 0` → `n "0"`, `fast 2` → `fast "2"`); the cursor on its step | | F6 |
| Shift + Screen 7 | by context (its label shows which): on a step `?` (`x?0.5`, the cursor on the chance), at a gap between two numbers `..` (`0 7` → `0 .. 7`), elsewhere `\n`: a line break before the argument at the cursor, or before the operator / `$` it belongs to (again: removed; kept in the file, statements for GHCi stay on one line) | | F7 |
| Shift + Screen 8 | Ctrl+Z (undo) | | F8 / `z` |
| Screen 1 `$` | menu: functions applied with `$` (`fast 2 $ …`, `every 4 rev $ …`); from inside `"..."` on the enclosing pattern | | |
| Screen 2 `#` | menu: `# control` (all); from inside a control (its name, value or `"..."`) the new one goes straight after it, so at a block's end it is appended | | |
| Screen 3–6 | at once, no menu (RC19 notes): the step / selection / the quotes' sequence / a plain number becomes `[x]`, `<x>`, `{x}%4`, `x(3,8)` (the cursor inside, on the euclid's 3); at a gap a new `[~]`, `<~>`, `{~}%4`, `~(3,8)` with the cursor on its `~`, so pads enter into it | | |
| Screen 7 `\|` inside `"..."` | menu: `[x \| ~]` …, at a gap `[a \| b]` / `a \| b \| c`, a selection `[a \| b \| c]` at once | | |
| Screen 8 `\|+` | operators: on an operator's symbol or its right side (the control Screen 2 just added) every operator that fits in its place (`# gain 1` → `\|* gain 1`); elsewhere the menu that adds an operator with a control (on a number pattern also in front: `"0,7,10" +\| x`) | | |
| Screen 8 | | OK | Enter / F8 |
| Pattern (held) + pad N | mute / unmute dN (keeps its timing, Tidal's `mute`); several pads in one hold are fine | OK | hold Space + digit |
| Shift + Pattern + pad N | solo dN (everything else muted); again = unmute all | | |
| Pattern + pad 12 (top right, lit while a slot is muted) | unmute all (Pattern alone does nothing) | | `hw:pattern+pad12` |
| Pattern held: Screen 1-8 | the pages (soft keys show their names; `[name]` = the page shown, `*` = something of it plays): switch to it; after the last page `+ page` adds one; more than 7 pages: Screen 1 / 8 scroll. The code view shows the pages as tabs (green: playing) | | `hw:pattern+s2` |
| Pattern + Shift+Config / Shift+Delete | rename the page (keyboard screen) / delete the page (only with no blocks; later pages move up) | | `hw:pattern+shift+config` |
| Shift + Pattern alone | hush | | `h` |
| Delete while Pattern is held | cancel (releasing Pattern then does nothing) | | |
| Insert | copy step / element, or add a `# control`; at a block's top: arm a new block (the next slot pad N gives the empty placeholder for dN above the current block, as Delete leaves; Note / Instrument / Screen 1-8 start it, Up / Down leave it) | | `i` |
| Shift + Insert (Home) | jump to the block's top (`dN $` / `jumpMod N k $`) | | Home |
| Delete | inside `"..."`: a step becomes `~` (timing stays), a `~` is removed, elsewhere: delete (operand, or leave a `??` hole); all of a block's code: the block goes (an empty placeholder in its place) | | `x` / Del |
| Shift + Delete (Backspace) | unwrap (same as Screen 3); with a selection: removes it, as Delete | | |
| Copy | copy the selection; on an operator (its symbol, or the bar before it in cursor mode) the operator with its right side (`# gain 0.9`); at a block's top: duplicate the block below it | | Ctrl+C |
| Shift + Copy (Paste) | replace the selection with the copy; a step can be pasted as a pattern (`"bd"`); works on an empty slot. A copied `# gain 0.9`: on an operator it replaces that one (symbol and right side), elsewhere it goes on the end of the block | | Ctrl+V |
| Note | jump to the block's `n` / `note` pattern, first step (adds `# n "0"` if there is none): pads then enter notes | | `n` |
| Shift + Note | chord menu on the note at the cursor (in a gap: the step before it): `e'maj`, `e'min`, `'maj7`, `'dom7`, `'min7`, `'dim`, `'dim7`, `'aug`, `'sus2`, `'sus4`, `'six`, `'five`, root as a note name (Tidal: c5 = 0); on a chord also "single note"; not on a range's end. Adds `# voices 3` to a sample block without `voices` | | |
| Pads held together | a chord: a pad entered while another entry pad is still held turns the step before the gap into a stack, `"[0,4,7]"` / `"[bd,sd]"` (up to 8); the first chord on a sample block without `voices` adds `# voices 3` (MIDI blocks play chords anyway). Not on a range or group the entry just ended | | Ctrl+click pads, then a plain click on the last |
| Instrument (held) | the banks (1.2, docs/tidal_instruments.md): Screen 1-8 = bank A-H for this page, a pad = that slot's sound into the code (the page keeps its bank). What is in the next row happens on release, if nothing was picked | | `hw:instr+s2`, `hw:instr+s2+pad3` |
| Instrument | jump to the block's `s` / `sound` pattern, first step (adds `# s "bd"` if there is none): pads then pick instruments (MIDI blocks: the MIDI identities: /Tidal/Midi + the project's Midi folder; a drum machine's block: its first `drum` pattern, pads = its sounds). On a sample name in an `s` / `drum` pattern: the sample menu (pick another, one entry for each; its slices `:n`: Shift + jog; in a `drum` pattern also "+ drum voice (stack)": `drum "bd"` becomes `stack [drum "bd",` / `drum "sn"]`, one voice per line, or the stack gets one more) | | `s` |
| Shift + Instrument | the block's next `s` / `sound` / `drum` pattern (a stack's voices in turn, then the `s` pattern, then round); on an empty slot: the block templates (Templates.txt, `--templates FILE`) | | |
| FX1 | functions menu: time, structure, randomness, layering, sample cutting (`fast`, `every`, `jux`, `chop` …) applied with `$` | | `f` |
| FX2 | effects menu (sound controls): `# cutoff`, `# room`, `# delay`, `# crush`, `# shape`, `# pan`, `# gain`, envelopes; from inside `"..."` on the enclosing pattern; from inside a control, straight after it (as Screen 2) | | `c` |
| Shift + FX1 | the lets that fit at the cursor (a let's name in place of a value, or `# name` after the control there / at the block's end) | | `hw:shift+fx1` |
| Shift + FX2 | the lets page and back: the code view lists only the `let`s (no setcps line), edited with the same keys; Insert on a let's top: a new let below it (named `let0`, `let1` …); on an empty let `""` / `[ ]` / `< >` / `{ }` / Note / Instrument start a bare mini-notation let that pads fill in (usable by `n`, `note` and `s` alike); Play checks the let and re-evaluates every playing block that uses it; Delete on a let's top only when nothing uses it; a slot pad goes back to the code | | `hw:shift+fx2` |
| Play | evaluate current block (RC14: Play and Pattern swapped) | OK | `e` |
| Shift + Play | silence the current dN (`dN silence`; the code stays, Play plays it again) | | |
| Shift + Master | device: the status view (cps, audio load, voices, stack, each block's state; also written to `/tidal_status.txt`) | | |
| Song | launch menu: `dN $` (now), `jumpMod N 2/4/8/16`, `jumpIn N 1/2/4` (when the next evaluation takes effect) | | `l` |
| Pads in a numeric pattern | enter a number: −12 top left, 0 at the start of the 2nd row, 34, then `~` (rest) bottom right (for `n`/`note`: semitones, a keyboard from c4). Replaces the value, group (`<1 2>`, `0 .. 7`) or quoted pattern at the cursor, then moves to the gap after it, so the next pads insert there (no Delete needed to end entry; Delete in the gap removes the step before). On the quotes this writes a pattern from scratch: pads `0 3 5 7` → `"0 3 5 7"`. On an empty slot, Note / Instrument start a block (`n "0"` / `s "<first instrument>"`) and the pads enter into it. A range fills low, then high. The current value's pad is framed | | click |
| Pads in an `s` / `sound` pattern | instrument mode: pad N = instrument slot N (48, like the Tracker's instruments; names on the pads). Same entry as numbers (replace, then the gap after it); no rest pad, so pad 48 is slot 48. Default slots are Dirt-Samples folders; `--instruments FILE` (one name per line, blank = empty slot) replaces them | | click |
| Pads in a Bool pattern (`acc`, `slid`, `time`, `struct` ...) | pad 1 = `0`, pad 2 = `1` (`f` / `t` where the pattern writes t / f), pad 48 = `~` (rest); the other pads do nothing. Same entry as numbers (replace, then the gap after it). Mini note entry: Screen 1 / 2 / 8 | | click |
| Pads elsewhere, or Shift + pad | 1–8 (top row) select d1..d8, 13–20 (2nd row) m1..m8: dN's playing block, else its first; the same pad twice in a row: a new dN block below (an empty placeholder; Replace / Note / Instrument start it, Up / Down leave it); dN's other blocks: Shift+↑ ↓ | | `1`..`8`, Shift+`1`..`8` |
| | next / previous slot pad | | Tab / Shift+Tab |
| Encoders 1-8 (a TrackerHead box; docs/tidal_encoders.md) | push with the cursor on a number: the encoder takes its place (`E1(4)`), its old place keeps the last value as a number; push elsewhere: the start value and back; turn: the value, heard at once; turn while pushed: fine steps; Shift + push: a number again, or one more place | | `--keys`: `enc1:push`, `enc1:+3` |
| File | save | | Ctrl+S |
| Shift + Song | `setcps` (the Tracker's tempo is on its Song screen; Master stays for the master settings): the cursor goes to its first number (the BPM in `setcps (120/60/4)`; a file without one gets `setcps (138/60/4)`, Tidal's default 0.575); jog changes it, Replace offers tempo numbers, Pattern sends it (the setcps bar turns green; amber = edited, not sent), Undo works; Shift+Song again or a slot pad goes back. Left / Right walk its numbers (120, 60, 4), Up = the setcps line (jog there = the BPM, Replace = whole tempos `130/60/4` ...), Down from the line = the first block, Up from the first block's top = the setcps line, Shift+Insert = the line | | Shift+`l` |
| Shift + Config | edit the comment line above the block on the keyboard screen (the Tracker's naming keyboard: pads are its 42 keys, arrows move the lit key, Screen 1 / Insert type it, Delete = Backspace, jog moves the text cursor, Screen 2 clears, Screen 7 cancels, Screen 8 OK; empty removes the line; only the last comment line is edited); on the lets page: rename the let (and every use of it) | | `p`; then typing, Enter = OK, Esc = Cancel |
| Config | tracker mode on/off (Params is kept free for the instrument parameters) | | `t` |
| (none) | quit | | Ctrl+Q |

Screen 5–8 are context buttons, labelled on the screen's soft-key bar.
After a wrap that adds a number (`%4`, `(3,8)`, `12`, `2`, `0.25`) the
cursor is on it, so the jog changes it straight away. On a plain value
pattern (e.g. the `"0 .. 7"` in `n "0 .. 7"`) `|+` and `|*` add a bare
number (`|+ 12`); on the quotes themselves the bracket set applies, so use
`|+`/`|*` one level up (`n "0 .. 7" |+ n 12`) or the FX1 menu. `#` adds the control last chosen from a menu (starts as
`gain 1`). No `|-`: use `|+` with a negative number; no `~>`: use `<~`
with a negative shift. Each wrap is type-checked; one that doesn't fit
shows an error.

Perform mode (the Perform button; the pads are moves on the playing tracks):
[docs/tidal_perform.md](../docs/tidal_perform.md); its Time page (hold a part
of the bar): [docs/tidal_time.md](../docs/tidal_time.md); its Launch page (every
page's blocks as pads): [docs/tidal_launch.md](../docs/tidal_launch.md).

Unused for now: Master (kept for the master settings), Smp
Load/Play/Edit/Rec, pads outside the two slot rows. Purple text on a
button is its Shift function, following the labels printed on the device
(Paste, Home, Backspace). Pads light like on the device: green playing, amber edited, red
error; the current slot has a white frame.

The panel follows the Original Tracker's front: screen top left with the
8 screen buttons and the 12×4 pads below; on the right three rows of five
(Params…Master, Sample Loader…Song, Note/Instrument/FX1/FX2/Pattern), the
Play/Rec block, and the jog wheel at the bottom. FX1 is
`interfaceButtonVol` and FX2 `interfaceButtonFx` in the firmware (see
`fPatternEdit.cpp`). Layout: `ctlRect()` in `host/panel.cpp`.

Headless `--keys` tokens: `left right up down wheel+ wheel- wheel++ wheel--
replace wrap insert delete unwrap undo eval hush next prev ok cancel save
tracker`, plus `menu:N`, `shot:FILE.png`, `wait:MS`, `print`,
`menulist` (the open menu's items on stdout), `msg` (the status line on
stdout), and
`hw:CONTROL` / `hw:shift+CONTROL` to press a Tracker control (`s1`..`s8`,
`play`, `insert`, `delete`, `jog+`, `jog-`, `pad1`..`pad48`, `file`,
`config`, `copy`, `note`, `instr`, `fx1`, `fx2`, ...; see
`editor/controls.cpp`; `hw:pad13+pad17+pad20` = pads held together, a
chord; `pads` / `shift+pads` print the pad lights, `.` off `-` dim `o` back
`O` front `*` blink). New action tokens: `copy paste home notes samples chords silence
functions controls quick1..quick4 launch cps comment kbdtype kbdok kbdcancel kbdclear`; `type:TEXT` presses the
keyboard screen's pads for TEXT (`_` = space). `--panel` makes screenshots include the mock panel.
`tests/proto/session3.keys` to `session9.keys` use only `hw:` tokens;
`session10.keys` checks Tracker mode (menus per slot kind, the evaluate
error).

## Behaviour notes

- Every edit is type-checked before it's offered; a menu only lists
  choices that check. Holes (`??`) are allowed while editing, but block
  evaluation.
- **Tracker mode** (default on): only what the device can play, by
  `trackerCheck()` in core/mapping.* (the same table the device mapper
  uses, docs/tidal_control_mapping.md section 5): no host-only functions
  (`chop`, `striate`), no `orbit` / `unit`, sample controls (`s`, `pan`,
  filters, `crush`, `speed`, ...) only on d1..d8, MIDI controls
  (`midichan`, `ccn`, `ccv`, `midibend`) only on m1..m8. Menus leave
  out anything that would break that (an edit that would is refused);
  a block that already breaks it (loaded from a file) stays editable and
  evaluate reports the first problem. MIDI slots m1..m8 (Tidal's
  d9..d16; files may use either, the editor writes mN) are sent as
  `dN $ (…) |< s "midi" |< midichan N-9` (a `# midichan` in the code
  wins); that routing is never stored. Not yet emulated: the device's
  voices per channel (Polyphony in CLAUDE.md).
- `setcps` is sent before the first evaluate and whenever it changes.
- **Several blocks per dN** (alternatives): kept in file order with their
  comments; evaluating one makes it dN's playing block (green bar), the
  others are drawn dim. Up / Down at a block's top walk the file's blocks;
  Delete there removes the block and selects dN's other one. A new dN
  (Replace on an empty slot) goes in slot order. Loading plays nothing.
  `session16.keys` covers it.
- **Operators**: Left / Right stop on an operator's symbol (`#`, `|+`
  ...) between its operands, with just the symbol highlighted; the jog
  cycles through the operators that type-check there, Replace lists them.
  Screen 8 on a number pattern (`n "..."`) adds operators in front
  (`"0,7,10" +| x` ...) or behind (`x |+ 12` ...); Note / Instrument still
  find the pattern inside them. `session27.keys`.
- **Selecting steps**: Shift+Left / Right inside `"..."` select a run of
  steps (the first press takes the cursor's step and its neighbour, from
  a gap the step on that side). Screen 3-7 wrap the run (`[0 3 5]`,
  `<0 3 5>`, `{0 3 5}%4`, `[0 3 5](3,8)`, `[0 3 5 | ~]`), Delete (or
  Shift+Delete, Shift still held) removes it, Copy copies it as one step;
  any other key ends the selection. From inside a step's `*2` / `(3,8)`
  the selection starts at the whole step. `session26.keys`,
  `session35.keys`.
- **Structure keys on a plain number** (`fast 2`, `every 4`): Screen 3-7
  turn it into a pattern: `"[2 2]"`, `"<2 2>"`, `"{2 2 2}%4"`, `"2(3,8)"`,
  `"[2 | ~]"` (type-checked, so only where a pattern fits).
- **Function arguments** (`often rev`, `every 4 (fast 2)`, sections): on a
  function value the menus that would wrap it list replacements instead:
  Screen 1 / FX1 functions (`fast 2`, `rev`, `(0.25 <~)` ...), Screen 2 /
  FX2 `(# control ...)` sections, Screen 8 `(|+ n 12)` ... `session20.keys`
  covers these and the setcps navigation.
- **Haskell lists**: the `$` menu (Screen 1), FX1 and Wrap end with
  `stack [x, x]`, `cat [x, x]`, `fastcat [x, x]` (the copy is selected to
  edit); list gaps as in the table above; `session18.keys` covers them.
- **Per-event highlighting** (like Pulsar; engine backend only): while
  an event sounds, the mini-notation steps that made it are lit (orange)
  in the slot's playing block: words, numbers, notes, chords, booleans,
  a whole `a .. b` range; `#` / `|+` / struct join both sides (`s "bd sd"
  # n "<1 2>"` lights `bd` and `1`); so do the numbers that pick a piece in
  `slice`, `splice`, `bite`, `chew` and `squeeze`. At least 80 ms, from when it is heard
  (latency included) to its end. Muted slots don't light. A step edited
  since the evaluate stops lighting; the others keep going. How: the
  engine tags each event with its atoms' node ids (`TC_EVENT_SRC`, kMaxSrc
  4; on by default on the host, off on ARM: +8 B per arena event); the
  engine backend maps them to "step k of the statement" (preorder,
  `atomOrder()`) and reports `Highlight`s when the note goes out; the
  editor keeps each evaluated statement's steps (by `stmtHash()`) and maps
  k back to its own nodes. Headless: `lit` prints each playing block with
  the steps lit since the last `lit` as `[[step]]`; `session17` (run with
  `session17.args`: `--backend engine`, OSC to a dead port) covers it.
- **Functions that do something only sometimes** (`condFn()` in engine.cpp
  lists them) light the same way. The engine marks each event with those it
  went through and whether their change was applied (`Event::fn`, at most 5,
  the innermost first), so no cycles are counted on screen and it holds under
  `fast`, `off` ... `Editor::applyFnMark` keeps their state: `every`,
  `whenmod`, `within` ... are on from the first note they changed until the
  next one they passed unchanged, and their change is dimmed while they are
  off; `sometimes` ... light for each changed note and fade for 0.2 s (no
  dimming: it would flicker). A cycle without notes changes nothing. Not
  marked: a function inside another one's patterned argument
  (`fast (every 2 ..) ..`), and `fix` / `contrast`. The dimming is a text
  colour, so on the device it redraws the text layer (`Editor::fnDims()`);
  the rest is backgrounds. Backends report them with the steps (the
  conditional functions are in `atomOrder()` too).

## Known gaps (next steps)

- Engine backend vs real Tidal (2026-11-09, osc_compare.py): identical
  /dirt/play messages for stut, echo, chunk, iter, arp, whenmod, jux,
  off, every, chop, striate, splice, legato/sustain/nudge/cut/orbit, at
  cps 0.575 and 0.7; timing jitter 0.02 ms (Tidal's own 0.2-0.3 ms).
- GHCi backend checked against real Tidal 1.10.3 (GHC 9.8.2, see
  `docs/host_setup.md`): boot script loads, `setcps`/`dN`/`hush` and the
  d9..d16 MIDI routing are accepted, errors show in the log (`log` key
  token prints it headless). Not yet heard: SuperDirt isn't set up.
- Comments: only the last line above a block is editable on the device
  keyboard (its 42 keys: letters, digits, `- + @`, space); other
  characters from a file are kept. `session19.keys` covers comments and
  `setcps`.
- Candidate menus are built by trial (copy program, check): fine on the
  host, needs a cheaper method on the device.
- Node `type` is a compact code, not the spec's per-program type table.
