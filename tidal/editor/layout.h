// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The editor's code area as styled lines (plan 4d step 3): what the
// prototype's framebuffer view and the device's FT812 view both draw.
// Portable, no heap; the caller gives the geometry (monospaced columns,
// line height, block spacing, area height) and scratch buffers.
#pragma once
#include <stdint.h>

#include "editor.h"
#include "../core/render.h"

namespace tc {

constexpr int kCodeCols = 128;  // cells per line (a comment line holds its whole text)
constexpr int kCodeLines = 40;  // lines kept (those of blocks that reach the area)

// Slot*: the block's "dN" by its slot's state (the d1-d16 list is gone, UI
// notes Editor14): playing, edited (not sent), error, muted.
enum class CodeStyle : uint8_t { Text, Fn, Num, Word, Quote, Hole, SlotPlay, SlotEdit, SlotErr, SlotMuted, Encoder };
constexpr uint16_t kCellSel = 1;  // inside the cursor's selection
constexpr uint16_t kCellLit = 2;  // a sounding step (per-event highlighting)
constexpr uint16_t kCellGap = 4;  // the gap cursor's bar is just before this cell
constexpr uint16_t kCellPlayTab = 16;  // a playing page's tab (solid green background)
constexpr uint16_t kCellHold = 32;   // the bracket the cursor holds (free typing): the cursor is this cell
constexpr uint16_t kCellOffer = 64;  // the suggestions are for the word from here (free typing)
constexpr uint16_t kCellField = 128;  // a placeholder's suggestion, not taken yet (free typing)
constexpr uint16_t kCellPair = 8; // the partner of the bracket / quote at the cursor (cursor mode)

constexpr uint16_t kCellFade = 256;  // a function that just changed a note (Editor::FnShow; kCellLit while it sounds)
constexpr uint16_t kCellDim = 512;   // a function's change while it isn't applied: drawn dim

struct CodeCell {
    char ch;
    CodeStyle style;
    uint16_t flags;
};

enum class LineKind : uint8_t {
    Code,     // cells at their columns
    Cps,      // the setcps line (cells, no highlights / gap)
    Comment,  // the comment above a block: one string, dim
    Hint,     // "dN   (empty: ...)", dim; "dN" selected when it's the current slot
};
// Typing / Refused (free typing): the text isn't valid yet / a key was refused for that
enum class LineBar : uint8_t { None, Playing, CpsSent, CpsEdited, Typing, Refused };

struct CodeLine {
    int16_t y;        // px from the area's top (may be < 0 or past the area: clip)
    uint8_t n;        // cells / characters used
    LineKind kind;
    LineBar bar;      // the 2-px bar left of the code
    bool dim;         // an alternative block that isn't dN's selected one, or one waiting for its
                      // samples (all but SlotErr cells: names that are missing stay red)
    CodeCell cell[kCodeCols];  // Code / Cps: the cells; Comment / Hint: the text (style Text)
    uint8_t col[kCodeCols];    // Code / Cps: the column of each cell
};

struct CodeBox {  // the current block's background
    bool on;
    int16_t y, h;  // px from the area's top: the block's top and height
};

struct CodeFlash {  // the evaluate flash behind a block (UI v3 C)
    bool on, ok;      // ok: accepted (green), else refused (red)
    int16_t y, h;     // px from the area's top
};

struct CodeScreen {
    int n;
    CodeLine line[kCodeLines];
    CodeBox box;
    CodeFlash flash;
    int16_t scroll;    // px the content is scrolled up (for a scroll bar)
    int16_t contentH;  // px of all the blocks
    bool tokenMode;    // cursor mode (its own cursor colour) or tree mode
};

struct CodeGeometry {
    int cols;      // columns that fit
    int lineH;     // px per line
    int blockGap;  // px between blocks (the prototype: 8)
    int areaH;     // px of the code area
};

// Working memory (~44 KB: SDRAM on the device).
constexpr int kLayoutText = 4096;  // characters of one rendered block
struct LayoutScratch {
    // spans are kept all zero between blocks (only a block's own nodes are
    // cleared after it: no 16 KB memset per block); `clean` marks that
    uint32_t clean;
    // heights of the block rows, kept while the code / rows / geometry are
    // as they were (highlight-only redraws skip the measuring pass)
    uint32_t heightKey;
    int nHeights;
    int16_t heights[kMaxBlocks + 2];
    // per block (after an edit only the changed blocks are measured again):
    // its node fingerprint and height, for the geometry geomKey
    struct BlockHeight {
        uint16_t blk;
        uint32_t hash;
        int16_t h;
    };
    BlockHeight known[kMaxBlocks + 2];
    int nKnown;
    uint32_t geomKey;
    // the scroll of the last layout: it stays while the current block is
    // in view (moving up through the blocks on screen doesn't scroll)
    int16_t lastScroll;
    Span spans[kMaxNodes];
    char text[kLayoutText + 1];
    CodeStyle style[kLayoutText];
    uint16_t flags[kLayoutText];
    uint16_t row[kLayoutText];
    uint8_t col[kLayoutText];
};

// Lay out every block (file order, setcps first) and scroll so the current
// block is visible. `now` is the highlight clock (EditorOutput::Lit times).
void layoutCode(const Editor& ed, double now, const CodeGeometry& g, CodeScreen& out, LayoutScratch& s);

}  // namespace tc
