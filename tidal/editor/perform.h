// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode, Moves (1.2, docs/tidal_perform.md): 48 pads that put a
// function or a control around the tracks that are in, while they play. The
// state is the Editor's (editor_perform.cpp); perform_view.cpp draws it on a
// small canvas the prototype and the device each have.
#pragma once
#include <stdint.h>
#include <string.h>

namespace tc {

class Editor;
class Program;
struct TemplateError;

constexpr int kPerfCols = 12, kPerfRows = 4;
// Moves that are on at once: each nests the pattern two or three levels
// deeper, and the engine recurses on the C stack (~1.3 KB a level on the MK66)
constexpr int kPerfMost = 6;
// What Launch's and Time's Note / Instrument / FX1 / FX2 can be
constexpr uint8_t kLaunchBars[] = {1, 2, 3, 4, 6, 8, 12, 16};
constexpr uint8_t kTimeHolds[] = {0, 255, 16, 12, 8, 6, 4, 3, 2, 1};  // loop, jump, a roll of n/64
constexpr uint8_t kPerfHolds[] = {20, 30, 50, 80};  // a pad held this long (1/100 s) ends its move when let go
// The Config menu's settings: 0-3 Launch's bars, 4-7 Time's holds, 8 kPerfHolds,
// 9: 1 = a whole page leaves the other tracks. Indices into the lists above
// (the menu's texts are in the same order, configMenuDefs.h)
constexpr int kPerfKeys = 10;
constexpr uint8_t kPerfKeyDefault[kPerfKeys] = {0, 1, 3, 5, 0, 6, 8, 1, 1, 0};
constexpr int kPerfWhens = 4;  // Note, Instrument, FX1, FX2: when a move works
extern const uint32_t kPerfWhenColour[kPerfWhens];

// One column's move (one per column: another pad of the column replaces it)
struct PerfMove {
    // (no initialisers: Editor::perfReset sets them, both of its constructors would)
    int8_t row;      // -1: none
    uint8_t when;    // 0-3
    uint16_t order;  // pressed later = further out
    int32_t value;   // the wheel's number, 1/10000
    bool on() const { return row >= 0; }
};

// One pad: a function or a control, and the number the wheel changes
struct PerfCell {
    const char* label;
    const char* code;  // @ = the number; from # or |: an operator, else a function
    int16_t v;         // the number: 1/10000 for the kinds with a point, else as it is
    uint8_t step;      // how the wheel steps it
    uint8_t skip;      // 1: not for sample tracks, 2: not for MIDI tracks
    int16_t by;        // one click of the wheel, as v; 0: as the kind steps
};

// The user's own moves (Moves.txt, docs/tidal_perform.md): a pad the file
// names replaces the built-in one. One line per pad (1-48, from the top left),
// headings for the columns, and what
// Note / Instrument / FX1 / FX2 put around a move (nothing: it always works):
//
//   -- a comment
//   column 8 "Echo"
//   fx1 "every 4 bars" = every 4
//   32 "echo 3" 0.125 time = echo 3 @ 0.7
//   9 "+12" 12 note step 12 = |+ n @
//   4 "rev" = rev
//
// No constructor, so it can live in SDRAM: call clear() first.
class MoveSet {
public:
    void clear() { memset(this, 0, sizeof *this); }
    // Adds a file's lines over what is there. A line with an error is skipped
    // (the others count); the first error goes to `err`, the result is false.
    // `scratch`: any Program with nothing in it that's needed (each move is
    // tried on a pattern).
    bool load(const char* text, int len, TemplateError& err, Program& scratch);
    const PerfCell* cell(int pad) const { return cell_[pad].code ? &cell_[pad] : nullptr; }
    const char* column(int col) const { return col_[col][0] ? col_[col] : nullptr; }

    const char* whenName(int w) const { return when_[w][0] ? when_[w] : nullptr; }
    const char* whenCode(int w) const { return whenCode_[w]; }

private:
    const char* add(const char* s, const char* end, Program& scratch);  // nullptr, or what is wrong
    PerfCell cell_[kPerfCols * kPerfRows];
    char text_[kPerfCols * kPerfRows][56];  // name, code
    char col_[kPerfCols][10];
    char when_[kPerfWhens][18], whenCode_[kPerfWhens][28];
};

enum class PerfPage : uint8_t { Moves, Launch, Time };

// What the Time page does to a track (docs/tidal_time.md), all 0: nothing
struct TimePart {
    uint16_t held;    // its pads that are down, a bit per column
    uint16_t ver;     // counts its changes (Editor::perfSync)
    uint8_t at, len;  // the part of the bar that repeats, in 1/64 (len 0: none)
    int8_t jump;      // eighths ahead (len 0)
    uint8_t fx, fxKeep;  // half, double, reverse; the ones that stay
    bool keep;        // the part (or jump) stays
    bool freeze;      // it is the freeze pad's
    bool on() const { return len || jump || fx; }
    void part(int from, int n) { at = (uint8_t)from, len = (uint8_t)n, jump = 0, freeze = false; }
};

// What the Perform keys do (Command::key of a Command::Perf)
enum : int {
    kPerfPad0 = 0,     // 0-47: the pads
    kPerfTrack0 = 48,  // 48-63: a track in / out
    kPerfWhen0 = 64,   // 64-67
    kPerfDrop = 68,
    kPerfKeep,
    kPerfClear,
    kPerfToggle,       // Perform: Moves, and from there Time
    kPerfMore,         // the wheel
    kPerfLess,
    kPerfMute,         // the Screen keys mute / are the tracks again
    kPerfLaunch,       // Song: Launch, open / close
    kPerfClose,        // back to the code
    kPerfPrev,         // Time: Up / Down, the tracks
    kPerfNext,
};

// A pad of the Launch page (docs/tidal_launch.md)
enum class LaunchCell : uint8_t { None, Off, Loading, Ready, Queued, Playing };

class PerfCanvas {
public:
    enum Style : uint8_t { Code, Small, Centre };  // Centre: Small, centred on x, y
    virtual void rect(int x, int y, int w, int h, uint32_t c) = 0;
    virtual void text(int x, int y, const char* s, int n, uint32_t c, Style st) = 0;
};
enum class PerfPart : uint8_t { Rects, Top, Grid };  // Top: the header, WHEN and the code's text
// Bytes of the Tracker's display list each may take, what is over it isn't drawn
// (Moves, Launch, Time). Launch: hardly anything above its pads, but up to 48
// names in them. Time: up to 128 notes in the pads, and few words.
constexpr uint16_t kPerfBudget[3][3] = {{1200, 3000, 3000}, {1200, 1200, 4800}, {2600, 2900, 1700}};
// 800 x 404; adv / lineH: the code font's
void drawPerform(const Editor& ed, PerfCanvas& cv, PerfPart part, int adv, int lineH);

}  // namespace tc
