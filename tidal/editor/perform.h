// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode, Moves (1.2, docs/tidal_perform.md): 48 pads that put a
// function or a control around the tracks that are in, while they play. The
// state is the Editor's (editor_perform.cpp); perform_view.cpp draws it on a
// small canvas the prototype and the device each have.
#pragma once
#include <stdint.h>

namespace tc {

class Editor;

constexpr int kPerfCols = 12, kPerfRows = 4;
// Moves that are on at once: each nests the pattern two or three levels
// deeper, and the engine recurses on the C stack (~1.3 KB a level on the MK66)
constexpr int kPerfMost = 6;
// A pad let go after this long was held: the move ends with it. Let
// go sooner, it stays on.
constexpr uint32_t kPerfHoldMs = 300;

enum class PerfWhen : uint8_t { Always, Fill, Every4, Sometimes };
constexpr int kPerfWhens = 4;
extern const uint32_t kPerfWhenColour[kPerfWhens];
extern const char* const kPerfWhenName[kPerfWhens];
extern const char* const kPerfColName[kPerfCols];

// One column's move (one per column: another pad of the column replaces it)
struct PerfMove {
    // (no initialisers: Editor::perfReset sets them, both of its constructors would)
    int8_t row;      // -1: none
    uint8_t when;    // PerfWhen
    uint16_t order;  // pressed later = further out
    int32_t value;   // the wheel's number, 1/10000
    bool on() const { return row >= 0; }
};

// What the Perform keys do (Command::key of a Command::Perf)
enum : int {
    kPerfPad0 = 0,     // 0-47: the pads
    kPerfTrack0 = 48,  // 48-63: a track in / out
    kPerfWhen0 = 64,   // 64-67
    kPerfDrop = 68,
    kPerfKeep,
    kPerfClear,
    kPerfToggle,       // Perform: open / close
    kPerfMore,         // the wheel
    kPerfLess,
};

class PerfCanvas {
public:
    enum Style : uint8_t { Code, Small, Centre };  // Centre: Small, centred on x, y
    virtual void rect(int x, int y, int w, int h, uint32_t c) = 0;
    virtual void text(int x, int y, const char* s, int n, uint32_t c, Style st) = 0;
};
enum class PerfPart : uint8_t { Rects, Top, Grid };  // Top: the header, WHEN and the code's text
// 800 x 404; adv / lineH: the code font's
void drawPerform(const Editor& ed, PerfCanvas& cv, PerfPart part, int adv, int lineH);

}  // namespace tc
