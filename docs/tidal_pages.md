# Pages (1.1)

A project's code can be split over up to 32 pages (`kMaxPages`). Every page
uses the same 16 tracks, the same instruments and the same lets
(docs/tidal_lets.md). The user asked for this in docs/feature_request.md (1).

## Files

| What | Project folder | Workspace (the working copy) |
| :--- | :--- | :--- |
| page 1 | `<project>.tidal` (as before) | `Workspace/project.tidal` |
| page N | `Pages/NN.tidal` (02 ... 32) | `Workspace/pageNN.tidal` |
| the lets | `lets.tidal` | `Workspace/lets.tidal` |
| the page names | `pages.txt` (one per line) | `Workspace/pages.txt` |

A project without `pages.txt` has one page, `page1`. Opening a project copies
its files into the workspace (workspace files the project hasn't are
removed); saving copies the workspace out (project page files past the last
page are removed). Each file stays valid Tidal; a page sent to GHCi needs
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
