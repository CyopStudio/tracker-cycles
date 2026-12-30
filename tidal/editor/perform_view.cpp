// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode's screen (perform.h): the tracks that are in with their moves
// in the colour of their When, the 48 moves as the pads lie, the Whens.
#include "editor_impl.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {
namespace {

constexpr uint32_t kPvPanel = 0x1F2228, kPvLine = 0x16181C, kPvText = 0xD8DCE2, kPvDim = 0x6E7580, kPvOk = 0x7BD88F,
                   kPvFn = 0x79B8FF, kPvNum = 0xFFB86B, kPvWord = 0x9FE08F, kPvNext = 0xFF9F1C;
constexpr int kPvCodeY = 32, kPvLines = 6, kPvHeadY = 167, kPvColW = 66, kPvGridX = 4, kPvWhenY = 366, kPvWhenH = 28;

uint32_t dark(uint32_t c) { return c >> 2 & 0x3F3F3F; }

// The code, wrapped by words; the moves in boxes
struct PvCode {
    PerfCanvas& cv;
    const bool rects;
    const int adv, lineH, cols;
    int line = 0, col = 0, last = 0;  // last: the first line this track can't use
    bool str = false, fresh = false;  // in a string; at a wrapped line's start
    void word(const char* s, int n, uint32_t box) {
        if (col + n > cols && !fresh) line++, col = 5, fresh = true;
        if (line >= last) return;
        if (n > cols - col) n = cols - col;
        const int x = 14 + col * adv, y = kPvCodeY + line * lineH;
        if (box) {
            if (rects) cv.rect(x - 2, y - 1, n * adv + 4, lineH - 2, dark(box));
            else cv.text(x, y, s, n, box, PerfCanvas::Code);
        } else if (!rects) {
            for (int i = 0; i < n;) {  // runs of a colour: strings, numbers, names, the rest
                const int a = i;
                const auto kind = [&](char c) { return chAlnum(c) || c == '.' ? 1 : 0; };
                uint32_t c = kPvText;
                if (str || s[i] == '"') {
                    if (!str) i++, str = true;
                    while (i < n && s[i] != '"') i++;
                    if (i < n) i++, str = false;
                    c = kPvWord;
                } else {
                    const int k = kind(s[i]);
                    if (k) c = s[i] >= '0' && s[i] <= '9' ? kPvNum : kPvFn;
                    while (i < n && s[i] != '"' && kind(s[i]) == k) i++;
                }
                cv.text(x + a * adv, y, s + a, i - a, c, PerfCanvas::Code);
            }
        }
        col += n;
        fresh = false;
    }
    void code(const char* s) {  // the track's own
        while (*s) {
            int n = 0;
            while (s[n] && !chSpace(s[n])) n++;
            if (n) word(s, n, 0);
            s += n;
            while (chSpace(*s)) s++, col += !fresh;
        }
    }
};

void small(PerfCanvas& cv, int x, int y, const char* s, uint32_t c, PerfCanvas::Style st = PerfCanvas::Small) {
    cv.text(x, y, s, (int)strlen(s), c, st);
}

void drawTracks(const Editor& ed, PerfCanvas& cv, bool rects, int adv, int lineH) {
    int in = 0, k = 0;
    for (int s = 0; s < kSlots; s++) in += ed.perfIn(s);
    if (!in) {
        if (!rects) small(cv, 14, kPvCodeY, "no track is in: the screen keys pick d1-d8, with Shift m1-m8", kPvDim);
        return;
    }
    PvCode c{cv, rects, adv, lineH, (784 - 14) / adv};
    const Program& p = ed.prog();
    for (int s = 0; s < kSlots && c.line < kPvLines; s++) {
        if (!ed.perfIn(s)) continue;
        const int share = (kPvLines - c.line) / (in - k++);
        c.last = c.line + (share > 1 ? share : 1);
        c.col = 0;
        c.str = false;
        const Text name = slotName(s);
        c.word(name.c_str(), name.size(), 0);
        c.code(" $ ");
        int8_t cols[kPerfCols];
        const int n = perfByOrder(ed.perfMoves(), s, cols);
        bool suffix;
        for (int i = n - 1; i >= 0; i--) {
            const PerfMove& m = ed.perfMoves()[cols[i]];
            const char* f = perfCode(cols[i], m, suffix);
            if (suffix) continue;
            c.word(f, (int)strlen(f), kPerfWhenColour[m.when]);
            c.code(" $ ");
        }
        char buf[361];
        buf[0] = 0;
        const uint16_t b = ed.playingBlock(s);
        Renderer r(buf, sizeof buf);
        if (b && p.at(b).first) r.expr(p, p.at(b).first);
        c.code(b ? buf : "(its code is on another page)");
        for (int i = 0; i < n; i++) {
            const PerfMove& m = ed.perfMoves()[cols[i]];
            const char* f = perfCode(cols[i], m, suffix);
            if (!suffix) continue;
            c.code(" ");
            c.word(f, (int)strlen(f), kPerfWhenColour[m.when]);
        }
        if (++c.line > c.last) c.line = c.last;
    }
}

}  // namespace

void drawPerform(const Editor& ed, PerfCanvas& cv, PerfPart part, int adv, int lineH) {
    const PerfMove *on = ed.perfMoves(), *next = ed.perfPrepared();
    const int bar = ed.perfBar();
    const bool launch = ed.launchOpen();  // no code above it: taller pads
    const int headY = launch ? 32 : kPvHeadY, gridY = headY + 20, rowH = launch ? 77 : 43;
    // a Launch pad's colour, by LaunchCell
    static const uint32_t kCell[] = {kPvPanel, kPvPanel, 0x2A2D34, 0x34465A, kPvNext, kPvOk};
    Str<24> name;
    if (part == PerfPart::Rects) {
        cv.rect(0, 0, 800, 26, kPvPanel);
        for (int i = 0; i < 4 && bar >= 0; i++) cv.rect(710 + i * 20, 9, 16, 8, i <= bar ? kPvOk : 0x3A3F48);
        if (!launch) drawTracks(ed, cv, true, adv, lineH);
        cv.rect(kPvGridX, headY, kPerfCols * kPvColW - 2, 18, kPvPanel);
        cv.rect(kPvGridX, gridY, kPerfCols * kPvColW - 2, kPerfRows * rowH - 2, kPvPanel);
        for (int i = 0; launch && i < kPerfCols * kPerfRows; i++) {
            const LaunchCell l = ed.launchCell(i, name);
            if (l > LaunchCell::Off)
                cv.rect(kPvGridX + i % kPerfCols * kPvColW, gridY + i / kPerfCols * rowH, kPvColW - 2, rowH - 2, kCell[(int)l]);
        }
        for (int c = 1; c < kPerfCols; c++)
            cv.rect(kPvGridX + c * kPvColW - 2, headY, 2, 20 + kPerfRows * rowH, kPvLine);
        for (int r = 1; r < kPerfRows; r++) cv.rect(kPvGridX, gridY + r * rowH - 2, kPerfCols * kPvColW, 2, kPvLine);
        for (int c = 0; !launch && c < kPerfCols; c++)
            for (const PerfMove* m : {next + c, on + c}) {  // prepared: a frame's worth of orange, on: its When
                if (!m->on()) continue;
                const int x = kPvGridX + c * kPvColW, y = gridY + m->row * rowH;
                cv.rect(x, y, kPvColW - 2, rowH - 2, m == next + c ? kPvNext : kPerfWhenColour[m->when]);
                if (m == next + c) cv.rect(x + 2, y + 2, kPvColW - 6, rowH - 6, dark(kPvNext));
            }
        for (int w = 0; w < kPerfWhens; w++)
            cv.rect(60 + w * 130, kPvWhenY, 124, kPvWhenH, w == ed.perfWhen() ? kPerfWhenColour[w] : dark(kPerfWhenColour[w]));
        return;
    }
    if (part == PerfPart::Top) {
        small(cv, 14, 6, "Moves", launch ? kPvDim : kPvText);
        small(cv, 74, 6, "Launch", launch ? kPvText : kPvDim);
        int queued;
        const int wait = ed.launchWait(queued);
        if (queued) small(cv, 400, 6, name.printf("%d queued, in %d", queued, wait).c_str(), kPvNext);
        if (ed.launchSaving()) small(cv, 180, 6, "SAVE: pick a snap pad", kPvNext);
        if (bar >= 0) {
            Label b;
            small(cv, 620, 6, b.printf("bar %d of 4", bar + 1).c_str(), kPvDim);
        }
        small(cv, 14, kPvWhenY + 7, "When", kPvDim);
        for (int w = 0; w < kPerfWhens; w++)
            small(cv, 60 + w * 130 + 62, kPvWhenY + kPvWhenH / 2, launch ? launchWhenName(w) : perfWhenName(w), w == ed.perfWhen() ? kPvLine : kPerfWhenColour[w],
                  PerfCanvas::Centre);
        if (ed.perfDropping()) small(cv, 590, kPvWhenY + 7, "DROP on the next bar", kPvNext);
        if (!launch) drawTracks(ed, cv, false, adv, lineH);
        return;
    }
    for (int c = 0; c < kPerfCols; c++) {
        const int x = kPvGridX + c * kPvColW + (kPvColW - 2) / 2;
        if (launch) {
            if (c < kSampleSlots) name = slotName(c + (ed.launchMidi() ? kSampleSlots : 0));
            else name = c == kSampleSlots ? "page" : "";
        }
        small(cv, x, headY + 9, launch ? name.c_str() : perfColumn(c), kPvText, PerfCanvas::Centre);
        for (int r = 0; r < kPerfRows; r++) {
            const int y = gridY + r * rowH + (rowH - 2) / 2;
            if (launch) {
                const LaunchCell l = ed.launchCell(r * kPerfCols + c, name);
                name.resize(9);
                if (l != LaunchCell::None)
                    small(cv, x, y, name.c_str(), l >= LaunchCell::Queued ? kPvLine : l == LaunchCell::Ready ? kPvText : kPvDim,
                          PerfCanvas::Centre);
                continue;
            }
            const bool is = on[c].row == r, soon = !is && next[c].row == r;
            const char* l = perfLabel(c, r, is ? on + c : soon ? next + c : nullptr);
            small(cv, x, y, l, is ? kPvLine : soon ? kPvNext : kPvText,
                  PerfCanvas::Centre);
        }
    }
}

}  // namespace tc
TC_COLD_END
