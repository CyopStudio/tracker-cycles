// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The device editor's model side (plan 4d, -DTIDAL_EDITOR): the shared
// editor (tidal/editor) with its storage in SDRAM, playing through the
// Tidal player (tidal_player.h). The screen is interface/tidalEditor.
#pragma once
#include <stdint.h>

class Platform;

#ifdef TIDAL_EDITOR
namespace tc {
class Editor;
class Program;
struct CodeScreen;
struct CodeGeometry;
}  // namespace tc

// Main loop: creates the editor, loads /project.tidal once the player runs
// (loading plays nothing), checks menu items a few per pass.
void tidalEditorUpdate(Platform* platform);
// Jog detents from the wheel (collected, applied once per main-loop pass).
void tidalEditorJog(int detents, bool shift);
// A PC keyboard through a TrackerHead box (tidal/editor/typing.h, docs/tidal_typing.md).
// From the MIDI input, jack or USB (audio interrupt): true if the message was
// typing or one of the box's encoders (docs/tidal_encoders.md).
bool tidalTypingMidi(uint8_t channel, uint8_t cc, uint8_t value);
// A key of a MIDI keyboard on USB (audio interrupt): its note into the "..." at the cursor.
void tidalNoteMidi(uint8_t note, bool on);
// The editor is on the screen: keys typed while it isn't are dropped.
void tidalEditorSetShown(bool shown);
// The words `s` names on the page shown: `fn` for each.
void tidalEditorPageSounds(void (*fn)(void* ctx, const tc::Program& p, uint16_t node), void* ctx);
// The same on every page and in the lets (page -1), by name; false: not all could be read.
uint32_t tidalEditorLaunchPages();  // Launch is open: the pages it shows, a bit each; else 0
bool tidalEditorAllSounds(void (*fn)(void* ctx, int page, const char* name), void* ctx);
uint32_t tidalEditorChanges();  // moves with every change of the code
const char* tidalEditorPageName(int page);
void tidalEditorRenameSound(const char* from, const char* to);  // in the code of every page
bool tidalEditorTakeFindSound();  // "Find kick..." was picked: open the Sample Loader
tc::Editor* tidalEditorModel();  // null until created
// Something changed that the screen should show (consumes the flag).
bool tidalEditorTakeDirty();
void tidalEditorSetDirty();
// The sounding steps changed (highlighting): only the code view needs a redraw.
bool tidalEditorTakeLitDirty();
// the view queued a highlight redraw at `ms` (menu checking waits for it)
void tidalEditorLitQueued(uint32_t ms);
// The code area laid out for `g` (SDRAM; valid until the next call).
const tc::CodeScreen& tidalEditorLayout(const tc::CodeGeometry& g);
#ifdef TIDAL_PUNCH_TEST
bool tidalEditorShown();
// a punch-in copied slot's live block: the highlights follow the copy
#endif
void tidalEditorRelinkPunch(int slot, uint16_t from, uint16_t to);
// The mirror (tidal/editor/usb_mirror.h): a control was pressed (1), let go (0) or, the wheel, turned
#ifndef PLATFORM_IMX
void tidalMirrorKey(uint8_t control, bool shift, int n);
#else
inline void tidalMirrorKey(uint8_t, bool, int) {}
#endif
const char* tidalEditorStatus();  // load message / "" when fine
// Status (Shift+Master): the info box above the screen buttons shows the
// summary line instead of the cursor info (Editor8 note: no overlay). Opening
// it also writes the full text (per-slot state) to /tidal_status.txt.
void tidalEditorToggleStatus();
// One line for the info box: tempo, audio load, voices, stack, the first error.
int tidalEditorStatusSummary(char* buf, int cap);
bool tidalEditorStatusOpen();
int tidalEditorStatusText(char* buf, int cap);  // lines separated by '\n'; returns the length
const char* tidalEditorStatusLines();            // the same, in the editor's own buffer
// Stack: the free gap between the heap and the stack is painted when the
// editor starts; the deepest point anything reached since (main loop and
// interrupts) is the lowest overwritten word.
int tidalStackDeepest();  // bytes below the top of RAM (0 = not painted)
int tidalHeapGap();       // bytes between the heap end and that deepest point
// Project files (plan 4e): the code lives in <project folder>/project.tidal,
// the working copy in Workspace/project.tidal (written ~2 s after a change,
// read at boot). The file manager calls these when a project open / save
// finishes or a new project is made.
void tidalProjectOpened();
void tidalProjectSaved();
void tidalProjectNew();
// USB storage mode (core/interface/core/interface.cpp handleFileTransferMode):
// Enter: false while a Beat Slice instrument is built (the mode isn't entered);
// else hush, write the editor's code to the working copy, and hold every
// Tidal card access until Exit. The code stays in the editor meanwhile.
bool tidalStorageModeEnter();
void tidalStorageModeExit();
// File manager: may a step of building a Beat Slice instrument run now?
// False while Tidal's queries need the main loop.
bool tidalLoadingAllowed();
#else
inline bool tidalTypingMidi(uint8_t, uint8_t, uint8_t) { return false; }
inline void tidalNoteMidi(uint8_t, bool) {}
inline bool tidalStorageModeEnter() { return true; }
inline void tidalStorageModeExit() {}
inline bool tidalLoadingAllowed() { return true; }
inline void tidalEditorUpdate(Platform*) {}
inline void tidalProjectOpened() {}
inline void tidalProjectSaved() {}
inline void tidalProjectNew() {}
#endif
