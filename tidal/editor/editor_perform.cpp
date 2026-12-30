// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode, Moves (perform.h, docs/tidal_perform.md): which moves are on,
// their code, and when the player gets it.
#include "editor_impl.h"
#include "../core/scheduler.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {

const uint32_t kPerfWhenColour[kPerfWhens] = {0x4FD1C5, 0xE6E29A, 0xC88BE0, 0x56CFE0};
const char* const kPerfWhenName[kPerfWhens] = {"always", "fill (last beat)", "every 4 bars", "sometimes 50%"};
const char* const kPerfColName[kPerfCols] = {"Repeat", "Loop", "Speed", "Turn", "Groove", "Thin",
                                             "Gate", "Echo", "Pitch", "Filter", "Crush", "Space"};

namespace {

// how the wheel steps a move's number
enum : uint8_t { kFixed, kCount, kEuclid, kShare, kAmount, kSemi, kTime, kRate, kCutoff };

struct PerfCell {
    const char* label;
    const char* code;  // @ = the number; from # or |: an operator, else a function
    int16_t v;         // the number: 1/10000 for the kinds with a point, else as it is
    uint8_t step;
};
constexpr PerfCell cell(const char* label, const char* code, float v, uint8_t step) {
    return PerfCell{label, code, (int16_t)(step >= kShare && step != kSemi && step != kCutoff ? v * 10000 + 0.5f : v), step};
}
const PerfCell kPerfCell[kPerfRows][kPerfCols] = {
    {cell("ply 2", "ply @", 2, kCount), cell("1/2", "linger @", 0.5f, kTime), cell("fast 2", "fast @", 2, kRate),
     cell("rev", "rev", 0, kFixed), cell("swing", "swingBy @ 4", 0.33f, kShare), cell("25%", "degradeBy @", 0.25f, kShare),
     cell("1 0", "mask \"1 0\"", 0, kFixed), cell("off 1/4", "off @ (|* gain 0.7)", 0.25f, kTime), cell("+12", "|+ n @", 12, kSemi),
     cell("4000", "# cutoff @", 4000, kCutoff), cell("8 bit", "# crush @", 8, kCount), cell("room .3", "# room @", 0.3f, kAmount)},
    {cell("ply 3", "ply @", 3, kCount), cell("1/4", "linger @", 0.25f, kTime), cell("slow 2", "slow @", 2, kRate),
     cell("palin.", "palindrome", 0, kFixed), cell("press", "press", 0, kFixed), cell("50%", "degradeBy @", 0.5f, kShare),
     cell("1110", "mask \"1 1 1 0\"", 0, kFixed), cell("off 1/8", "off @ (|* gain 0.7)", 0.125f, kTime), cell("-12", "|+ n @", -12, kSemi),
     cell("2000", "# cutoff @", 2000, kCutoff), cell("6 bit", "# crush @", 6, kCount), cell("room .9", "# room @", 0.9f, kAmount)},
    {cell("ply 4", "ply @", 4, kCount), cell("1/8", "linger @", 0.125f, kTime), cell("hurry 2", "hurry @", 2, kRate),
     cell("iter 4", "iter @", 4, kCount), cell("early", "(@ <~)", 0.125f, kTime), cell("75%", "degradeBy @", 0.75f, kShare),
     cell("3 of 8", "mask \"1(@,8)\"", 3, kEuclid), cell("echo 3", "echo 3 @ 0.7", 0.125f, kTime), cell("+7", "|+ n @", 7, kSemi),
     cell("900", "# cutoff @", 900, kCutoff), cell("4 bit", "# crush @", 4, kCount), cell("delay .4", "# delay @", 0.4f, kAmount)},
    {cell("ply 8", "ply @", 8, kCount), cell("1/16", "linger @", 0.0625f, kTime), cell("hurry .5", "hurry @", 0.5f, kRate),
     cell("brak", "brak", 0, kFixed), cell("late", "(@ ~>)", 0.125f, kTime), cell("90%", "degradeBy @", 0.9f, kShare),
     cell("5 of 8", "mask \"1(@,8)\"", 5, kEuclid), cell("stut 4", "stut 4 0.7 @", 0.0625f, kTime),
     cell("oct echo", "off @ (|+ n 12)", 0.125f, kTime),
     cell("300", "# cutoff @", 300, kCutoff), cell("3 bit", "# crush @", 3, kCount), cell("delay .8", "# delay @", 0.8f, kAmount)},
};
const uint16_t kPerfTimes[] = {625, 1250, 1875, 2500, 3750, 5000, 7500, 10000};
const uint16_t kPerfRates[] = {2500, 5000, 7500, 10000, 15000, 20000, 30000, 40000};
const uint16_t kPerfCuts[] = {100, 200, 300, 450, 600, 900, 1200, 1600, 2000, 3000, 4000, 6000, 8000, 12000};

const PerfCell& perfCell(int col, const PerfMove& m) { return kPerfCell[m.row][col]; }
// kShare, kAmount, kTime, kRate: 1/10000
bool perfPoint(uint8_t step) { return step >= kShare && step != kSemi && step != kCutoff; }

int32_t perfStep(uint8_t kind, int32_t v, int dir) {
    static const struct {
        int16_t step, lo, hi;
    } kLine[] = {{0, 0, 0}, {1, 1, 16}, {1, 1, 7}, {500, 500, 9500}, {500, 0, 10000}, {1, -36, 36}};
    if (kind == kFixed) return v;
    if (kind <= kSemi) {
        const auto& l = kLine[kind];
        const int32_t x = v + dir * l.step;
        return x < l.lo ? l.lo : x > l.hi ? l.hi : x;
    }
    const uint16_t* const l = kind == kTime ? kPerfTimes : kind == kRate ? kPerfRates : kPerfCuts;
    const int n = kind == kCutoff ? 14 : 8;
    for (int i = 0; i < n; i++) {  // the next one up / down
        const int32_t x = l[dir > 0 ? i : n - 1 - i];
        if (dir > 0 ? x > v : x < v) return x;
    }
    return v;
}

// a move's number as the code writes it: 4, 0.125
const char* perfNumber(const PerfCell& c, int32_t v) {
    static char r[12];
    if (v < 0) v = -v;  // (|- n 12)
    if (!perfPoint(c.step)) return snprintf(r, sizeof r, "%d", (int)v), r;
    int n = snprintf(r, sizeof r, "%d.%04d", (int)(v / 10000), (int)(v % 10000));
    while (r[n - 1] == '0') r[--n] = 0;
    if (r[n - 1] == '.') r[n - 1] = 0;
    return r;
}

}  // namespace

// The move as code: a function for `f $ x`, or (suffix) an operator with its
// right side for `x # cutoff 900`.
const char* perfCode(int col, const PerfMove& m, bool& suffix) {
    static char out[64];
    static const char* const kWhen[] = {"", "within (0.75, 1) ", "every 4 ", "sometimes "};
    const PerfCell& c = perfCell(col, m);
    const bool op = c.code[0] == '#' || c.code[0] == '|';
    suffix = op && !m.when;
    const bool paren = m.when && (op || (c.code[0] != '(' && strchr(c.code, ' ')));
    int n = snprintf(out, sizeof out, "%s%s", kWhen[m.when], paren ? "(" : "");
    for (const char* t = c.code; *t; t++) {
        if (*t == '@') n += snprintf(out + n, sizeof out - n, "%s", perfNumber(c, m.value));
        else out[n++] = *t == '+' && m.value < 0 ? '-' : *t;
    }
    if (paren) out[n++] = ')';
    out[n] = 0;
    return out;
}

const char* perfLabel(int col, int row, const PerfMove* m) {  // the pad's name; m: with the wheel's number
    const PerfCell& c = kPerfCell[row][col];
    if (!m || m->value == c.v) return c.label;
    static char out[12];
    if (c.step == kShare && col == 5) snprintf(out, sizeof out, "%d%%", (int)(m->value / 100));
    else snprintf(out, sizeof out, "%s%s", c.step != kSemi ? "" : m->value < 0 ? "-" : "+", perfNumber(c, m->value));
    return out;
}

// Columns a MIDI track leaves out: the Tracker's own filter and effects
static bool perfForSlot(int col, int slot) { return slot < kSampleSlots || col < 9; }

int perfByOrder(const PerfMove* mv, int slot, int8_t* cols) {  // the columns that are on, first pressed first
    int n = 0;
    for (int c = 0; c < kPerfCols; c++) {
        if (!mv[c].on() || !perfForSlot(c, slot)) continue;
        int k = n++;
        for (; k > 0 && mv[cols[k - 1]].order > mv[c].order; k--) cols[k] = cols[k - 1];
        cols[k] = (int8_t)c;
    }
    return n;
}

// All moves as one expression with `silence` in the track's place; "" if
// none is for this kind of track.
static Text perfExpr(const PerfMove* mv, int slot, bool voices) {
    int8_t cols[kPerfCols];
    const int n = perfByOrder(mv, slot, cols);
    Text out;
    int ring = 0;
    for (int i = n - 1; i >= 0; i--) {
        bool suffix;
        const char* f = perfCode(cols[i], mv[cols[i]], suffix);
        if (!suffix) out += f, out += " $ ";
        // echoes ring over the notes they repeat (an own `voices` wins)
        const int c = cols[i], need = c == 7 && mv[c].row >= 2 ? 3 : c == 7 || (c == 8 && mv[c].row == 3) ? 2 : 0;
        if (need > ring) ring = need;
    }
    if (!n) return out;
    out += "silence";
    for (int i = 0; i < n; i++) {
        bool suffix;
        const char* f = perfCode(cols[i], mv[cols[i]], suffix);
        if (suffix) out += " ", out += f;
    }
    if (voices && ring && slot < kSampleSlots) out += ring == 2 ? " |< voices 2" : " |< voices 3";
    return out;
}

bool Editor::perfAny(const PerfMove* mv) const {
    for (int c = 0; c < kPerfCols; c++)
        if (mv[c].on()) return true;
    return false;
}

// Give the player what changed, a punch per kind of track. A track with a
// switch still to come keeps its old state; the next poll tries again.
void Editor::perfSync() {
    perfSynced_ = perfNow_;
    perfLeft_ = false;
    if (!out_) return;
    for (int kind = 0; kind < 3; kind++) {  // off, the sample tracks, the MIDI tracks
        uint32_t mask = 0;
        Text code;
        if (kind) code = perfExpr(perfOn_, kind == 1 ? 0 : kSampleSlots, true);
        for (int s = 0; s < kSlots; s++) {
            const uint32_t bit = 1u << s;
            const bool in = (perfIn_ & bit) && !perfExpr(perfOn_, s, false).empty();
            const uint16_t ver = in ? perfVer_ : 0;
            if (perfApplied_[s] == ver) continue;
            if (in ? kind == (s < kSampleSlots ? 1 : 2) : kind == 0) mask |= bit;
        }
        if (!mask) continue;
        const uint32_t done = out_->punch(mask, code.c_str(), perfFrom_);
        for (int s = 0; s < kSlots; s++)
            if (done >> s & 1) perfApplied_[s] = kind ? perfVer_ : 0;
        perfLeft_ |= (mask & ~done) != 0;
    }
}

void Editor::perfChanged() {
    if (!++perfVer_) perfVer_ = 1;
    perfShown_++;
}

// The track plays something else now (or nothing): its moves are gone.
void Editor::perfForget(int s) {
    if (s < 0 || s >= kSlots) return;
    perfIn_ &= ~(1u << s);
    perfApplied_[s] = 0;
    perfShown_++;
}

// No move on, and none prepared either
void Editor::perfOff(bool prepared) {
    for (int c = 0; c < kPerfCols; c++) {
        perfOn_[c].row = perfHeld_[c].row = -1;
        if (prepared) perfNext_[c].row = -1;
    }
}

void Editor::perfReset() {
    perfOpen_ = perfLastNext_ = perfLeft_ = false;
    perfWhen_ = 0;
    perfLast_ = perfBar_ = -1;
    perfOrder_ = 0;
    perfIn_ = 0;
    perfDrop_ = perfFrom_ = 0;
    memset(perfApplied_, 0, sizeof perfApplied_);
    perfOff(true);
    perfShown_++;
}

void Editor::perfToggle() {
    if (menuOpen_ || kbdOpen_ || !textLeave(false)) return;
    if (!perfOpen_ && letsPage()) toggleLets();
    perfOpen_ = !perfOpen_;
    perfShown_++;
    perfDrop_ = 0;
    for (auto& h : perfHeld_) h.row = -1;
    if (!perfOpen_) return info(perfIn_ && perfAny(perfOn_) ? "the moves stay on: Perform again to change them" : "back to the code");
    if (!perfIn_ && slot_ < kSlots && slotPlays(slot_)) perfIn_ = 1u << slot_;
    info(perfIn_ ? "tap a pad: stays on. Hold it: only while held" : "pick the tracks with the screen keys, then tap or hold pads");
}

void Editor::perfPad(int pad, bool shift) {
    const int col = pad % kPerfCols, row = pad / kPerfCols;
    PerfMove* mv = shift ? perfNext_ : perfOn_;
    PerfMove& m = mv[col];
    PerfHeld& h = perfHeld_[col];
    const PerfMove before = m;
    if (m.row == row && m.when == perfWhen_) {
        m.row = -1;
    } else {
        int n = 0;
        for (int c = 0; c < kPerfCols; c++) n += mv[c].on();
        if (!m.on() && n >= kPerfMost) return error("6 moves at most: take one off first");
        static_assert(kPerfMost == 6, "the message above");
        m = PerfMove{(int8_t)row, perfWhen_, ++perfOrder_, kPerfCell[row][col].v};
        perfLast_ = (int8_t)col;
        perfLastNext_ = shift;
    }
    if (shift) perfShown_++;  // (nothing for the player)
    else perfChanged();
    bool suffix;
    Label l;
    l.printf("%s%s%s", shift ? m.on() ? "prepared: " : "not prepared: " : "", m.on() ? perfCode(col, m, suffix) : perfLabel(col, row, nullptr),
             shift ? " (Play: on the next bar)" : !perfIn_ ? ": no track is in yet" : m.on() ? "" : " off");
    info(l);
    if (shift) return;
    h.row = (int8_t)row;
    h.at = perfNow_;
    h.under = before;
    perfFrom_ = 0;
    perfSync();
}

void Editor::perfRelease(int pad) {
    PerfHeld& h = perfHeld_[pad % kPerfCols];
    if (h.row != pad / kPerfCols) return;
    h.row = -1;
    if (perfNow_ - h.at < kPerfHoldMs) return;  // a tap: it stays
    perfOn_[pad % kPerfCols] = h.under;
    perfFrom_ = 0;
    perfChanged();
    info("let go");
    perfSync();
}

void Editor::perfWheel(int n) {
    PerfMove* mv = perfLastNext_ ? perfNext_ : perfOn_;
    if (perfLast_ < 0 || !mv[perfLast_].on()) return info("the wheel changes the last move you pressed");
    PerfMove& m = mv[perfLast_];
    const int32_t was = m.value;
    for (; n; n += n > 0 ? -1 : 1) m.value = perfStep(perfCell(perfLast_, m).step, m.value, n > 0 ? 1 : -1);
    bool suffix;
    info(perfCode(perfLast_, m, suffix));
    if (m.value == was) return;
    if (perfLastNext_) return (void)perfShown_++;
    perfChanged();
    if (perfNow_ - perfSynced_ >= 100) perfSync();  // else the next poll that is
}

void Editor::perfTrack(int s) {
    const uint32_t bit = 1u << s;
    if (!(perfIn_ & bit) && !slotPlays(s)) return error(slotName(s) + " isn't playing");
    perfIn_ ^= bit;
    perfFrom_ = 0;
    perfShown_++;
    info(slotName(s) + (perfIn_ & bit ? " in" : " out"));
    perfSync();
}

void Editor::perfKey(int key, bool shift) {
    if (key == kPerfToggle) return perfToggle();
    if (!perfOpen_) return;
    if (key < kPerfTrack0) return perfPad(key, shift);
    if (key < kPerfWhen0) return perfTrack(key - kPerfTrack0);
    perfShown_++;
    if (key < kPerfDrop) {
        perfWhen_ = (uint8_t)(key - kPerfWhen0);
        return;
    }
    switch (key) {
        case kPerfMore:
        case kPerfLess: return perfWheel((key == kPerfMore ? 1 : -1) * (shift ? 4 : 1));
        case kPerfClear:
            perfOff(true);
            perfDrop_ = perfFrom_ = 0;
            perfChanged();
            info("all moves off");
            return perfSync();
        case kPerfDrop: {
            if (perfDrop_) return perfDrop_ = 0, info("no drop");
            if (!perfAny(perfOn_) && !perfAny(perfNext_)) return info("nothing to drop (Shift + pad prepares a move)");
            int32_t cycle;
            float part, cps;
            if (!out_ || !out_->clock(cycle, part, cps)) return perfSwap(0);
            perfDrop_ = cycle + (part + 0.1f * cps < 1 ? 1 : 2);  // (too close to the bar: the one after)
            return info(perfAny(perfNext_) ? "the prepared moves start on the next bar" : "the moves end on the next bar");
        }
        case kPerfKeep: return perfKeep();
        default: return;
    }
}

// The drop: the moves that are on end, the prepared ones start, from cycle `at`.
void Editor::perfSwap(int32_t at) {
    memcpy(perfOn_, perfNext_, sizeof perfOn_);
    for (int c = 0; c < kPerfCols; c++) perfNext_[c].row = perfHeld_[c].row = -1;
    perfLastNext_ = false;
    perfDrop_ = 0;
    perfFrom_ = at;
    perfChanged();
    info("dropped");
    perfSync();
}

// Insert: each track's code with its moves as a new block below the one that
// plays, and that plays from the next cycle on.
void Editor::perfKeep() {
    Label bad;
    uint32_t kept = 0;
    for (int s = 0; s < kSlots; s++) {
        const uint16_t b = playing_[s];
        const Text code = perfIn_ >> s & 1 ? perfExpr(perfOn_, s, false) : Text();
        if (code.empty()) continue;
        Label err = "its code is on another page";
        uint16_t nb = 0;
        if (b) {
            err = "no room for more code";
            selectBlock(b);
            if (!beginEdit()) continue;
            Error e;
            Program& p = *prog_;
            const uint16_t root = parseExpr(p, code.c_str(), code.size(), e);
            nb = root ? p.copyTree(p, b) : 0;
            if (nb && p.insertBlock(p.blockIndex(b) + 1, nb)) {
                // the copy's expression goes where the silence is, and the whole into the copy
                const uint16_t base = p.at(nb).first, quiet = findSilence(p, root);
                p.at(nb).first = root;
                p.replace(quiet, base);
                p.freeTree(quiet);
                p.block[s] = nb;
                if (!endEdit(nb)) nb = 0, err = message_;
            } else {
                abortEdit();
                nb = 0;
            }
        }
        if (nb && evaluateBlock(s, nb, err)) {
            kept |= 1u << s;
            perfIn_ |= 1u << s;  // (evaluating took it out)
        } else {
            bad = slotName(s) + ": " + err;
        }
    }
    if (kept) {
        perfOff(false);
        perfChanged();
        perfSync();  // (a track that couldn't: its moves end here too)
    }
    if (!bad.empty()) return error(bad);
    info(kept ? "kept: new blocks below play now (undo takes them back)" : "no moves to keep");
}

// Called with every highlight poll: retries, the drop, the bar shown. True:
// the screen changes.
bool Editor::perfPoll(double now) {
    perfNow_ = (uint32_t)(int64_t)(now * 1000);
    if (!perfOpen_ && !perfIn_ && !perfLeft_) return false;
    const uint32_t shown = perfShown_;
    if (const uint32_t failed = out_ ? out_->punchFailed() & perfIn_ : 0) {
        int s = 0;
        while (!(failed >> s & 1)) s++;
        perfIn_ &= ~failed;
        perfShown_++;
        error(slotName(s) + " out: too many moves for its code");
        perfSync();
    }
    int32_t cycle;
    float part, cps;
    const bool clock = out_ && out_->clock(cycle, part, cps);
    const int bar = clock ? cycle & 3 : -1;
    if (bar != perfBar_) perfBar_ = (int8_t)bar, perfShown_++;
    if (perfDrop_ && (!clock || (float)(perfDrop_ - cycle) - part <= 0.2f * cps)) perfSwap(perfDrop_);
    else if (perfNow_ - perfSynced_ >= 100) perfSync();
    return perfOpen_ && shown != perfShown_;
}

}  // namespace tc
TC_COLD_END
