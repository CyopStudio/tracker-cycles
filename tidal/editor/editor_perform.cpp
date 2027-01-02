// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode, Moves (perform.h, docs/tidal_perform.md): which moves are on,
// their code, and when the player gets it.
#include "editor_impl.h"
#include "../core/scheduler.h"
#include "cold.h"
#include "templates.h"

TC_COLD_BEGIN
namespace tc {

const uint32_t kPerfWhenColour[kPerfWhens] = {0x4FD1C5, 0xE6E29A, 0xC88BE0, 0x56CFE0};
static const char* const kPerfWhenName[kPerfWhens] = {"always", "fill (last beat)", "every 4 bars", "sometimes 50%"};
static const char* const kPerfColName[kPerfCols] = {"Repeat", "Loop", "Speed", "Turn", "Groove", "Thin",
                                             "Gate", "Echo", "Pitch", "Filter", "Crush", "Space"};

namespace {

// how the wheel steps a move's number
enum : uint8_t { kFixed, kCount, kEuclid, kShare, kAmount, kSemi, kTime, kRate, kCutoff };

constexpr PerfCell cell(const char* label, const char* code, float v, uint8_t step) {
    return PerfCell{label, code, (int16_t)(step >= kShare && step != kSemi && step != kCutoff ? v * 10000 + 0.5f : v), step, (uint8_t)(code[0] == '#' ? 2 : 0), 0};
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

const MoveSet* gMoves = nullptr;  // the user's own
const PerfCell& perfCellAt(int col, int row) {
    const PerfCell* own = gMoves ? gMoves->cell(row * kPerfCols + col) : nullptr;
    return own ? *own : kPerfCell[row][col];
}
const PerfCell& perfCell(int col, const PerfMove& m) { return perfCellAt(col, m.row); }
// kShare, kAmount, kTime, kRate: 1/10000
bool perfPoint(uint8_t step) { return step >= kShare && step != kSemi && step != kCutoff; }

const struct {
    int16_t step, lo, hi;
} kLine[] = {{0, 0, 0}, {1, 1, 16}, {1, 1, 7}, {500, 500, 9500}, {500, 0, 10000}, {1, -36, 36}};
// (time, speed, cutoff)
const struct {
    uint16_t lo, hi;
} kRange[] = {{156, 10000}, {2500, 40000}, {100, 12000}};
bool perfClamp(uint8_t kind, int32_t& v) {  // true: it was in the wheel's range
    const int32_t was = v, lo = kind <= kSemi ? kLine[kind].lo : kRange[kind - kTime].lo;
    const int32_t hi = kind <= kSemi ? kLine[kind].hi : kRange[kind - kTime].hi;
    v = v < lo ? lo : v > hi ? hi : v;
    return v == was;
}
int32_t perfStep(const PerfCell& c, int32_t v, int dir) {
    const uint8_t kind = c.step;
    if (kind == kFixed) return v;
    if (c.by || kind <= kSemi) {
        v += dir * (c.by ? c.by : kLine[kind].step);
        perfClamp(kind, v);
        return v;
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

// `@` that stands for the number: not mini-notation's (`bd@3`)
bool perfSpot(const char* code, const char* t) { return *t == '@' && (t == code || strchr(" (,[<\"", t[-1])); }

const char* const kPerfWhenCode[kPerfWhens] = {"", "within (0.75, 1)", "every 4", "sometimes"};

const char* perfWrite(const PerfCell& c, int32_t value, const char* when, bool& suffix) {
    static char out[96];
    const bool op = c.code[0] == '#' || c.code[0] == '|';
    suffix = op && !*when;
    const bool paren = *when && (op || (c.code[0] != '(' && strchr(c.code, ' ')) || strstr(c.code, " . "));
    int n = snprintf(out, sizeof out, "%s%s%s", when, *when ? " " : "", paren ? "(" : "");
    for (const char* t = c.code; *t; t++) {
        if (perfSpot(c.code, t)) n += snprintf(out + n, sizeof out - n, "%s", perfNumber(c, value));
        else out[n++] = *t == '+' && value < 0 ? '-' : *t;
    }
    if (paren) out[n++] = ')';
    out[n] = 0;
    return out;
}

}  // namespace

// The move as code: a function for `f $ x`, or (suffix) an operator with its
// right side for `x # cutoff 900`.
const char* perfCode(int col, const PerfMove& m, bool& suffix) {
    const bool own = gMoves && gMoves->whenName(m.when);
    return perfWrite(perfCell(col, m), m.value, own ? gMoves->whenCode(m.when) : kPerfWhenCode[m.when], suffix);
}


const char* perfWhenName(int w) {
    const char* own = gMoves ? gMoves->whenName(w) : nullptr;
    return own ? own : kPerfWhenName[w];
}

const char* launchWhenName(const Editor& ed, int w) {
    static char r[12];
    const int n = ed.launchBars(w);
    if (n == 1) return "next bar";
    snprintf(r, sizeof r, "%d bars", n);
    return r;
}

const char* perfColumn(int col) {
    const char* own = gMoves ? gMoves->column(col) : nullptr;
    return own ? own : kPerfColName[col];
}

void Editor::setMoves(const MoveSet* m) {
    gMoves = m;
    perfReset();
}

const char* MoveSet::add(const char* s, const char* end, Program& scratch) {
    auto blanks = [&] {
        while (s < end && (*s == ' ' || *s == '\t')) s++;
    };
    auto digits = [&] {
        int n = 0;
        for (; s < end && *s >= '0' && *s <= '9' && n < 100000; s++) n = n * 10 + *s - '0';
        return n;
    };
    auto quoted = [&](char* to, int cap) {  // "a name"
        blanks();
        int n = 0;
        if (s >= end || *s++ != '"') return false;
        for (; s < end && *s != '"'; s++)
            if (n < cap - 1) to[n++] = *s;
        to[n] = 0;
        return s++ < end && n > 0;
    };
    static const char kColumn[] = "column";
    const bool column = end - s > 6 && !memcmp(s, kColumn, 6);
    if (column) s += 6, blanks();
    int key = -1;
    static const char* const kKeys[kPerfWhens] = {"note", "instrument", "fx1", "fx2"};
    for (int k = 0; k < kPerfWhens; k++)
        if (const int n = (int)strlen(kKeys[k]); end - s > n && !memcmp(s, kKeys[k], (size_t)n)) key = k, s += n;
    const int pad = key >= 0 ? key : digits() - 1;
    if (pad < 0 || pad >= (column ? kPerfCols : kPerfCols * kPerfRows)) return column ? "a column is 1 to 12" : "a line starts with a pad (1 to 48), note, instrument, fx1, fx2 or column";
    char name[sizeof when_[0]];
    if (!quoted(name, key >= 0 ? (int)sizeof name : 10)) return "the name goes in \"quotes\" after the number";
    if (column) return strcpy(col_[pad], name), nullptr;
    PerfCell c;
    c.step = kFixed;
    c.v = c.by = 0;
    blanks();
    if (s < end && *s != '=') {  // where the number starts, and how the wheel steps it
        bool point = false;
        auto number = [&] {  // 1/10000
            int32_t v = digits(), unit = 10000;
            v *= unit;
            point = s < end && *s == '.';
            if (point)
                for (s++; s < end && *s >= '0' && *s <= '9'; s++) v += (*s - '0') * (unit /= 10);
            blanks();
            return v;
        };
        auto step = [&] { return end - s > 4 && !memcmp(s, "step", 4) && s[4] != 's'; };  // (not the kind)
        const bool neg = *s == '-';
        if (neg) s++;
        int32_t v = number();
        if (neg) v = -v;
        static const char* const kKinds[] = {"count", "steps", "chance", "amount", "note", "time", "speed", "cutoff"};
        c.step = point ? kAmount : kCount;
        if (s < end && *s != '=' && !step()) {
            const char* w = s;
            while (s < end && *s >= 'a' && *s <= 'z') s++;
            c.step = kFixed;
            for (int k = 0; k < 8; k++)
                if ((int)strlen(kKinds[k]) == s - w && !memcmp(w, kKinds[k], (size_t)(s - w))) c.step = (uint8_t)(kCount + k);
            if (c.step == kFixed) return "count, steps, chance, amount, note, time, speed or cutoff after the number";
            blanks();
        }
        const int32_t div = perfPoint(c.step) ? 1 : 10000;
        v /= div;
        if (!perfClamp(c.step, v) || v > INT16_MAX) return "the number is too low or too high for the wheel";
        c.v = (int16_t)v;
        if (step()) {
            s += 4, blanks();
            v = number() / div;
            if (v < 1 || v > INT16_MAX) return "step needs a number above 0 (a whole one for count, steps, note, cutoff)";
            c.by = (int16_t)v;
        }
    }
    if (s >= end || *s++ != '=') return "= goes between the name and the code";
    blanks();
    const int n = (int)(end - s), at = (int)strlen(name) + 1;
    char code[sizeof text_[0] - 10];
    if (n >= (key >= 0 ? (int)sizeof whenCode_[0] : (int)sizeof code)) return "the code is too long (a move 45 characters, a key 27)";
    if (n <= 0 && key != 0) return "no code after the =";  // (Note may do nothing)
    memcpy(code, s, (size_t)n);
    code[n] = 0;
    int spots = 0;
    for (const char* t = code; *t; t++) spots += perfSpot(code, t);
    if (spots != (c.step != kFixed)) return spots ? "one @, and its number after the name" : "no @ in the code for the number";
    if (strstr(code, "silence")) return "a move can't have silence in it";
    // a track of each kind has to take it, also with a "when" around it (a
    // when: around a move)
    const char* const around = key >= 0 ? code : "every 4";
    c.code = key >= 0 ? "fast 2" : code;
    c.skip = 0;
    static char why[96];
    for (int kind = 0; kind < 2; kind++)
        for (int when = 0; when < 2; when++) {
            bool suffix;
            const char* f = perfWrite(c, c.v, when ? around : "", suffix);
            const char* x = kind ? "(n \"0\")" : "(s \"bd\" # n \"0\")";
            char line[128];
            const int len = snprintf(line, sizeof line, suffix ? "%c1 $ %s %s" : "%c1 $ %s $ %s", kind ? 'm' : 'd', suffix ? x : f, suffix ? f : x);
            Error e;
            scratch.clear();
            const int slot = kind * kSampleSlots;
            if (parseFile(scratch, line, len, e) && checkProgram(scratch, e) && trackerCheck(scratch, slot, e)) continue;
            if (!c.skip) snprintf(why, sizeof why, "%s", e.msg);
            c.skip |= (uint8_t)(1 << kind);
        }
    if (c.skip == 3) return why;
    if (key >= 0) return strcpy(when_[key], name), strcpy(whenCode_[key], code), nullptr;
    strcpy(text_[pad], name);
    strcpy(text_[pad] + at, code);
    c.label = text_[pad];
    c.code = text_[pad] + at;
    cell_[pad] = c;
    return nullptr;
}

bool MoveSet::load(const char* t, int len, TemplateError& err, Program& scratch) {
    err.line = 0;
    const char* const end = t + len;
    for (int line = 1; t < end; line++) {
        const char* e = t;
        while (e < end && *e != '\n') e++;
        const char *a = t, *b = e;
        while (a < b && (uint8_t)*a <= ' ') a++;
        while (b > a && (uint8_t)b[-1] <= ' ') b--;
        t = e + 1;
        if (a == b || (*a == '-' && b - a > 1 && a[1] == '-')) continue;
        const char* wrong = add(a, b, scratch);
        if (!wrong || err.line) continue;
        err.line = line;
        snprintf(err.msg, sizeof err.msg, "%s", wrong);
    }
    return !err.line;
}

const char* perfLabel(int col, int row, const PerfMove* m) {  // the pad's name; m: with the wheel's number
    const PerfCell& c = perfCellAt(col, row);
    if (!m || m->value == c.v) return c.label;
    static char out[12];
    if (c.step == kShare && col == 5) snprintf(out, sizeof out, "%d%%", (int)(m->value / 100));
    else snprintf(out, sizeof out, "%s%s", c.step != kSemi ? "" : m->value < 0 ? "-" : "+", perfNumber(c, m->value));
    return out;
}

// MIDI tracks leave out the Tracker's own filter and effects
static bool perfForSlot(const PerfCell& c, int slot) { return !(c.skip >> (slot >= kSampleSlots) & 1); }

int perfByOrder(const PerfMove* mv, int slot, int8_t* cols) {  // the columns that are on, first pressed first
    int n = 0;
    for (int c = 0; c < kPerfCols; c++) {
        if (!mv[c].on() || !perfForSlot(perfCell(c, mv[c]), slot)) continue;
        int k = n++;
        for (; k > 0 && mv[cols[k - 1]].order > mv[c].order; k--) cols[k] = cols[k - 1];
        cols[k] = (int8_t)c;
    }
    return n;
}

// All moves as one expression with `silence` in the track's place, and around
// them what the Time page does (`t`): it repeats what is heard. "" if there is
// nothing for this kind of track.
static Text perfExpr(const PerfMove* mv, int slot, bool voices, const TimePart* t = nullptr) {
    int8_t cols[kPerfCols];
    const int n = mv ? perfByOrder(mv, slot, cols) : 0;
    Text out;
    int ring = 0;
    Str<24> tf;
    for (int i = 0; t && timeFn(*t, i, tf); i++) out += tf, out += " $ ";
    for (int i = n - 1; i >= 0; i--) {
        bool suffix;
        const char* f = perfCode(cols[i], mv[cols[i]], suffix);
        if (!suffix) out += f, out += " $ ";
        // echoes ring over the notes they repeat (an own `voices` wins)
        const char* code = perfCell(cols[i], mv[cols[i]]).code;
        const int need = strstr(code, "echo") || strstr(code, "stut") ? 3 : !strncmp(code, "off ", 4) ? 2 : 0;
        if (need > ring) ring = need;
    }
    if (!n && out.empty()) return out;
    out += "silence";
    for (int i = 0; i < n; i++) {
        bool suffix;
        const char* f = perfCode(cols[i], mv[cols[i]], suffix);
        if (suffix) out += " ", out += f;
    }
    if (voices && ring && slot < kSampleSlots) out += ring == 2 ? " |< voices 2" : " |< voices 3";
    return out;
}

Text Editor::perfCodeOf(int s, bool voices) const {
    return perfExpr(perfIn_ >> s & 1 ? perfOn_ : nullptr, s, voices, &time_[s]);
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
    perfLeft_ = perfSoon_ = false;
    if (!out_) return;
    out_->notes(0, timeMask());
    // the tracks that go off, the sample tracks, the MIDI tracks, and each one the Time page changes
    enum { kOff, kSample, kMidi, kTime };
    uint32_t mask[kTime + kSlots] = {};
    uint16_t want[kSlots];
    for (int s = 0; s < kSlots; s++) {
        const bool mine = time_[s].on(), in = (perfIn_ >> s & 1) && !perfExpr(perfOn_, s, false).empty();
        want[s] = mine ? (uint16_t)(0x8000 | time_[s].ver) : in ? perfVer_ : 0;
        if (perfApplied_[s] != want[s]) mask[mine ? kTime + s : !in ? kOff : s < kSampleSlots ? kSample : kMidi] |= 1u << s;
    }
    for (int kind = 0; kind < kTime + kSlots; kind++) {
        if (!mask[kind]) continue;
        const int first = kind == kSample ? 0 : kind == kMidi ? kSampleSlots : kind - kTime;
        const Text code = !kind ? Text() : kind < kTime ? perfExpr(perfOn_, first, true) : perfCodeOf(first, true);
        const uint32_t done = out_->punch(mask[kind], code.c_str(), perfFrom_);
        for (int s = 0; s < kSlots; s++) {
            if (done >> s & 1) perfApplied_[s] = want[s];
            else if (mask[kind] >> s & 1) perfLeft_ = true, perfSoon_ |= !launchAt_[s];  // (a switch to come takes its time)
        }
    }
}

void Editor::perfChanged() {
    if (++perfVer_ >= 0x8000) perfVer_ = 1;
    for (int s = 0; s < kSlots; s++) timeChanged(s);  // (their code has the moves in it)
}

// The track plays something else now (or nothing): its moves are gone.
void Editor::perfForget(int s) {
    if (s < 0 || s >= kSlots) return;
    perfIn_ &= ~(1u << s);
    perfApplied_[s] = 0;
    launchAt_[s] = 0;
    launchWant_[s] = {kClipKeep, 0};
    time_[s] = TimePart{};
    snapOn_ = -1;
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
    perfOpen_ = perfLastNext_ = perfLeft_ = perfSoon_ = launchMidi_ = launchSave_ = false;
    perfPage_ = PerfPage::Moves;
    memset(time_, 0, sizeof time_);
    memset(timeRow_, -1, sizeof timeRow_);
    memset(timeHead_, -1, sizeof timeHead_);
    memset(timeNotes_, 0, sizeof timeNotes_);
    timeWhen_ = 0;
    memset(timeSet_, 0xFF, sizeof timeSet_);
    timeLast_ = 0;
    timeTop_ = 0;
    launchWhen_ = 0;
    launchRows_ = launchTop_ = 0;
    launchCycle_ = snapAt_ = 0;
    snapOn_ = snapNext_ = -1;
    memset(launchAt_, 0, sizeof launchAt_);
    launchForget();
    for (auto& n : launchSnap_) n.used = false;
    perfWhen_ = 0;
    perfMute_ = false;
    perfLast_ = perfBar_ = -1;
    perfOrder_ = 0;
    perfIn_ = 0;
    perfDrop_ = perfFrom_ = 0;
    memset(perfApplied_, 0, sizeof perfApplied_);
    perfOff(true);
    perfShown_++;
}

void Editor::perfClose() {
    perfOpen_ = perfMute_ = launchSave_ = false;
    perfShown_++;
    perfDrop_ = 0;
    for (auto& h : perfHeld_) h.row = -1;
    timeDrop(false);
    info((perfIn_ && perfAny(perfOn_)) || timeMask() ? "the moves stay on: Perform again to change them" : "back to the code");
}

void Editor::perfToggle(PerfPage page) {
    if (menuOpen_ || kbdOpen_ || !textLeave(false)) return;
    const bool was = perfOpen_, launch = page == PerfPage::Launch;
    if (was) perfClose();
    if (was && page == perfPage_) return;
    if (letsPage()) toggleLets();
    if (launch && !launchScan()) return;
    perfOpen_ = true;
    perfPage_ = page;
    if (launch) return info("tap a pad: its block plays from the next bar on");
    for (int w = 0; w < kPerfWhens; w++)
        if (timeSet_[w] != perfKeys_[4 + w]) timeSet_[w] = perfKeys_[4 + w], timeRoll_[w] = kTimeHolds[timeSet_[w]];
    if (page == PerfPage::Time) return timeRows(), info("hold a pad: that part of the bar repeats. Two pads: from one to the other");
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
        m = PerfMove{(int8_t)row, perfWhen_, ++perfOrder_, perfCellAt(col, row).v};
        perfLast_ = (int8_t)col;
        perfLastNext_ = shift;
    }
    if (perfExpr(mv, 0, true).overflowed()) {  // (long moves of one's own)
        m = before;
        return error("too much code: take a move off first");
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
    if (timeOpen()) return timeRelease(pad);
    PerfHeld& h = perfHeld_[pad % kPerfCols];
    if (h.row != pad / kPerfCols) return;
    h.row = -1;
    if (perfNow_ - h.at < kPerfHolds[perfKeys_[8]] * 10u) return;  // a tap: it stays
    perfOn_[pad % kPerfCols] = h.under;
    perfFrom_ = 0;
    perfChanged();
    info("let go");
    perfSync();
}

void Editor::perfWheel(int n) {
    if (launchOpen()) return launchScroll(n);
    if (timeOpen()) return timeWheel(n);
    PerfMove* mv = perfLastNext_ ? perfNext_ : perfOn_;
    if (perfLast_ < 0 || !mv[perfLast_].on()) return info("the wheel changes the last move you pressed");
    PerfMove& m = mv[perfLast_];
    const int32_t was = m.value;
    for (; n; n += n > 0 ? -1 : 1) m.value = perfStep(perfCell(perfLast_, m), m.value, n > 0 ? 1 : -1);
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
    timeChanged(s);
    info(slotName(s) + (perfIn_ & bit ? " in" : " out"));
    perfSync();
}

void Editor::perfKey(int key, bool shift) {
    if (key == kPerfLaunch) return perfToggle(PerfPage::Launch);
    if (key == kPerfToggle) return perfToggle(perfOpen_ && perfPage_ == PerfPage::Moves ? PerfPage::Time : PerfPage::Moves);
    if (!perfOpen_) return;
    if (key == kPerfClose) return perfClose();
    if (launchOpen()) return perfShown_++, launchKey(key, shift);
    if (timeOpen()) return timeKey(key, shift);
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
        case kPerfMute:
            perfMute_ = !perfMute_;
            return info(perfMute_ ? "the screen keys mute. Rec again: the tracks" : "the screen keys take tracks in and out");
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
        const Text code = perfCodeOf(s, false);
        const uint32_t in = perfIn_ & 1u << s;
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
            perfIn_ |= in;  // (evaluating took it out)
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
    int queued;
    launchWait(queued);
    const uint32_t mine = timeMask();
    if (!perfOpen_ && !perfIn_ && !perfLeft_ && !queued && snapNext_ < 0 && !launchNames_ && !mine) return false;
    const uint32_t shown = perfShown_;
    if (const uint32_t failed = out_ ? out_->punchFailed() & (perfIn_ | mine) : 0) {
        int s = 0;
        while (!(failed >> s & 1)) s++;
        perfIn_ &= ~failed;
        for (int k = 0; k < kSlots; k++)
            if (failed >> k & 1) time_[k] = TimePart{};
        perfShown_++;
        error(slotName(s) + " out: too many moves for its code");
        perfSync();
    }
    int32_t cycle;
    float part, cps;
    const bool clock = out_ && out_->clock(cycle, part, cps);
    launchPoll(clock, clock ? cycle : 0);
    const int bar = clock ? cycle & 3 : -1;
    if (bar != perfBar_) perfBar_ = (int8_t)bar, perfShown_++;
    if (timeOpen() && out_) timePoll(clock, clock ? cycle : 0, clock ? part : 0);
    if (perfDrop_ && (!clock || (float)(perfDrop_ - cycle) - part <= 0.2f * cps)) perfSwap(perfDrop_);
    else if (perfNow_ - perfSynced_ >= (perfSoon_ ? 20 : 100)) perfSync();
    return perfOpen_ && shown != perfShown_;
}

}  // namespace tc
TC_COLD_END
