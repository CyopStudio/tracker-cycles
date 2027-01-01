// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See tidalEditor.h. Drawing follows the prototype's view (tidal/host/view.cpp)
// through the shared layout (tidal/editor/layout.*): the editor timing build
// showed one CMD_TEXT per colour run costs ~24-29 B of display list, so the
// code is drawn as bitmap glyphs (4 B each) with a colour change only when
// the colour changes (docs/tidal_device_editor.md 4b).
#include "tidalEditor.h"

#ifdef TIDAL_EDITOR
#include <stdio.h>
#include <string.h>

#include "FT812.h"
#include "core/interface.h"
#include "core/interfaceMenuPopup.h"
#include "display.h"
#include "mtPadsBacklight.h"
#include "mtStructs.h"
#include "../../tidal/tidal_banks.h"
#include "../../tidal/tidal_editor.h"
#include "../../tidal/punch_test.h"
#include "../../../tidal/editor/controls.h"
#include "../../../tidal/editor/keyboard.h"
#include "../../../tidal/editor/layout.h"
#include "../../../tidal/editor/mini.h"

cTidalEditorModule tidalEditorModule;

namespace {

using tc::Control;

// the prototype's palette
namespace col {
constexpr uint32_t bg = 0x16181C;
constexpr uint32_t panel = 0x1F2228;
constexpr uint32_t current = 0x262A32;
constexpr uint32_t text = 0xD8DCE2;
constexpr uint32_t dim = 0x6E7580;
constexpr uint32_t fn = 0x79B8FF;
constexpr uint32_t num = 0xFFB86B;
constexpr uint32_t word = 0x9FE08F;
constexpr uint32_t quote = 0x6FA868;
constexpr uint32_t cursor = 0x22426E;  // darker (Editor9: contrast with the text)
constexpr uint32_t hole = 0xFF6B6B;
constexpr uint32_t err = 0xFF6B6B;
constexpr uint32_t ok = 0x7BD88F;
constexpr uint32_t edited = 0xF0C060;
constexpr uint32_t accent = 0xFF9F1C;
constexpr uint32_t lit = 0x553810;
constexpr uint32_t litFade = 0x35260F;  // a function that just changed a note
constexpr uint32_t litSel = 0x6E4A18;
constexpr uint32_t cursorTok = 0x52306E;  // cursor mode's cursor (tree mode: cursor; user, RC11)
constexpr uint32_t litTok = 0x6E3A40;
constexpr uint32_t pairTok = 0x2E2440;  // the partner of the bracket / quote at the cursor
constexpr uint32_t muted = 0x5A7FD0;
constexpr uint32_t playTab = 0x1F7A35;     // a playing page's tab
constexpr uint32_t playTabSel = 0x2FA84A;  // ... the page shown
}  // namespace col
// the last four: a block's dN by its slot's state (playing, edited, error, muted)
const uint32_t kStyle[] = {col::text, col::fn, col::num,    col::word, col::quote,
                           col::hole, col::ok, col::edited, col::err,  col::muted, 0xFF8AD8};

// screen geometry (800 x 480): no title bar and no d1-d16 list (UI notes,
// Editor14): the code from the top left, a slim scroll bar at the left
// edge, a slim info box and slim soft keys below
constexpr int kCodeX = 16, kCodeW = 800 - kCodeX - 10;
constexpr int kAreaTop = 6, kAreaBottom = 404;
constexpr int kInfoY = 410, kInfoLine2 = kInfoY + 17;  // Editor22: the first line's bottom 4 px were cut
constexpr int kKeysY = 449, kKeysH = 31;
constexpr int kMapY = 208;  // the pads' names while Instrument is held: from here to the info box

const strFont& codeFont() { return fonts[2]; }   // Roboto Mono Regular 14 (the default font set)
const strFont& smallFont() { return fonts[4]; }  // Regular 12
int advance() { return codeFont().data[(uint8_t)'m'] ? codeFont().data[(uint8_t)'m'] : 8; }
int lineH() { return codeFont().height + 3; }
int firstChar(const strFont& f) {
    int c = 0;
    while (c < 127 && !f.data[c]) c++;
    return c;
}

tc::CodeGeometry geometry() { return tc::CodeGeometry{kCodeW / advance(), lineH(), 8, kAreaBottom - kAreaTop}; }

void rect(int x, int y, int w, int h, uint32_t c) {
    if (w <= 0 || h <= 0) return;
    API_COLOR(c);
    API_VERTEX2F(x, y);
    API_VERTEX2F(x + w, y + h);
}

// Our controls: their display-list size for the status line.
class TcControl : public cDisplayControl
{
  public:
    TcControl(strControlProperties* p, uint8_t stages, int slot) : cDisplayControl(controlIdSimpleText, stages)
    {
        style = p ? p->style : 0;
        views[slot] = this;
    }
    ~TcControl() override
    {
        for (auto& v : views)
            if (v == this) v = nullptr;
    }
    int bytes() const { return ramSize; }
    void setStyle(uint32_t s) override { style = s; }
    void setText(const char*) override {}
    void setValue(int) override {}
    void setColors(const uint32_t*) override {}
    void setData(void*) override {}
    static TcControl* views[4];
};
TcControl* TcControl::views[4] = {};

// ---- the suggestions under the word being typed (free typing) ----
// Placed by redraw() before the controls draw; drawn by the menu's control.
struct OffersBox {
    int x = 0, y = 0, w = 0, h = 0, n = 0, top = 0;
} gOffers;

void placeOffers(const tc::Editor* ed, const tc::CodeScreen& s)
{
    gOffers = OffersBox{};
    int from;
    const int all = ed && !ed->menuOpen() && !ed->keyboardOpen() ? ed->typeOffers(from) : 0;
    if (!all) return;
    const int adv = advance(), rh = lineH() + 2;
    for (int li = 0; li < s.n; li++)
        for (int i = 0; i < s.line[li].n; i++) {
            if (!(s.line[li].cell[i].flags & tc::kCellOffer)) continue;
            const int wx = kCodeX + s.line[li].col[i] * adv, wy = kAreaTop + s.line[li].y;
            const int n = all < 8 ? all : 8;  // eight at a time
            int top = ed->menuSel() - 2, w = 0;
            if (top > all - n) top = all - n;
            if (top < 0) top = 0;
            for (int k = 0; k < n; k++)
                if (ed->menu()[top + k].label.size() > w) w = ed->menu()[top + k].label.size();
            w = w * adv + 12;
            if (w > 780) w = 780;
            int x = wx - 6, y = wy + lineH() + 3;
            if (x > 796 - w) x = 796 - w;
            if (x < 0) x = 0;
            if (y + n * rh + 6 > kAreaBottom) y = wy - n * rh - 9;  // no room: over the word
            if (y < 0) y = 0;
            gOffers = OffersBox{x, y, w, n * rh + 6, n, top};
            return;
        }
}

// ---- the code area ------------------------------------------------------------------
// Two controls: the text (two halves) and, underneath, its backgrounds
// (cursor, highlights, flash, bars). The display keeps each control's list in
// RAM_G, so a highlight-only change rebuilds just the small background list
// instead of every glyph (user, after RC22: highlights lagged when busy).
class TcCodeView : public TcControl
{
  public:
    explicit TcCodeView(strControlProperties* p, bool bg = false)
        : TcControl(p, bg ? 1 : 2, bg ? 3 : 0), bgLayer_(bg) {}
    void update() override { draw(bgLayer_ ? -1 : 0); }
    void update2() override { draw(1); }
    void setData(void* d) override { scr_ = static_cast<const tc::CodeScreen*>(d); }

  private:
    const tc::CodeScreen* scr_ = nullptr;
    bool bgLayer_;

#pragma GCC push_options
#pragma GCC optimize("Os")
    // Perform mode in the same two controls: the rectangles below, the text's
    // halves = the tracks' code, the pads. Within the frame's list like the code.
    struct PerfDraw : tc::PerfCanvas {
        int left;  // (counted the same way in tests/test_perform.cpp)
        uint32_t colour = 0xFFFFFFFE;
        int shift = -1;  // the code's glyphs: their x offset, -1: not drawing them
        explicit PerfDraw(int budget) : left(budget) {}
        bool room(int bytes) { return left >= bytes || (left = 0); }
        void setColour(uint32_t c) {
            if (c != colour) API_COLOR(colour = c), left -= 4;
        }
        void glyphs(int to) {
            if (to == shift) return;
            if (shift < 0) API_BEGIN(BITMAPS), left -= 12;  // (with its end)
            API_VERTEX_TRANSLATE_X((uint32_t)(to < 0 ? 0 : to * 16));
            left -= 4;
            if (to < 0) API_END();
            shift = to;
        }
        void rect(int x, int y, int w, int h, uint32_t c) override {
            if (!room(12)) return;
            left -= 8;
            setColour(c);
            API_VERTEX2F(x, y);
            API_VERTEX2F(x + w, y + h);
        }
        void text(int x, int y, const char* s, int n, uint32_t c, Style st) override {
            if (!room(24 + 4 * n)) return;
            setColour(c);
            if (st != Code) {
                glyphs(-1);
                left -= 20 + 4 * n;
                return API_CMD_TEXT(x, y, smallFont().handle, st == Centre ? OPT_CENTER : 0, s);
            }
            const strFont& f = codeFont();
            for (int i = 0, first = firstChar(f); i < n; i++, x += advance()) {
                if (s[i] <= ' ' || s[i] < first) continue;
                const int tx = x >= 384 ? 384 : 0;  // VERTEX2II reaches x 511
                glyphs(tx);
                API_VERTEX2II((uint16_t)(x - tx), (uint16_t)y, (uint8_t)f.handle, (uint8_t)s[i]);
                left -= 4;
            }
        }
    };
    void drawMoves(const tc::Editor& ed, tc::PerfPart part)
    {
        PerfDraw d(tc::kPerfBudget[ed.timeOpen() ? 2 : ed.launchOpen()][(int)part]);
        API_SAVE_CONTEXT();
        if (part == tc::PerfPart::Rects) API_BEGIN(RECTS);
        tc::drawPerform(ed, d, part, advance(), lineH());
        d.glyphs(-1);
        if (part == tc::PerfPart::Rects) API_END();
        API_RESTORE_CONTEXT();
    }
#pragma GCC pop_options

    void draw(int half)  // -1: all lines (the background layer)
    {
        const tc::Editor* const model = tidalEditorModel();
        if (model && model->performOpen())
            return drawMoves(*model, half < 0 ? tc::PerfPart::Rects : half ? tc::PerfPart::Grid : tc::PerfPart::Top);
        if (!scr_) return;
        const tc::CodeScreen& s = *scr_;
        const bool bgPart = bgLayer_;
        // no background control (none left to create): the text draws them too, as before
        const bool rectsHere = bgPart || !views[3];
        const int from = half > 0 ? s.n / 2 : 0, to = half != 0 ? s.n : s.n / 2;
        if (half == -1) half = 0;  // the background: the flash / scroll bar too
        const int adv = advance(), lh = lineH();
        // The frame's display list is ~8 KB and overlays are appended last
        // (they draw on top): with several patterns playing, the highlights
        // filled it and the menu was cut off (1.0.0 device pass). So under an
        // open menu / keyboard nothing is drawn, highlights are left out, and
        // backgrounds are one rect per run of cells.
        const tc::Editor* ed = tidalEditorModel();
        const bool menu = ed && ed->menuOpen(), kbd = ed && ed->keyboardOpen(), offers = gOffers.n > 0;
        const bool map = ed && ed->instrHeld();
        auto covered = [&](int x, int y) {
            if (kbd) return x >= 20 && x < 780 && y >= 40 - lh && y < 370;
            if (menu) return x >= 420 - adv && y >= 40 - lh && y < 40 + 13 * 22 + 34;
            if (map) return y > kMapY - lh;
            if (offers) return x > gOffers.x - adv && x < gOffers.x + gOffers.w && y > gOffers.y - lh && y < gOffers.y + gOffers.h;
            return false;
        };
        // A hard display-list budget per half: a control's slot in RAM_G is
        // 8 KB (an overrun corrupts the next control's list), and the whole
        // frame must stay under ~8 KB with the menu / keyboard appended last.
        // Past it the remaining lines are left out (never a broken frame).
        // text: per half (2 halves); backgrounds: one list (runs of cells)
        const int budget = bgPart ? ((menu || kbd || map) ? 600 : offers ? 800 : 1000)
                         : rectsHere ? ((menu || kbd || map) ? 1800 : offers ? 3000 : 3500) : ((menu || kbd || map) ? 1500 : offers ? 2500 : 3000);
        int used = 64;                                    // context, scissor, begin / end
        auto afford = [&](int bytes) {
            if (used + bytes > budget) return false;
            used += bytes;
            return true;
        };
        API_SAVE_CONTEXT();
        API_SCISSOR_XY(0, kAreaTop);
        API_SCISSOR_SIZE(800, kAreaBottom - kAreaTop);
        if (rectsHere) {
        // backgrounds: the current block, bars, selection / lit / gap
        API_BEGIN(RECTS);
        // no current-block strip (Editor22 notes: the cursor shows where you are; keep the screen dark);
        // the evaluate flash (UI v3 C): green accepted, red refused
        if (!half && s.flash.on && afford(12))
            rect(kCodeX - 6, kAreaTop + s.flash.y - 2, kCodeW + 12, s.flash.h - 4, s.flash.ok ? 0x1E4A2A : 0x5A1E1E);
        const int areaH = kAreaBottom - kAreaTop;
        if (!half && s.contentH > areaH) {  // the scroll bar
            const int th = areaH * areaH / s.contentH < 12 ? 12 : areaH * areaH / s.contentH;
            rect(4, kAreaTop, 3, areaH, col::panel);
            rect(4, kAreaTop + (areaH - th) * s.scroll / (s.contentH - areaH), 3, th, col::dim);
        }
        for (int li = from; li < to; li++) {
            const tc::CodeLine& L = s.line[li];
            const int y = kAreaTop + L.y;
            if (y < kAreaTop - lh || y > kAreaBottom) continue;  // scrolled out: no display list for it
            if (L.bar != tc::LineBar::None && afford(12))
                rect(kCodeX - 4, y, 2, lh, L.bar == tc::LineBar::CpsEdited || L.bar == tc::LineBar::Typing ? col::edited  // (not valid yet)
                                         : L.bar == tc::LineBar::Refused ? col::err : col::ok);
            if (L.kind == tc::LineKind::Hint) {
                // the empty current slot: a cursor box behind "dN"
                for (int i = 0; i < L.n && (L.cell[i].flags & tc::kCellSel); i++)
                    if (afford(12)) rect(kCodeX + i * adv, y - 1, adv, lh, s.tokenMode ? col::cursorTok : col::cursor);
                continue;
            }
            if (L.kind != tc::LineKind::Code && L.kind != tc::LineKind::Cps) continue;
            // backgrounds as runs: adjacent cells (same row, next column) of one colour
            auto bgOf = [&](const tc::CodeCell& c) -> uint32_t {
                // highlights stay on under an open menu (RC4 user ask); the budget keeps the frame safe
                const bool sel = c.flags & tc::kCellSel, lit = c.flags & tc::kCellLit;
                if (c.flags & tc::kCellPlayTab) return sel ? col::playTabSel : col::playTab;
                if (sel && s.tokenMode) return lit ? col::litTok : col::cursorTok;
                if (!sel && (c.flags & tc::kCellHold)) return col::accent;  // the bracket the cursor holds
                if (!sel && !lit && (c.flags & tc::kCellPair)) return col::pairTok;
                return sel ? (lit ? col::litSel : col::cursor) : lit ? col::lit : (c.flags & tc::kCellFade) ? col::litFade : 0;
            };
            for (int i = 0; i < L.n;) {
                const uint32_t bg = bgOf(L.cell[i]);
                int j = i + 1;
                while (bg && j < L.n && L.col[j] == L.col[j - 1] + 1 && bgOf(L.cell[j]) == bg) j++;
                const int x = kCodeX + L.col[i] * adv;
                if (bg && !covered(x, y) && afford(12)) rect(x, y - 1, (L.col[j - 1] - L.col[i] + 1) * adv, lh, bg);
                for (int k = i; k < j; k++)
                    if (L.cell[k].flags & tc::kCellGap) {
                        const int gx = kCodeX + L.col[k] * adv;
                        if (!covered(gx, y) && afford(12)) rect(gx - 2, y - 1, 3, lh, col::accent);
                    }
                i = j;
            }
        }
        API_END();
        if (bgPart) {
            API_RESTORE_CONTEXT();
            return;
        }
        }
        // glyphs: bitmaps, a colour change only when it changes; past
        // x 511 (VERTEX2II's 9 bits) through VERTEX_TRANSLATE_X by 384, so
        // x up to 895 fits (by 256, x 768+ wrapped onto x 256+: wrapped
        // long lines drew their last columns over other text, 2026-11-27)
        const strFont& f = codeFont();
        const int first = firstChar(f);
        API_BEGIN(BITMAPS);
        API_BITMAP_HANDLE((uint8_t)f.handle);
        uint32_t colour = 0xFFFFFFFE;
        int tx = 0;
        auto glyph = [&](int x, int y, char ch, uint32_t c) {
            if (ch <= ' ' || ch < first || ch > 126 || y < 0 || y > 479 || covered(x, y)) return;
            const int want = x >= 512 ? 384 : 0;
            if (!afford(4 + (c != colour ? 4 : 0) + (want != tx ? 4 : 0))) return;  // vertex, colour, translate
            if (c != colour) {
                API_COLOR(c);
                colour = c;
            }
            if (want != tx) {
                API_VERTEX_TRANSLATE_X((uint32_t)(want * 16));
                tx = want;
            }
            // the cell is the character code: SETFONT2 set the handle up for it
            // (Editor1 drew ch - firstChar: every glyph 32 codes early)
            API_VERTEX2II((uint16_t)(x - tx), (uint16_t)y, (uint8_t)f.handle, (uint8_t)ch);
        };
        for (int li = from; li < to; li++) {
            const tc::CodeLine& L = s.line[li];
            const int y = kAreaTop + L.y;
            if (y < kAreaTop - lh || y > kAreaBottom) continue;
            if (L.kind == tc::LineKind::Comment || L.kind == tc::LineKind::Hint) {
                for (int i = 0; i < L.n && kCodeX + i * adv < 790; i++)
                    glyph(kCodeX + i * adv, y, L.cell[i].ch, (L.cell[i].flags & tc::kCellSel) ? 0xFFFFFF : col::dim);
                continue;
            }
            const bool code = L.kind == tc::LineKind::Code;
            for (int i = 0; i < L.n; i++) {
                const tc::CodeCell& c = L.cell[i];
                const bool sel = c.flags & tc::kCellSel;
                glyph(kCodeX + L.col[i] * adv, y, c.ch,
                      sel ? 0xFFFFFF : (c.flags & tc::kCellHold) ? col::bg
                          : (c.flags & (tc::kCellField | tc::kCellDim)) || (code && L.dim && c.style != tc::CodeStyle::SlotErr) ? col::dim : kStyle[(int)c.style]);
            }
        }
        API_END();
        if (tx) API_VERTEX_TRANSLATE_X(0);
        API_RESTORE_CONTEXT();
    }
};

class TcCodeBg : public TcCodeView
{
  public:
    explicit TcCodeBg(strControlProperties* p) : TcCodeView(p, true) {}
};

// ---- the info box (cursor info / status, message) ------------------------------------------


tc::Label infoLine(const tc::Editor& ed)
{
    return ed.textTyping() ? tc::Label("typing: Tab takes a suggestion, Ctrl+Space shows all that fits, Esc goes back") : ed.cursorInfo();
}

class TcSideView : public TcControl
{
  public:
    explicit TcSideView(strControlProperties* p) : TcControl(p, 1, 1) {}
    void update() override
    {
        const tc::Editor* ed = tidalEditorModel();
        API_SAVE_CONTEXT();
        API_BEGIN(RECTS);
        // the soft keys' colour (Editor22 notes)
        rect(0, kInfoY - 4, 800, kKeysY - (kInfoY - 4), display.getTheme().bottomButtonsBgColors[1]);
        API_END();
        const int16_t h = smallFont().handle;
#ifdef TC_PUNCH_TEST
        if (punchTestOpen()) {
            API_COLOR(col::accent);
            API_CMD_TEXT(10, kInfoY, h, 0, punchTestLine(0));
            API_COLOR(col::text);
            API_CMD_TEXT(10, kInfoLine2, h, 0, punchTestLine(1));
            API_RESTORE_CONTEXT();
            return;
        }
#endif
        // right: the editing mode (Rec switches, UI v3 D), then the load status
        char right[140];
        const char* status = tidalEditorStatus();
        snprintf(right, sizeof right, "%s%s%s", ed && !ed->cursorMode() ? "tree mode" : "cursor mode",
                 status[0] ? "   " : "", status);
        if (ed) {
            if (tidalEditorStatusOpen()) {  // status (Shift+Master) in place of the cursor info
                char st[200];
                tidalEditorStatusSummary(st, sizeof st);
                API_COLOR(col::accent);
                API_CMD_TEXT(10, kInfoY, h, 0, st);
            } else {
                // cut short of the status on the right (Regular 12: <= 8 px a glyph)
                const int statusW = ((int)strlen(right) + 4) * 8;
                API_SCISSOR_XY(0, kInfoY - 4);
                API_SCISSOR_SIZE(800 - 10 - statusW > 100 ? 800 - 10 - statusW : 100, 20);
                API_COLOR(col::dim);
                API_CMD_TEXT(10, kInfoY, h, 0, infoLine(*ed).c_str());
                API_SCISSOR_XY(0, 0);
                API_SCISSOR_SIZE(800, 480);
            }
            API_COLOR(ed->messageIsError() ? col::err : col::text);
            API_CMD_TEXT(10, kInfoLine2, h, 0, ed->message().c_str());
        }
        if (!tidalEditorStatusOpen()) {
            API_COLOR(col::dim);
            API_CMD_TEXT(790, kInfoY, h, OPT_RIGHTX, right);
        }
        API_RESTORE_CONTEXT();
    }
};

// ---- menu overlay / keyboard screen ----------------------------------------------------
class TcMenuView : public TcControl
{
  public:
    explicit TcMenuView(strControlProperties* p) : TcControl(p, 1, 2) {}
    void update() override
    {
        const tc::Editor* ed = tidalEditorModel();
        if (!ed) return;
        API_SAVE_CONTEXT();
        if (ed->keyboardOpen()) drawKeyboard(*ed);
        else if (ed->menuOpen()) drawMenu(*ed);
        else if (ed->instrHeld()) drawBank(*ed);
        else if (gOffers.n) drawOffers(*ed);
        API_RESTORE_CONTEXT();
    }

  private:
    static void frame(int x, int y, int w, int h, uint32_t c)
    {
        rect(x, y, w, 1, c);
        rect(x, y + h - 1, w, 1, c);
        rect(x, y, 1, h, c);
        rect(x + w - 1, y, 1, h, c);
    }

    void drawMenu(const tc::Editor& ed)
    {
        const auto& m = ed.menu();
        const int mx = 420, my = 40, mw = 370, rows = 13, rh = 22;
        int first = ed.menuSel() - rows / 2;
        if (first > m.size() - rows) first = m.size() - rows;
        if (first < 0) first = 0;
        API_BEGIN(RECTS);
        rect(mx, my, mw, rows * rh + 34, 0x101216);
        frame(mx, my, mw, rows * rh + 34, col::accent);
        if (ed.menuSel() >= first && ed.menuSel() < first + rows)
            rect(mx + 2, my + 26 + (ed.menuSel() - first) * rh, mw - 4, rh, col::cursor);
        API_END();
        char title[96];
        snprintf(title, sizeof title, "%s  (%d/%d)", ed.menuTitle().c_str(), ed.menuSel() + 1, m.size());
        API_COLOR(col::accent);
        API_CMD_TEXT(mx + 10, my + 6, smallFont().handle, 0, title);
        for (int i = 0; i < rows && first + i < m.size(); i++) {
            const tc::MenuItem& it = m[first + i];
            API_COLOR(first + i == ed.menuSel() ? 0xFFFFFF : it.checked ? col::text : col::dim);
            API_CMD_TEXT(mx + 10, my + 28 + i * rh, codeFont().handle, 0, it.label.c_str());
        }
    }

    // Instrument held: the bank's slots, as the pads
    void drawBank(const tc::Editor& ed)
    {
        const int cellW = 66, cellH = 40, here = ed.cursorInstrument();
        API_BEGIN(RECTS);
        rect(0, kMapY, 800, 405 - kMapY, 0x101216);
        for (int i = 0; i < tc::kInstrumentSlots; i++) {
            const bool used = tc::controlCommand(ed, tc::padCtl(i), false).label.size() > 0;
            if (used)
                rect(4 + i % 12 * cellW, kMapY + 26 + i / 12 * (cellH + 2), cellW - 2, cellH, i == here ? col::cursorTok : col::current);
        }
        API_END();
        char t[64];
        snprintf(t, sizeof t, "Bank %c: Screen keys pick another, a pad puts its sound in", tc::bankLetter(ed.bank()));
        API_COLOR(col::accent);
        API_CMD_TEXT(10, kMapY + 6, smallFont().handle, 0, t);
        API_COLOR(col::text);
        for (int i = 0; i < tc::kInstrumentSlots; i++) {
            const tc::Str<24> name = tc::controlCommand(ed, tc::padCtl(i), false).label;
            for (int l = 0; l < 2 && l * 8 < name.size(); l++)
                API_CMD_TEXT(8 + i % 12 * cellW, kMapY + 31 + i / 12 * (cellH + 2) + l * 16, smallFont().handle, 0,
                             name.substr(l * 8, 8).c_str());
        }
    }

    void drawOffers(const tc::Editor& ed)
    {
        const OffersBox& o = gOffers;
        const int rh = lineH() + 2, sel = ed.menuSel() - o.top;
        if (o.top + o.n > ed.menu().size()) return;  // (a newer search: the next redraw places it)
        API_BEGIN(RECTS);
        rect(o.x, o.y, o.w, o.h, 0x101216);
        frame(o.x, o.y, o.w, o.h, 0xD9A8FF);
        if (sel >= 0 && sel < o.n) rect(o.x + 2, o.y + 2 + sel * rh, o.w - 4, rh, col::cursorTok);
        API_END();
        for (int i = 0; i < o.n; i++) {
            API_COLOR(i == sel ? 0xFFFFFF : col::text);
            API_CMD_TEXT(o.x + 6, o.y + 4 + i * rh, codeFont().handle, 0, ed.menu()[o.top + i].label.c_str());
        }
    }

    void drawKeyboard(const tc::Editor& ed)
    {
        const int kx = 20, ky = 40, kw = 760, kh = 330;
        const int fy = ky + 32, lh = lineH();
        const int gx = kx + 12, gy = fy + lh + 26, cellW = (kw - 24) / 12, cellH = 52;
        API_BEGIN(RECTS);
        rect(kx, ky, kw, kh, 0x101216);
        frame(kx, ky, kw, kh, col::accent);
        rect(kx + 12, fy, kw - 24, lh + 10, col::panel);
        rect(kx + 20 + (3 + ed.kbdPos()) * advance(), fy + 3, 2, lh + 4, col::accent);  // text cursor
        for (int k = 0; k < tc::kbd::kKeys; k++) {
            const int pad = tc::kbd::kKeyPad[k], r = pad / 12, c = pad % 12;
            const bool sel = k == ed.kbdSel(), on = k == tc::kbd::kKeyCaps && ed.kbdCaps();
            rect(gx + c * cellW, gy + r * cellH, tc::kbd::keyWidth(k) * cellW - 4, cellH - 4,
                 sel ? col::cursor : on ? 0x5A4A1E : col::current);
        }
        API_END();
        API_COLOR(col::accent);
        API_CMD_TEXT(kx + 12, ky + 8, smallFont().handle, 0, ed.kbdTitle().c_str());
        char field[160];
        snprintf(field, sizeof field, "-- %s", ed.kbdText().c_str());
        API_COLOR(col::text);
        API_CMD_TEXT(kx + 20, fy + 5, codeFont().handle, 0, field);
        for (int k = 0; k < tc::kbd::kKeys; k++) {
            const int pad = tc::kbd::kKeyPad[k], r = pad / 12, c = pad % 12;
            const int w = tc::kbd::keyWidth(k) * cellW - 4;
            const char ch = ed.kbdCaps() ? tc::kbd::kBig[k] : tc::kbd::kSmall[k];
            char label[8] = {ch, 0};
            if (k == tc::kbd::kKeyBackspace) snprintf(label, sizeof label, "Bksp");
            else if (k == tc::kbd::kKeyCaps) snprintf(label, sizeof label, "Caps");
            else if (k == tc::kbd::kKeySpace) snprintf(label, sizeof label, "Space");
            API_COLOR(k == ed.kbdSel() ? 0xFFFFFF : ed.kbdKeyOk(k) ? col::text : col::dim);
            API_CMD_TEXT(gx + c * cellW + w / 2, gy + r * cellH + (cellH - 4) / 2, smallFont().handle,
                         OPT_CENTER, label);
        }
    }
};

char gLabel[8][24];
bool gShiftShown = false;

// ---- pad lights (tc::padLight: the shared rules) ---------------------------------------
constexpr int kPads = tc::kPadCols * tc::kPadRows;
tc::PadLight gPadShown[kPads];
bool gPadsValid = false;

void setPad(int p, tc::PadLight l)
{
    const uint8_t front = mtConfig.values.padsLightFront, back = mtConfig.values.padsLightBack,
                  dim = mtConfig.values.padsLightBackDim;
    if (gPadsValid && gPadShown[p] == tc::PadLight::Blink) padsBacklight.stopBlink(p);  // ours only
    padsBacklight.setFrontLayer(0, 0, p);
    switch (l) {
        case tc::PadLight::Off: padsBacklight.setBackLayer(0, 0, p); break;
        case tc::PadLight::Dim: padsBacklight.setBackLayer(1, dim, p); break;
        case tc::PadLight::Back: padsBacklight.setBackLayer(1, back, p); break;
        case tc::PadLight::Front:
            padsBacklight.setBackLayer(0, 0, p);
            padsBacklight.setFrontLayer(1, front, p);
            break;
        case tc::PadLight::Blink:
            padsBacklight.setBackLayer(0, 0, p);
            padsBacklight.startBlink(front, p);
            break;
    }
    gPadShown[p] = l;
}

void updatePads(const tc::Editor& ed, bool shift)
{
    for (int p = 0; p < kPads; p++) {
        const tc::PadLight l = tc::padLight(ed, p, shift);
        if (!gPadsValid || l != gPadShown[p]) setPad(p, l);
    }
    gPadsValid = true;
}

void clearPads()
{
    if (!gPadsValid) return;
    for (int p = 0; p < kPads; p++)
        if (gPadShown[p] == tc::PadLight::Blink) padsBacklight.stopBlink(p);
    padsBacklight.clearGlobalPads(1, 1, 0);  // not its blink branch: it miscounts pads that don't blink
    gPadsValid = false;
}

bool shiftHeld() { return mtInterface.getPlatform()->getButtons()->isButtonPressed(interfaceButtonShift); }

uint32_t gInstrMs = 0;  // Instrument went down
uint32_t gSongMs = 0;   // Song went down (0: it isn't, or has acted)

// ---- input --------------------------------------------------------------------------------
// An Original Tracker control (the Control enum is the firmware's button
// order: interfaceButton0 .. interfaceButtonRight).
void handleControl(Control c, bool shift, uint8_t state)
{
    tc::Editor* ed = tidalEditorModel();
    if (!ed || c > Control::Right) return;
    uint8_t button = (uint8_t)c;
#ifdef TC_PUNCH_TEST
    if (c == Control::Perform) {
        if (state == buttonPress) punchTestToggle();
        return;
    }
    if (punchTestOpen() && (int)c < 8) {
        if (state == buttonPress || state == buttonRelease) punchTestKey((int)c, state == buttonPress);
        return;
    }
#endif
    if (state == buttonPress && tc::leavesPerform(*ed, c)) {  // closed, then what the key does anywhere else
        ed->perfKey(tc::kPerfClose, false);
        tidalEditorSetDirty();
    }
    if (c == Control::Master && shift) {  // the status view
        if (state == buttonPress) tidalEditorToggleStatus();
        return;
    }
    // keys that leave the editor: Params (the instrument parameters), Perform,
    // Master, the Sample keys, Config and File (Shift+Config = the block's
    // comment, Shift+File saves)
#ifndef TRACKER_MINI
    const bool perform = c == Control::Perform;  // (the Mini has no pads for it yet)
#else
    const bool perform = false;
#endif
    if (ed->performOpen() && c != Control::Shift && c != Control::Pattern) {  // no other screen from here
        if (state == buttonPress) tc::press(*ed, c, shift);
        tidalEditorSetDirty();
        return;
    }
    const bool leave = c == Control::Params || (c == Control::Perform && !perform) || c == Control::Master ||
                       (c >= Control::SmpLoad && c <= Control::SmpRec) ||
                       (c == Control::Config && !shift) || (c == Control::File && !shift);
    if (leave) {
        if (state == buttonPress) ed->instrCancel();
        // the sample screens start on the sound under the cursor
        if (state == buttonPress && (c == Control::Params || (c >= Control::SmpLoad && c <= Control::SmpRec))) {
            const int id = ed->cursorSound() ? banks::find(ed->cursorSound()) : -1;
            if (id >= 0) banks::setCurrent(id);
        }
        if (state == buttonPress) tidalEditorModule.eventFunct(eventSwitchModule, &tidalEditorModule, &button, 0);
        return;
    }
    if (c == Control::Shift) {
        tidalEditorSetDirty();  // the soft keys show the Shift functions
        return;
    }
    if (c == Control::Pattern || c == Control::Instr) {  // the modifiers act on press and release (RC14: was Play)
        if (state == buttonPress) tc::press(*ed, c, shift);
        if (state == buttonPress) gInstrMs = mtInterface.getPlatform()->getTimer()->millis();
        else if (state == buttonRelease) tc::release(*ed, c);
        tidalEditorSetDirty();
        return;
    }
#ifndef TRACKER_MINI
    // Song: a quick press is Launch, held it is the launch menu (update())
    if (c == Control::Song && !shift && !ed->menuOpen() && !ed->keyboardOpen() && !ed->playHeld()) {
        if (state == buttonPress) gSongMs = mtInterface.getPlatform()->getTimer()->millis() | 1;
        else if (state == buttonRelease && gSongMs) gSongMs = 0, ed->perfKey(tc::kPerfLaunch, false);
        tidalEditorSetDirty();
        return;
    }
#endif
    if (state != buttonPress) return;
    tc::press(*ed, c, shift);
    tidalEditorSetDirty();
}

void functButton(uint8_t button, uint8_t state)
{
    if (button > (uint8_t)Control::Right) return;
    if (state == buttonPress || state == buttonRelease) tidalMirrorKey(button, shiftHeld(), state == buttonPress);
    handleControl((Control)button, shiftHeld(), state);
}

#ifdef TRACKER_MINI
// ---- Tracker Mini: no pads, no jog wheel, Fn keys (tidal/editor/mini.h) ---------------------
tc::MiniInput gMini;

bool miniKeyOf(uint8_t button, tc::MiniKey& k)
{
    if (button <= interfaceButton7) {
        k = (tc::MiniKey)((int)tc::MiniKey::Screen0 + button);
        return true;
    }
    switch (button) {
        case interfaceButtonNote: k = tc::MiniKey::Note; return true;
        case interfaceButtonInstr: k = tc::MiniKey::Instr; return true;
        case interfaceButtonVol: k = tc::MiniKey::Fx1; return true;  // FX1
        case interfaceButtonFx: k = tc::MiniKey::Fx2; return true;   // FX2
        case interfaceButtonPlay: k = tc::MiniKey::Play; return true;
        case interfaceButtonCopy: k = tc::MiniKey::Copy; return true;
        case interfaceButtonInsert: k = tc::MiniKey::Insert; return true;
        case interfaceButtonUp: k = tc::MiniKey::Up; return true;
        case interfaceButtonDelete: k = tc::MiniKey::Delete; return true;
        case interfaceButtonRec: k = tc::MiniKey::Rec; return true;
        case interfaceButtonShift: k = tc::MiniKey::Shift; return true;
        case interfaceButtonLeft: k = tc::MiniKey::Left; return true;
        case interfaceButtonDown: k = tc::MiniKey::Down; return true;
        case interfaceButtonRight: k = tc::MiniKey::Right; return true;
        case interfaceButtonMiniMiddle: k = tc::MiniKey::Middle; return true;
        case interfaceButtonMiniMenu: k = tc::MiniKey::Menu; return true;
        case interfaceButtonMiniFn1: k = tc::MiniKey::Fn1; return true;
        case interfaceButtonMiniFn2: k = tc::MiniKey::Fn2; return true;
        case interfaceButtonMiniFn3: k = tc::MiniKey::Fn3; return true;
        case interfaceButtonMiniFn4: k = tc::MiniKey::Fn4; return true;
        default: return false;
    }
}

void runMiniTarget(const tc::MiniTarget& t, uint8_t state)
{
    tc::Editor* ed = tidalEditorModel();
    if (!ed) return;
    if (t.kind == tc::MiniTarget::ModuleMenu) {  // the stock module menu: hold, pick, release
        if (state == buttonPress) mtMenuPopup.showModulePopup(&tidalEditorModule);
        else if (state == buttonRelease) mtMenuPopup.hideModulePopup(&tidalEditorModule);
        return;
    }
    if (t.kind != tc::MiniTarget::Press) {
        tidalEditorSetDirty();  // note entry / its window / the bank: the soft keys change
        return;
    }
    if (tc::isPad(t.ctl)) {
        if (state == buttonRelease) tc::release(*ed, t.ctl);  // ends a held chord
        else tc::press(*ed, t.ctl, t.shift);
        tidalEditorSetDirty();
        return;
    }
    handleControl(t.ctl, t.shift, state);
}

void functMiniButton(uint8_t button, uint8_t state)
{
    tc::Editor* ed = tidalEditorModel();
    tc::MiniKey k;
    if (!ed || !miniKeyOf(button, k)) return;
    if (state == buttonPress) runMiniTarget(gMini.press(*ed, k, shiftHeld()), buttonPress);
    else if (state == buttonRelease) {
        const tc::MiniTarget t = gMini.release(k);
        if (t.late) runMiniTarget(t, buttonPress);
        runMiniTarget(t, buttonRelease);
    }
    // holds: the stock input turns the arrows' / Insert's / Delete's into repeated presses
}

// +1 / -1 / +10 / -10: the jog wheel, with Shift the stock master volume, as the stock keys;
// with Shift+Instrument held a sample's slices
void functMiniPlusMinus(uint8_t button, uint8_t state)
{
    if (state != buttonPress && state != buttonHold) return;
    const int step = button == interfaceButtonMiniPlus10 ? 10
                   : button == interfaceButtonMiniPlus1  ? 1
                   : button == interfaceButtonMiniMinus1 ? -1
                                                         : -10;
    const tc::Editor* ed = tidalEditorModel();
    if (!ed) return;
    using Does = tc::MiniInput::PlusMinus;
    const Does does = gMini.plusMinus(*ed, shiftHeld());
    if (does == Does::Volume) mtInterface.changeMasterVolume(step);
    else if (does != Does::Nothing) mtInterface.ip->processPotsInput(interfacePot0, step, state);
}
#endif

void functPads(uint8_t pad, uint8_t state, int16_t)
{
    tc::Editor* ed = tidalEditorModel();
    if (!ed || pad >= tc::kPadCols * tc::kPadRows) return;
    if (state == buttonPress || state == buttonRelease) tidalMirrorKey((uint8_t)tc::padCtl(pad), shiftHeld(), state == buttonPress);
    if (state == buttonRelease) {
        tc::release(*ed, tc::padCtl(pad));  // ends a held chord, a held move
        if (ed->performOpen()) tidalEditorSetDirty();
        return;
    }
    if (state != buttonPress) return;
    tc::press(*ed, tc::padCtl(pad), shiftHeld());
    tidalEditorSetDirty();
}

void functPot(int16_t value)
{
    tc::Editor* ed = tidalEditorModel();
    if (!ed || !value || ed->instrHeld()) return;
    tidalMirrorKey((uint8_t)Control::JogUp, shiftHeld(), value);
    // collected and applied once per main-loop pass (tidalEditorUpdate): a
    // fast spin ran up to 16 full edits per event and dropped audio
    // (1.0.0 device pass)
    tidalEditorJog(value, shiftHeld());
}

}  // namespace

void cTidalEditorModule::start([[maybe_unused]] uint32_t from)  // 1 / 2: Perform / Song was pressed on another screen
{
    moduleRefresh = 1;
    tidalEditorSetShown(true);
#ifndef TRACKER_MINI
    if (tc::Editor* ed = tidalEditorModel(); ed && from) {
        if (ed->menuOpen()) ed->act(tc::Action::Cancel);  // (left open by a key that shows another screen)
        // Song still down: a quick press or held, as in the code
        if (from == 2 && mtInterface.getPlatform()->getButtons()->isButtonPressed(interfaceButtonSong))
            gSongMs = mtInterface.getPlatform()->getTimer()->millis() | 1;
        else ed->perfKey(from == 2 ? tc::kPerfLaunch : tc::kPerfToggle, false);
    }
    for (uint8_t b = 0; b <= (uint8_t)Control::Right; b++) ip->setButtonObj(b, functButton);
    ip->setPadsGlobal(functPads);
#else
    // every Mini key goes through tidal/editor/mini.h; the Fn keys and
    // +1 / -1 / +10 / -10 too (the stock ones are restored in stop())
    for (uint8_t b = 0; b <= interfaceButtonMiniFn4; b++) {
        tc::MiniKey k;
        if (miniKeyOf(b, k)) ip->setButtonObj(b, functMiniButton);
    }
    gMini.release(tc::MiniKey::Instr);  // its release may have gone to another screen
    for (uint8_t b : {interfaceButtonMiniPlus10, interfaceButtonMiniPlus1, interfaceButtonMiniMinus1, interfaceButtonMiniMinus10})
        ip->setButtonObj(b, functMiniPlusMinus);
#endif
    ip->setPotObj(interfacePot0, functPot, false);
    titleBar->hide();  // no title bar: more room for the code (UI notes, Editor14)
    forceAll_ = true;  // every control once
    display.refreshControl(bg_);
    tidalEditorSetDirty();
    redraw();
}

void cTidalEditorModule::stop()
{
    moduleRefresh = 0;
    tidalEditorSetShown(false);
    if (tc::Editor* ed = tidalEditorModel()) ed->instrCancel();
    gSongMs = 0;
#ifdef TRACKER_MINI
    mtInterface.initSpecialMiniTrackerButtons();  // the stock Fn / +-1 / +-10 keys for the other modules
#endif
    clearPads();
    display.setControlHide(code_);
    if (codeBg_ >= 0) display.setControlHide(codeBg_);
    display.setControlHide(side_);
    display.setControlHide(menu_);
}

void cTidalEditorModule::update()
{
    if (!moduleRefresh) return;
    const uint32_t ms = mtInterface.getPlatform()->getTimer()->millis();
    const bool shift = shiftHeld();
    if (shift != gShiftShown) tidalEditorSetDirty();
    if (tidalEditorStatusOpen() && ms - lastStatusMs_ >= 250) {  // live numbers
        lastStatusMs_ = ms;
        tidalEditorSetDirty();
    }
    tc::Editor* held = tidalEditorModel();
    if (held && held->instrHeld() && ms - gInstrMs >= 400) held->instrLooked();  // letting go does nothing then
    if (gSongMs && ms - gSongMs >= 350 && ms - gSongMs < 0x80000000) {
        gSongMs = 0;
        if (held) tc::press(*held, Control::Song, false);
        tidalEditorSetDirty();
    }
    if (tidalEditorTakeFindSound()) {
        uint8_t button = (uint8_t)Control::SmpLoad;
        eventFunct(eventSwitchModule, this, &button, 0);
        return;
    }
    if (ms - lastDrawMs_ < 30) return;  // at most ~33 redraws a second (one display frame each)
    if (tidalEditorTakeDirty()) {
        lastDrawMs_ = lastLitMs_ = ms;
        tidalEditorTakeLitDirty();
        redraw();
        return;
    }
    // highlights only: just the code's background layer (a small list; the
    // text's list stays in RAM_G), at most ~25 times a second
    if (ms - lastLitMs_ >= 40 && tidalEditorTakeLitDirty()) {
        if (tidalEditorModel() && tidalEditorModel()->performOpen()) return;  // it shows no highlights
        lastDrawMs_ = lastLitMs_ = ms;
        const tc::CodeScreen& scr = tidalEditorLayout(geometry());
        display.setControlData(code_, (void*)&scr);
        if (codeBg_ >= 0) display.setControlData(codeBg_, (void*)&scr);
        display.refreshControl(codeBg_ >= 0 ? codeBg_ : code_);
        // the text too when a function's change went dim or back (every ...: at most a few times a cycle)
        const tc::Editor* ed = tidalEditorModel();
        if (ed && ed->fnDims() != fnDims_) {
            fnDims_ = ed->fnDims();
            codeHash_ = 0;  // drawn outside redraw()
            if (codeBg_ >= 0) display.refreshControl(code_);
        }
        display.synchronizeRefresh();
        tidalEditorLitQueued(ms);
    }
}

namespace {
// FNV-1a over a few inputs: a control's "what I show" fingerprint
struct Fnv {
    uint32_t h = 2166136261u;
    void bytes(const void* p, size_t n) {
        const uint8_t* b = static_cast<const uint8_t*>(p);
        for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    }
    void str(const char* s) { bytes(s, strlen(s) + 1); }
    void num(int v) { bytes(&v, sizeof v); }
};
}  // namespace

// Refresh only the controls whose content changed: the display works one
// step per main-loop pass (draw / copy a control, swap the frame), so a
// full redraw of the 13 controls took ~1 s while patterns played (RC5: the
// highlights stalled behind it, a menu's jog step waited for it).
void cTidalEditorModule::redraw()
{
    tc::Editor* ed = tidalEditorModel();
    const tc::CodeScreen& scr = tidalEditorLayout(geometry());
    placeOffers(ed, scr);
    if (ed) fnDims_ = ed->fnDims();
    const bool overlay = ed && (ed->menuOpen() || ed->keyboardOpen() || ed->instrHeld() || gOffers.n);
    const bool map = ed && ed->instrHeld();
    bool any = false;
    auto refresh = [&](hControl c) {
        display.refreshControl(c);
        any = true;
    };
    if (ed && ed->performOpen()) {
        struct Hash : tc::PerfCanvas {
            Fnv f;
            void rect(int x, int y, int w, int h, uint32_t c) override {
                f.num(x), f.num(y), f.num(w), f.num(h), f.num((int)c);
            }
            void text(int x, int y, const char* s, int n, uint32_t c, Style) override {
                f.num(x), f.num(y), f.num((int)c), f.bytes(s, (size_t)n);
            }
        } t, b;
        tc::drawPerform(*ed, b, tc::PerfPart::Rects, advance(), lineH());
        tc::drawPerform(*ed, t, tc::PerfPart::Top, advance(), lineH());
        tc::drawPerform(*ed, t, tc::PerfPart::Grid, advance(), lineH());
        display.setControlShow(code_);
        if (codeBg_ >= 0) display.setControlShow(codeBg_);
        if (forceAll_ || t.f.h != codeHash_) codeHash_ = t.f.h, refresh(code_);
        if (codeBg_ >= 0 && (forceAll_ || b.f.h != codeBgHash_)) codeBgHash_ = b.f.h, refresh(codeBg_);
    } else {  // the code view: text and backgrounds apart (budgets depend on an open overlay)
        tc::pauseWork();
        Fnv t, b;
        t.num(scr.n);
        t.num(scr.scroll);
        t.num(overlay | map << 1);
        t.bytes(&gOffers, sizeof gOffers);  // no glyphs under the suggestions
        b.num(scr.n);
        b.num(scr.scroll);
        b.num(scr.contentH);
        b.num(scr.flash.on | scr.flash.ok << 1 | scr.flash.y << 2 | scr.flash.h << 12);
        b.num(overlay | map << 1);
        b.bytes(&gOffers, sizeof gOffers);
        b.num(scr.tokenMode);  // the cursor colour follows the mode
        for (int i = 0; i < scr.n; i++) {
            const tc::CodeLine& L = scr.line[i];
            t.num(L.y);
            t.num((int)L.kind | (int)L.dim << 16);
            b.num(L.y);
            b.num((int)L.kind | (int)L.bar << 8);
            for (int k = 0; k < L.n; k++) {  // text: character, style, white when selected; backgrounds: the flags
                const tc::CodeCell& c = L.cell[k];
                t.num((c.flags & tc::kCellDim) ? 1 : 0);
                t.num((uint32_t)(uint8_t)c.ch | (uint32_t)c.style << 8 | (uint32_t)(c.flags & (tc::kCellSel | tc::kCellHold | tc::kCellField)) << 16 |
                      (uint32_t)L.col[k] << 24);
                b.num((uint32_t)c.flags | (uint32_t)L.col[k] << 16);
            }
        }
        display.setControlData(code_, (void*)&scr);
        display.setControlShow(code_);
        if (codeBg_ >= 0) {
            display.setControlData(codeBg_, (void*)&scr);
            display.setControlShow(codeBg_);
        }
        const bool bgApart = codeBg_ >= 0;  // else the text control draws the backgrounds too
        if (forceAll_ || t.h != codeHash_ || (!bgApart && b.h != codeBgHash_)) {
            codeHash_ = t.h;
            refresh(code_);
        }
        if (forceAll_ || b.h != codeBgHash_) {
            codeBgHash_ = b.h;
            if (bgApart) refresh(codeBg_);
        }
    }
    tc::pauseWork();
    {  // the info box
        Fnv f;
        if (ed) {
            f.str(infoLine(*ed).c_str());
            f.str(ed->message().c_str());
            f.num(ed->messageIsError());
            f.num(ed->cursorMode());
        }
        f.num(tidalEditorStatusOpen());
#ifdef TC_PUNCH_TEST
        f.num(punchTestOpen());
        f.str(punchTestLine(0));
        f.str(punchTestLine(1));
#endif
        if (tidalEditorStatusOpen()) {
            char st[200];
            tidalEditorStatusSummary(st, sizeof st);
            f.str(st);
        } else {
            f.str(tidalEditorStatus());
        }
        display.setControlShow(side_);
        if (forceAll_ || f.h != sideHash_) {
            sideHash_ = f.h;
            refresh(side_);
        }
    }
    if (overlay) {  // the menu / keyboard
        Fnv f;
        f.num(ed->menuOpen() | (map ? 2 + ed->bank() : 0) << 1);
        f.num(ed->cursorInstrument());
        f.bytes(&gOffers, sizeof gOffers);
        for (int i = 0; i < gOffers.n; i++) f.str(ed->menu()[gOffers.top + i].label.c_str());
        f.str(ed->menuTitle().c_str());
        f.num(ed->menuSel());
        f.num(ed->menu().size());
        f.num(ed->keyboardOpen());
        f.str(ed->kbdText().c_str());
        f.num(ed->kbdPos() | ed->kbdSel() << 8 | (int)ed->kbdCaps() << 16);
        display.setControlShow(menu_);
        if (forceAll_ || !menuShown_ || f.h != menuHash_) {
            menuHash_ = f.h;
            refresh(menu_);
        }
        menuShown_ = true;
    } else if (menuShown_ || forceAll_) {
        display.setControlHide(menu_);
        menuShown_ = false;
        display.forceAppedStage();  // a frame without it (hiding alone draws nothing)
    }
    gShiftShown = shiftHeld();
#ifndef TRACKER_MINI
    if (ed) updatePads(*ed, gShiftShown);
#endif
    tc::pauseWork();
    for (int i = 0; i < 8; i++) {
        gLabel[i][0] = 0;
        if (ed) {
#ifndef TRACKER_MINI
            const Control sk = (Control)i;
            const bool sh = gShiftShown;
#else
            const Control sk = gMini.screenControl(*ed, i, gShiftShown);  // a pad in note entry
            const bool sh = gMini.screenShift(*ed, gShiftShown);
#endif
            const tc::Command k = tc::controlCommand(*ed, sk, sh);
            snprintf(gLabel[i], sizeof gLabel[i], "%s", k.label.c_str());
        }
#ifdef TC_PUNCH_TEST
        if (punchTestOpen()) snprintf(gLabel[i], sizeof gLabel[i], "%s", punchTestLabel(i));
#endif
        Fnv f;
        f.str(gLabel[i]);
        if (forceAll_ || f.h != labelHash_[i]) {
            labelHash_[i] = f.h;
            display.setControlText(label_[i], gLabel[i]);
            refresh(label_[i]);
        }
    }
    forceAll_ = false;
    if (any) display.synchronizeRefresh();
}

void cTidalEditorModule::initDisplayControls()
{
    strControlProperties prop;
    for (uint8_t i = 0; i < 8; i++) {
        prop.colors = display.getTheme().activeLabelsColors;
        prop.text = (char*)"";
        prop.style = (controlStyleShow | controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        prop.x = (800 / 8) * i + (800 / 16);
        prop.y = kKeysY;
        prop.w = 800 / 8 - 6;
        prop.h = kKeysH;
        prop.value = 0;
        label_[i] = display.createControl<cLabel>(&prop);
    }
    strControlProperties p2;
    p2.value = 255;
    p2.style = controlStyleNoTransparency | controlStyleShow;
    p2.x = 0;
    p2.w = 800;
    p2.y = kKeysY;
    p2.h = 480 - kKeysY;
    bg_ = display.createControl<cBgLabel>(&p2);

    // the display draws lower-numbered controls last (on top): the overlay
    // is created first so it covers the code (Editor1 drew it underneath)
    strControlProperties p3;
    p3.style = 0;
    menu_ = display.createControl<TcMenuView>(&p3);
    p3.style = controlStyleShow;
    code_ = display.createControl<TcCodeView>(&p3);
    codeBg_ = display.createControl<TcCodeBg>(&p3);  // after the text: drawn under it
    side_ = display.createControl<TcSideView>(&p3);
}

void cTidalEditorModule::destroyDisplayControls() {}
#endif
