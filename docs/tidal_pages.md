# Pages (1.1)

A project's code can be split over up to 32 pages (`kMaxPages`). Every page
uses the same 16 tracks, the same instruments and the same lets
(docs/tidal_lets.md). The user asked for this in docs/feature_request.md (1).

## Files

| What | Project folder | Workspace (the working copy) |
| :--- | :--- | :--- |
| page N | `Pages/NN-<name>.tidal` (01 ... 32) | `Workspace/project.tidal` (page 1), `Workspace/pageNN.tidal` |
| the lets | `lets.tidal` | `Workspace/lets.tidal` |
| the pages' instrument banks (1.2, docs/tidal_instruments.md) | `banks.txt` | `Workspace/banks.txt` (a letter per page) |
| the page names | the file names | `Workspace/pages.txt` (one per line) |

The project folder's page files are named after their pages (1.1 device
notes): `Pages/01-intro.tidal`, `Pages/02-drop.tidal` ... Opening a project
reads every `Pages/*.tidal` in name order (the number keeps the order; the
name after `NN-` is the page's name, `page<N>` without one) and writes the
names to the workspace's `pages.txt`. Saving writes each page to
`Pages/NN-<name>.tidal` and removes the other `.tidal` files there (renamed
or deleted pages). Page names come from the naming keyboard (letters,
digits, `-` `+` `@`, spaces), all fine in FAT file names.

Earlier layouts still open: `<project>.tidal` (or `project.tidal`) in the
project folder is page 1, followed by `Pages/NN.tidal` with their names from
`pages.txt` (the first 1.1 test builds). The next save writes the new layout
and removes those files, so a single-page project from 1.0 is moved to
`Pages/01-page1.tidal` (1.0.x firmware won't find its code there). Each file stays valid Tidal; a page sent to GHCi needs
`lets.tidal` loaded first.

## Editor

- One page is in the editor (and the Program) at a time. The output keeps
  the files: `EditorOutput::readFile` / `writeFile` (ids: page 0.., then
  `kLetsFile`, `kPageListFile`). The device works on the workspace; the
  prototype keeps them in memory.
- A switch writes the page shown and the lets, then clears the program and
  reads the lets and the other page (the string table starts again). Undo
  starts again too.
- What plays is per slot, not per page: switching changes nothing that is
  sounding. Each slot remembers the page and the place (index among the
  page's blocks) of the block it plays (`playPage_` / `playIdx_`); coming
  back selects that block again and `EditorOutput::relink` maps the live
  copy's steps to the new node ids, so the highlights carry on.
- `pagePlaying(i)`: a block of page i plays. The tabs (a code line at the
  top of the view, layout.cpp `pageTabs`) show it green; the soft keys while
  Pattern is held add ` *`.
- Pattern held: Screen 1-8 are the pages (`Editor::pageKey`), `+ page` after
  the last; past 7 pages Screen 1 / 8 scroll by six. Pattern + Shift+Config
  renames (keyboard screen), Pattern + Shift+Delete deletes an empty page
  (later page files move down one). Unmute all moved to Pattern + pad 12.
- The device skips writing a workspace file whose text is what it last
  read or wrote (the autosave writes the page, the lets and the names).

## Limits

- Play on a let re-evaluates the playing blocks of the page shown only.
- Page switches read and write the card in the main loop; they are short
  (a page is at most 16 KB) but not paced like the autosave.
