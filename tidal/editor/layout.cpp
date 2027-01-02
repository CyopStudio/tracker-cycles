// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See layout.h. The rules are the prototype view's (tidal/host/view.cpp
// before step 3), unchanged: blocks in file order with setcps first and an
// empty current slot's hint last; wrapping at spaces with continuation lines
// indented by 4; the current block scrolled into view by its pixel height.
#include "layout.h"
#include "../core/engine.h"
#include "../core/sample_pool.h"
#include "wrap.h"

#include <stdio.h>
#include <string.h>

namespace tc {

void (*betweenWork)() = nullptr;

namespace {

constexpr uint32_t kSpansClean = 0x5C1EA9u;

// A fingerprint of n's subtree: what its rendering (so its height) depends on.
uint32_t nodeHash(const Program& p, uint16_t n, uint32_t h) {
    if (!n) return h;
    const Node& x = p.at(n);
    auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
    mix((uint32_t)x.kind | (uint32_t)x.flags << 8);
    mix(x.a);
    mix(x.b);
    if (const int i = encoderOf(p, n); i >= 0) {  // E1(4): where it stands
        uint32_t v[3];
        const EncoderState& e = gEncoders[i];
        memcpy(v, e.turned && !e.atStart ? &e.pos : &e.start, 4);
        v[1] = (uint32_t)e.hi ^ (uint32_t)e.lo << 16;
        v[2] = (uint32_t)((e.turned && !e.atStart) || e.ownStart);
        for (uint32_t k : v) mix(k);
    }
    if (x.kind == Kind::MWord || x.kind == Kind::MChord)  // string ids: their text
        for (const char* c = p.str((int)x.a); c && *c; c++) mix((uint8_t)*c);
    for (uint16_t c = x.first; c; c = p.at(c).next) h = nodeHash(p, c, h);
    mix(0xFFu);  // end of children
    return h;
}

// Zero the spans of n's subtree (what the renderer wrote for one block).
void clearSpans(const Program& p, uint16_t n, LayoutScratch& s) {
    if (!n) return;
    s.spans[n] = Span{0, 0};
    for (uint16_t c = p.at(n).first; c; c = p.at(c).next) clearSpans(p, c, s);
}

bool styleOf(Kind k, CodeStyle& st) {
    switch (k) {
        case Kind::Fn: st = CodeStyle::Fn; return true;
        case Kind::Num:
        case Kind::MNum: st = CodeStyle::Num; return true;
        case Kind::MWord:
        case Kind::MNote:
        case Kind::MChord:
        case Kind::MBool: st = CodeStyle::Word; return true;
        case Kind::Mini: st = CodeStyle::Quote; return true;
        case Kind::Hole: st = CodeStyle::Hole; return true;
        default: return false;
    }
}

void paint(const Program& p, uint16_t idx, LayoutScratch& s, int n) {
    const Node& nd = p.at(idx);
    CodeStyle st;
    const Span& sp = s.spans[idx];
    if (styleOf(nd.kind, st) && sp.end > sp.start) {
        if (nd.kind == Kind::Mini) {  // only the quote characters
            if (sp.start < n) s.style[sp.start] = st;
            if (sp.end >= 1 && sp.end - 1 < n) s.style[sp.end - 1] = st;
        } else {
            if (encoderOf(p, idx) >= 0) st = CodeStyle::Encoder;
            for (int i = sp.start; i < sp.end && i < n; i++) s.style[i] = st;
        }
    }
    for (uint16_t ch = nd.first; ch; ch = p.at(ch).next) paint(p, ch, s, n);
}

// every, sometimes ...: the word while it does something, and its change
// (with its brackets) dim while it doesn't.
void paintFns(const Editor& ed, int slot, double now, LayoutScratch& s, int n) {
    const Program& p = ed.prog();
    for (int pass = 0; pass < 2; pass++)  // the dimmed parts last: a function in one doesn't light
        for (const Editor::FnLit& l : ed.fnLits()) {
            if ((slot != kLetSlot && l.slot != slot) || p.at(l.node).kind != Kind::Fn) continue;
            const int arg = condFn((int)p.at(l.node).a).arg;
            const Editor::FnShow show = ed.fnShow(slot, l.node, now);
            if (arg < 0 || show == Editor::FnShow::None || (show == Editor::FnShow::Dim) != (pass == 1)) continue;
            uint16_t x = l.node;
            if (pass)
                for (int k = 0; k <= arg && x; k++) x = p.at(x).next;
            int a = s.spans[x].start, b = s.spans[x].end;
            if (!x || b <= a || b > n) continue;  // another block's
            if (pass && a > 0 && b < n && s.text[a - 1] == '(' && s.text[b] == ')') a--, b++;
            for (int i = a; i < b; i++) {
                if (pass) s.flags[i] = (uint16_t)((s.flags[i] & ~(kCellLit | kCellFade)) | kCellDim);
                else s.flags[i] |= show == Editor::FnShow::Lit ? kCellLit : kCellFade;
            }
        }
}

// The current block as the text being edited (free typing, editor_text.cpp):
// its characters and cursor; typing: also its styles, by what the characters
// are (there is no tree of it).
bool encoderAt(const char* t, int n) { return n >= 2 && t[0] == 'E' && t[1] >= '1' && t[1] <= '8' && (n == 2 || t[2] == '(' || t[2] == ' ' || t[2] == ')'); }
int typedText(const Editor& ed, bool cps, LayoutScratch& s, int n) {
    const int pre = ed.textPrefix().size(), size = ed.textSize();
    if (ed.textTyping() || cps) {
        n = pre + size;
        memcpy(s.text, ed.textPrefix().c_str(), (size_t)pre);
        memcpy(s.text + pre, ed.text(), (size_t)size);
        if (cps) s.text[n++] = ')';
        bool in = false;
        for (int i = 0; i < n; i++) s.style[i] = CodeStyle::Text, s.flags[i] = 0;
        for (int i = pre; i < pre + size;) {
            const char c = s.text[i];
            auto word = [&](int k) {
                const char d = s.text[k];
                return (d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z') || (d >= '0' && d <= '9') || d == '\'' || d == '_';
            };
            const bool digit = c >= '0' && c <= '9';
            if (c == '"') s.style[i++] = CodeStyle::Quote, in = !in;
            else if (!word(i)) i++;
            else for (const CodeStyle st = digit ? CodeStyle::Num : in ? CodeStyle::Word : encoderAt(s.text + i, pre + size - i) ? CodeStyle::Encoder : CodeStyle::Fn;
                      i < pre + size && (word(i) || (digit && s.text[i] == '.' && s.text[i + 1] != '.' && s.text[i + 1] != ' ')); i++)
                    s.style[i] = st;
        }
    }
    const int a = pre + (ed.textAnchor() < ed.textCaret() ? ed.textAnchor() : ed.textCaret());
    const int b = pre + (ed.textAnchor() < ed.textCaret() ? ed.textCaret() : ed.textAnchor());
    if (n < kLayoutText && !cps) s.text[n] = ' ', s.style[n] = CodeStyle::Text, s.flags[n] = 0, n++;  // the cursor behind the end
    int held, partner;
    if (ed.textAtHead() && !cps) {  // the block's own $ (a let's =)
        int d = pre - 1;
        while (d > 0 && s.text[d] == ' ') d--;
        s.flags[d] |= kCellSel;
    } else if (ed.textHeld(held, partner)) {
        s.flags[pre + held] |= kCellHold;
        s.flags[pre + partner] |= kCellPair;
    } else if (b > a) {
        for (int i = a; i < b && i < n; i++) s.flags[i] |= kCellSel;
        const int mate = b == a + 1 ? ed.partnerOf(a - pre) : -1;
        if (mate >= 0) s.flags[pre + mate] |= kCellPair;
    } else if (a < n) {
        s.flags[a] |= kCellGap;
    }
    for (int f = 0; f < ed.textFields(); f++) {
        int fa, fb;
        ed.textField(f, fa, fb);
        for (int i = pre + fa; i < pre + fb && i < n; i++) s.flags[i] |= kCellField;
    }
    int from;
    if (ed.typeOffers(from) && pre + from < n) s.flags[pre + from] |= kCellOffer;
    return n;
}

// The sounds a sample block names: missing ones red; returns whether one is
// still being loaded (the block is grey).
struct SoundPaint {
    const Editor& ed;
    uint16_t blk;
    LayoutScratch& s;
    int n;
    bool loading;
};
bool paintSounds(const Editor& ed, uint16_t blk, LayoutScratch& s, int n) {
    SoundPaint c{ed, blk, s, n, false};
    forEachSound(ed.prog(), blk, [](void* ctx, const Program& p, uint16_t node) {
        SoundPaint& c = *static_cast<SoundPaint*>(ctx);
        const EditorOutput::Sound st = c.ed.soundState(p.str((int)p.at(node).a));
        if (st == EditorOutput::Sound::Loading) c.loading = true;
        if (st != EditorOutput::Sound::Missing && st != EditorOutput::Sound::NoRoom) return;
        const Span& sp = c.s.spans[node];  // (0, 0: in a let's own code)
        for (int i = sp.start; i < sp.end && i < c.n; i++) c.s.style[i] = CodeStyle::SlotErr;
    }, &c);
    return c.loading;
}

// One block (or the setcps line) into s: text, styles, flags, rows /
// columns. Returns the character count; rows = wrapped line count.
int layoutText(const Editor& ed, uint16_t blk, bool cps, bool cur, bool lit, int slot, double now, int cols,
               LayoutScratch& s, int& rows, bool* waiting = nullptr) {
    pauseWork();
    const Program& p = ed.prog();
    if (s.clean != kSpansClean) {  // the first use (raw storage on the device)
        memset(s.spans, 0, sizeof s.spans);
        s.clean = kSpansClean;
        s.heightKey = 0;
        s.nKnown = 0;
        s.geomKey = 0;
        s.lastScroll = 0;
    }
    Renderer r(s.text, kLayoutText + 1, s.spans);
    r.setBreaks(true);
    s.text[0] = 0;
    int n = cps ? r.cps(p) : r.blockNode(p, blk);
    if (n > kLayoutText) n = kLayoutText;
    for (int i = 0; i < n; i++) {
        s.style[i] = CodeStyle::Text;
        s.flags[i] = 0;
    }
    paint(p, cps ? p.cpsExpr : blk, s, n);
    if (!cps && blk && slot != kLetSlot) {  // the block's "dN" (its first word) by the slot's state
        // dN's playing block (or its selected one when nothing plays) shows
        // the slot's state; dN's other blocks stay plain
        CodeStyle st = CodeStyle::Text;
        const uint16_t playing = ed.playingBlock(slot);
        if (!playing && ed.playsElsewhere(slot)) {  // another page's block plays on the slot
            if (blk == p.block[slot]) st = CodeStyle::SlotEdit;
        } else if (blk == playing || (!playing && blk == p.block[slot])) {
            switch (ed.slotState(slot)) {
                case SlotState::Playing: st = ed.muted(slot) ? CodeStyle::SlotMuted : CodeStyle::SlotPlay; break;
                case SlotState::Edited: st = CodeStyle::SlotEdit; break;
                case SlotState::Error: st = CodeStyle::SlotErr; break;
                default: break;
            }
            if (playing && ed.muted(slot)) st = CodeStyle::SlotMuted;
        }
        for (int i = 0; i < n && s.text[i] != ' '; i++) s.style[i] = st;
    }
    // (measuring its height doesn't ask for them)
    if (waiting) *waiting = !cps && blk && (slot == kLetSlot || slot < kSampleSlots) && paintSounds(ed, blk, s, n);
    if (lit) paintFns(ed, slot, now, s, n);
    if (lit)  // steps whose events sound now (only on the slot's playing block)
        for (const Editor::LitStep& l : ed.litSteps()) {
            if ((slot != kLetSlot && l.slot != slot) || !(l.on <= now && now < l.off) || !l.node || l.node >= kMaxNodes)
                continue;
            const Span& sp = s.spans[l.node];
            for (int i = sp.start; i < sp.end && i < n; i++) s.flags[i] |= kCellLit;
        }
    int ta, tb, pa, pb;
    int barAt;
    if (cur && ed.textShown()) {
        n = typedText(ed, cps, s, n);
    } else if (cur && !cps && ed.cursorBarChar(barAt)) {  // a bar: before the pattern / an operator / `$`
        if (barAt < n) s.flags[barAt] |= kCellGap;
    } else if (cur && !cps && ed.cursorTokenChars(ta, tb, pa, pb)) {  // just the bracket / quote / dN
        for (int i = ta; i < tb && i < n; i++) s.flags[i] |= kCellSel;
        for (int i = pa; i < pb && i < n; i++) s.flags[i] |= kCellPair;
    } else if (cur && !cps && ed.gapSeq()) {
        const uint16_t seq = ed.gapSeq();
        const int count = p.childCount(seq), pos = ed.gapPos();
        int gapAt = -1;
        if (pos < count) gapAt = s.spans[p.child(seq, pos)].start;
        else if (count) gapAt = s.spans[p.child(seq, count - 1)].end;
        if (gapAt >= 0 && gapAt < n) s.flags[gapAt] |= kCellGap;
    } else if (cur && !cps && ed.selFirst()) {  // a selected run of steps
        const int a = s.spans[ed.selFirst()].start, b = s.spans[ed.selLast()].end;
        for (int i = a; i < b && i < n; i++) s.flags[i] |= kCellSel;
    } else if (cur && !cps && ed.onOperator()) {  // just the operator's symbol, between its operands
        uint16_t l, r;
        if (ed.operatorSides(l, r))
            for (int i = s.spans[l].end; i < s.spans[r].start && i < n; i++)
                if (s.text[i] != ' ' && s.text[i] != '(' && s.text[i] != ')') s.flags[i] |= kCellSel;
    } else if (cur && ed.cursor()) {
        const Span& sp = s.spans[ed.cursor()];
        for (int i = sp.start; i < sp.end && i < n; i++) s.flags[i] |= kCellSel;
    }
    // wrap at spaces, continuation lines indented by 4; a line break (kBreak,
    // the renderer's "\n    ") starts a new row (wrap.h: cursor mode's rows too)
    TextWrap w(s.text, n, cols);
    for (int i = 0; i < n; i++) {
        int row, c;
        w.at(i, row, c);
        s.row[i] = (uint16_t)row;
        s.col[i] = (uint8_t)(c < 255 ? c : 255);
    }
    rows = w.rows();
    pauseWork();
    clearSpans(p, cps ? p.cpsExpr : blk, s);  // all zero again for the next block
    return n;
}

CodeLine* newLine(CodeScreen& out, int y, LineKind kind) {
    if (out.n >= kCodeLines) return nullptr;
    CodeLine& l = out.line[out.n++];
    l.y = (int16_t)y;
    l.n = 0;
    l.kind = kind;
    l.bar = LineBar::None;
    l.dim = false;
    return &l;
}

void setText(CodeLine& l, const char* t) {
    int n = 0;
    for (; t[n] && n < kCodeCols; n++) {
        l.cell[n].ch = t[n];
        l.cell[n].style = CodeStyle::Text;
        l.cell[n].flags = 0;
    }
    l.n = (uint8_t)(n < 255 ? n : 255);
}

struct BlockHeightCache {
    LayoutScratch::BlockHeight e[kMaxBlocks + 2];
    int n;
};

struct Row {
    uint16_t blk;  // 0 = setcps or the empty current slot
    int slot;
    int idx;  // list index (comments), -1 = the placeholder, -2 = setcps
};

}  // namespace

// Pages (and the lets page): a line of tabs at the top of the area, the
// shown one selected, the ones with a playing block green
static void pageTabs(const Editor& ed, const CodeGeometry& g, CodeScreen& out) {
    // the code's lines a line lower; a line cut by the top goes (it would be under the tabs)
    int w = 0;
    for (int i = 0; i < out.n; i++) {
        if (out.line[i].y < 0) continue;
        if (w != i) out.line[w] = out.line[i];
        out.line[w].y = (int16_t)(out.line[w].y + g.lineH);
        w++;
    }
    out.n = w;
    auto down = [&](int16_t& y, int16_t& h) {
        if (y < 0) h = (int16_t)(h + y), y = 0;
        y = (int16_t)(y + g.lineH);
    };
    if (out.box.on) down(out.box.y, out.box.h);
    if (out.flash.on) down(out.flash.y, out.flash.h);
    if (out.n >= kCodeLines) out.n = kCodeLines - 1;
    CodeLine* l = newLine(out, 0, LineKind::Code);
    // entries: "lets" (on the lets page), then the pages; the shown one first
    // in view when they don't all fit
    const int n = ed.pageCount() + (ed.letsPage() ? 1 : 0);
    auto name = [&](int e) { return ed.letsPage() ? (e == 0 ? "lets" : ed.pageName(e - 1)) : ed.pageName(e); };
    const int cur = ed.letsPage() ? 0 : ed.page();
    auto width = [&](int e) { return (int)strlen(name(e)) + 2; };
    int first = cur, used = width(cur);
    while (first > 0 && used + width(first - 1) <= g.cols) used += width(--first);
    int col = 0;
    for (int e = first; e < n && col < g.cols && col < kCodeCols; e++) {
        const char* t = name(e);
        const bool shown = e == cur;
        const bool playing = !(ed.letsPage() && e == 0) && ed.pagePlaying(ed.letsPage() ? e - 1 : e);
        const int len = (int)strlen(t);
        for (int k = -1; k <= len && col < g.cols && l->n < kCodeCols; k++, col++) {
            CodeCell& c = l->cell[l->n];
            c.ch = k < 0 || k == len ? ' ' : t[k];
            // playing: light text on solid green (1.1 notes: green text was hard to tell from grey)
            c.style = playing ? CodeStyle::Text : (shown ? CodeStyle::SlotEdit : CodeStyle::Text);
            c.flags = (uint8_t)((shown && k >= 0 && k < len ? kCellSel : 0) | (playing ? kCellPlayTab : 0));
            l->col[l->n++] = (uint8_t)col;
        }
    }
}

void layoutCode(const Editor& ed, double now, const CodeGeometry& gIn, CodeScreen& out, LayoutScratch& s) {
    // more than one page, or the lets page: the tabs take the top line
    const bool tabs = ed.pageCount() > 1 || ed.letsPage();
    CodeGeometry g = gIn;
    if (tabs) g.areaH -= g.lineH;
    const Program& p = ed.prog();
    out.n = 0;
    out.tokenMode = ed.cursorMode();
    out.box.on = false;
    out.flash.on = false;
    Row rows[kMaxBlocks + 2];
    int nrows = 0;
    // the empty placeholder (a slot with no block, a new dN block not started
    // yet, a deleted block's place) sits where the editor says
    const int empty = ed.emptyRowIndex();
    if (p.cpsExpr && !p.letView()) rows[nrows++] = Row{0, -1, -2};  // not on the lets page
    for (int i = 0; i < p.blockCount(); i++) {
        if (i == empty) rows[nrows++] = Row{0, ed.slot(), -1};
        rows[nrows++] = Row{p.blockAt(i), p.blockSlot(p.blockAt(i)), i};
    }
    if (empty >= p.blockCount()) rows[nrows++] = Row{0, ed.slot(), -1};
    const uint16_t curBlk = ed.onCps() || empty >= 0 ? 0xFFFF : p.block[ed.slot()];
    auto isCur = [&](const Row& rw) { return rw.idx == -2 ? ed.onCps() : rw.blk ? rw.blk == curBlk : empty >= 0; };
    // a let lights the steps any playing block plays from it
    auto litFor = [&](const Row& rw) { return rw.blk && (rw.slot == kLetSlot || rw.blk == ed.playingBlock(rw.slot)); };

    // heights (a layout pass per block), then the scroll; the heights only
    // change with the code, the rows or the geometry (not with highlights,
    // the flash or the cursor), so they're kept while those stay
    uint32_t key = 2166136261u;
    auto mix = [&](uint32_t v) { key = (key ^ v) * 16777619u; };
    mix(ed.changes());
    mix(ed.encodersMoved());
    mix(ed.textShown() ? ed.textVersion() + 1 : 0);
    mix((uint32_t)(empty + 1));
    mix((uint32_t)ed.slot());
    mix((uint32_t)nrows);
    mix((uint32_t)g.cols);
    mix((uint32_t)g.lineH);
    mix((uint32_t)g.blockGap);
    for (int k = 0; k < nrows; k++) mix(rows[k].blk);
    if (key == 0) key = 1;
    const bool haveHeights = s.clean == kSpansClean && s.heightKey == key && s.nHeights == nrows;
    // the code changed: blocks whose nodes / comment / dN are as before keep
    // their height (an edit touches one block); others are measured again
    const uint32_t geom = (uint32_t)g.cols | (uint32_t)g.lineH << 10 | (uint32_t)g.blockGap << 20;
    if (s.clean == kSpansClean && s.geomKey != geom) s.nKnown = 0;
    s.geomKey = geom;
    BlockHeightCache fresh;
    fresh.n = 0;
    int heights[kMaxBlocks + 2];
    int curY = 0, curH = 0, y = 0;
    for (int k = 0; k < nrows; k++) {
        const Row& rw = rows[k];
        int h;
        if (haveHeights) {
            h = s.heights[k];
        } else if (!rw.blk && rw.idx != -2) {
            h = g.lineH + g.blockGap;  // the empty placeholder
        } else {
            const uint16_t root = rw.idx == -2 ? p.cpsExpr : rw.blk;
            uint32_t hh = nodeHash(p, root, 2166136261u ^ (uint32_t)(rw.idx == -2));
            if (rw.idx >= 0)
                for (const char* c = p.blockComment(rw.idx); *c; c++) hh = (hh ^ (uint8_t)*c) * 16777619u;
            h = -1;
            const bool typed = isCur(rw) && ed.textShown();  // its height is its text's
            for (int i = 0; !typed && i < s.nKnown && h < 0; i++)
                if (s.known[i].blk == root && s.known[i].hash == hh) h = s.known[i].h;
            if (h < 0) {
                int lines = 1;
                layoutText(ed, rw.blk, rw.idx == -2, typed, false, rw.slot, now, g.cols, s, lines);
                const bool hasComment = rw.idx >= 0 && p.blockComment(rw.idx)[0];
                h = (hasComment ? g.lineH : 0) + lines * g.lineH + g.blockGap;
            }
            if (!typed && fresh.n < kMaxBlocks + 2) fresh.e[fresh.n++] = LayoutScratch::BlockHeight{root, hh, (int16_t)h};
        }
        if (!haveHeights) s.heights[k] = (int16_t)h;
        if (isCur(rw)) {
            curY = y;
            curH = h;
        }
        heights[k] = h;
        y += h;
    }
    if (!haveHeights) {
        s.heightKey = key;
        s.nHeights = nrows;
        for (int i = 0; i < fresh.n; i++) s.known[i] = fresh.e[i];
        s.nKnown = fresh.n;
    }
    // the scroll stays while the current block is in view; it moves only as
    // far as needed to bring it in (UI notes 2026-11-22: going up through
    // the blocks on screen moves the cursor, the page scrolls at its top).
    // A block taller than the area shows its end, as before.
    int scroll = s.clean == kSpansClean ? s.lastScroll : 0;
    if (curH >= g.areaH || curY + curH > scroll + g.areaH) scroll = curY + curH - g.areaH;
    else if (curY < scroll) scroll = curY;
    const int maxScroll = y > g.areaH ? y - g.areaH : 0;
    if (scroll > maxScroll) scroll = maxScroll;
    if (scroll < 0) scroll = 0;
    if (s.clean == kSpansClean) s.lastScroll = (int16_t)scroll;
    out.scroll = (int16_t)scroll;
    out.contentH = (int16_t)(y < 32767 ? y : 32767);

    // the lines of the blocks that reach the area
    y = -scroll;
    for (int k = 0; k < nrows; k++) {
        const Row& rw = rows[k];
        const int h = heights[k];
        const bool cur = isCur(rw);
        if (y + h >= 0 && y < g.areaH) {
            if (cur) out.box = CodeBox{true, (int16_t)y, (int16_t)h};
            if (rw.blk && rw.blk == ed.flashBlock() && ed.flashOn(now))
                out.flash = CodeFlash{true, ed.flashOk(), (int16_t)y, (int16_t)h};
            int yy = y;
            if (rw.idx >= 0 && p.blockComment(rw.idx)[0]) {
                if (CodeLine* l = newLine(out, yy, LineKind::Comment)) setText(*l, p.blockComment(rw.idx));
                yy += g.lineH;
            }
            if (!rw.blk && rw.idx != -2) {
                if (CodeLine* l = newLine(out, yy, LineKind::Hint)) {
                    char hint[64];
                    if (rw.slot == kLetSlot)
                        snprintf(hint, sizeof hint, "let   (empty: Instrument / Note / Screen 1-8 start a let)");
                    else
                        snprintf(hint, sizeof hint, "%c%d   (empty: Instrument / Note / Screen 1-8 start a block)",
                                 slotPrefix(rw.slot), slotNumber(rw.slot));
                    setText(*l, hint);
                    if (cur)  // the cursor is on this empty slot: "dN" selected
                        for (int i = 0; i < l->n && l->cell[i].ch != ' '; i++) l->cell[i].flags |= kCellSel;
                }
            } else {
                const bool cps = rw.idx == -2;
                int lines = 1;
                bool waiting = false;
                const int n = layoutText(ed, rw.blk, cps, cur, !cps && litFor(rw), rw.slot, now, g.cols, s, lines, &waiting);
                const bool selected = cps || p.block[rw.slot] == rw.blk;  // dN's selected alternative
                const LineBar bar = cps ? (ed.cpsSent() ? LineBar::CpsSent : LineBar::CpsEdited)
                                        : cur && ed.textTyping() && ed.textRefused() ? LineBar::Refused
                                        : cur && ed.textTyping() && !ed.textValid() ? LineBar::Typing
                                        : (rw.blk == ed.playingBlock(rw.slot) ? LineBar::Playing : LineBar::None);
                int i = 0;
                for (int r = 0; r < lines; r++) {
                    CodeLine* l = newLine(out, yy + r * g.lineH, cps ? LineKind::Cps : LineKind::Code);
                    if (!l) break;
                    l->bar = bar;
                    l->dim = !selected || waiting;
                    while (i < n && s.row[i] == r) {
                        if (l->n < kCodeCols) {
                            CodeCell& c = l->cell[l->n];
                            c.ch = s.text[i] == '\n' ? ' ' : s.text[i];
                            c.style = s.style[i];
                            c.flags = cps && !(cur && ed.textShown()) ? (uint8_t)(s.flags[i] & kCellSel) : s.flags[i];
                            l->col[l->n] = s.col[i];
                            l->n++;
                        }
                        i++;
                    }
                }
            }
        }
        y += h;
    }
    if (tabs) pageTabs(ed, gIn, out);
}

}  // namespace tc
