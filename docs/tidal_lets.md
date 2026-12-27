# Lets (1.1)

`let name = expr` lines in a .tidal file, as in GHCi. A let holds any
pattern: a mini-notation string (`let beat = "bd*2 [~ sn]"`), a control
chain (`let wet = room 0.3 # size 0.8`) or a whole control pattern. Blocks
use it by name: `d1 $ s beat # wet`.

## In the tree

- A let is a `Block` node whose slot is `kLetSlot` (16) and whose `b` is the
  name's string id. Lets sit in the program's block list before the code
  (the renderer writes them first, so GHCi has them before the blocks).
- A use is a `Kind::Var` node (`a` = the name's string id). The parser makes
  one for an identifier that is not in the library but names a known let.
  Haskell layout works: `let a = ...` with more bindings below in the same
  column.
- Names: 1-15 characters, a lower-case letter first, then letters, digits,
  `_` and `'`; not a function / control, `dN` / `mN` or a Haskell keyword
  (`letNameIssue`, parse.cpp).

## Checking

- In a block, the checker infers a Var by inferring the let's expression in
  place (mini atoms are refined for that use: `n beat` makes notes). A
  string let used as two kinds of pattern in one block is refused.
- A let on its own (`checkLet`): any pattern; strings no use decides are
  words. Lets inside lets are followed up to `kMaxLetDepth` (8).
- An edit of a let also re-checks every block (and let) that uses it, and is
  refused if one no longer fits (`Editor::checkLetUsers`). A let that is used
  can't be deleted.

## Playing

- Evaluate copies the block into the live program with
  `Program::copyExpanded`: every Var becomes a copy of its let's expression,
  so the scheduler and engine never see a let. Editing a let changes nothing
  that plays until it is evaluated: Play on the lets page checks the let and
  re-evaluates each playing block that uses it (directly or through other
  lets).
- Highlighting: `atomOrder` walks into Vars, so the editor block lists its
  steps in the live copy's order and a let's steps light (on the lets page,
  for any playing block). n1 / n2 inside a let are not split for
  highlighting (known limitation).
- The GHCi backend (prototype) sends every let as one `let` line before the
  block.

## Editor

- Shift+FX2: the lets page (`Program::setLetView`: `blockCount` / `blockAt`
  / `insertBlock` ... count only the lets; `slot()` is `kLetSlot`). No setcps
  line there; a slot pad, Shift+Song or Shift+FX2 goes back to the code.
- A new let (Note / Instrument / Screen 1-8 on the empty page, or Insert on a
  let's top) is named with the first free `letN`.
- Bare lets: on an empty let, `""` / `[ ]` / `< >` / `{ }` (Editor::startBareLet
  via toPattern / openStruct) and Note / Instrument (jumpControl) start a bare
  Mini (`"~"`, `"[~ ~]"`, `"0"`, `"<ins>"`); bareLetPads() makes pads enter
  numbers, or instrument names once the pattern has a name word. The checker
  reads a numeric word inside a let as a number (Checker::inLet), so one
  bare let fits `n`, `note` and `s` alike.
- Shift+FX1: the lets that fit at the cursor (`name` in place of a value;
  on a function's App in place of its `"..."` first,
  `# name` after the control there or at the block's end). Checked at once,
  not cached by type context (what fits changes when a let is edited).
- Shift+Config on the lets page: rename on the keyboard screen; the let and
  every Var are renamed (undo step `R`).
