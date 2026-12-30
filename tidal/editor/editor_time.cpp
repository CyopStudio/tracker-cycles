// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode, Time (docs/tidal_time.md): four tracks as rows, the bar in
// eighths as columns. Holding pads repeats a part of the bar or jumps in it;
// the last four columns change a track's speed and direction. All of it is
// ordinary Tidal around the track's code (timeFn), given to the player like
// the moves (perfSync), so letting go is back in time.
#include "cold.h"
#include "editor_impl.h"

TC_COLD_BEGIN
namespace tc {

enum : uint8_t { kTimeHalf = 1, kTimeDouble = 2, kTimeRev = 4 };
constexpr int kTimeFreezeCol = kSampleSlots + 2;
constexpr uint16_t kTimePartPads = 0xFF | 1 << kTimeFreezeCol;  // the pads that make a part
static uint8_t timeFx(int col) { return col > kTimeFreezeCol ? (uint8_t)kTimeRev : (uint8_t)(1 << (col - kSampleSlots)); }

static const char* bar64(int n) {  // n/64 of a bar as the code writes it: 0.125
    static char r[12];
    int k = snprintf(r, sizeof r, "%d.%06d", n / 64, n % 64 * 15625);
    while (r[k - 1] == '0') r[--k] = 0;
    if (r[k - 1] == '.') r[k - 1] = 0;
    return r;
}

// The functions around the track, outermost first; false: no more
bool timeFn(const TimePart& t, int i, Str<24>& out) {
    out.clear();
    const int turn = t.len ? t.at : 0;
    for (int k = 0; k < 5; k++) {
        if (k == 0 && t.fx & kTimeRev) out = "rev";
        if (k == 1 && t.fx & (kTimeHalf | kTimeDouble)) out = t.fx & kTimeHalf ? "slow 2" : "fast 2";
        if (k == 2 && turn) out.printf("(%s ~>)", bar64(turn));
        if (k == 3 && t.len) out.printf("linger %s", bar64(t.len));
        if (k == 4 && (turn || t.jump)) out.printf(t.jump < 0 && !turn ? "(%s ~>)" : "(%s <~)", bar64(turn ? turn : t.jump < 0 ? -t.jump * 8 : t.jump * 8));
        if (!out.empty() && !i--) return true;
        out.clear();
    }
    return false;
}

const char* timeWhenName(const Editor& ed, int w) {
    static char r[16];
    int n = ed.timeRoll(w), d = 64;
    if (!n || n == 255) return n ? "jump" : "loop";
    for (; !(n & 1) && d > 1; d /= 2) n /= 2;
    snprintf(r, sizeof r, "roll %d/%d", n, d);
    return r;
}

const char* timeColumn(int col) {
    static const char* const kName[kPerfCols] = {"1", "2", "3", "4", "5", "6", "7", "8", "half", "double", "freeze", "reverse"};
    return kName[col];
}

uint32_t Editor::timeMask() const {
    uint32_t m = 0;
    for (int s = 0; s < kSlots; s++) m |= (uint32_t)time_[s].on() << s;
    return m;
}

void Editor::timeChanged(int s) {
    time_[s].ver = ++timeVer_;
    perfShown_++;
}

// The rows: the tracks that play, from timeTop_ on. They stay put while a pad is down.
void Editor::timeRows() {
    int n = 0, all = 0;
    for (int s = 0; s < kSlots; s++) {
        if (time_[s].held) return;
        all += slotPlays(s);
    }
    timeTop_ = std::max(0, std::min(timeTop_, all - kPerfRows));
    int8_t row[kPerfRows] = {-1, -1, -1, -1};
    for (int s = 0, skip = timeTop_; s < kSlots && n < kPerfRows; s++)
        if (slotPlays(s) && --skip < 0) row[n++] = (int8_t)s;
    if (memcmp(row, timeRow_, sizeof row)) perfShown_++;
    memcpy(timeRow_, row, sizeof row);
}

// Is the pad's part of the bar playing, or its change on?
bool Editor::timeLit(int pad) const {
    const int s = timeRow_[pad / kPerfCols], col = pad % kPerfCols, from = col * 8;
    if (s < 0) return false;
    const TimePart& t = time_[s];
    if (col == kTimeFreezeCol) return t.freeze;
    if (col >= kSampleSlots) return t.fx & timeFx(col);
    if (t.held >> col & 1) return true;
    return t.len && !t.freeze && (((from - t.at) & 63) < t.len || ((t.at - from) & 63) < 8);
}

// Where in the bar track s is (0-1), `part` of cycle `cycle` in the song
static float timePlace(const TimePart& t, int32_t cycle, float part) {
    if (t.fx & kTimeRev) part = 1 - part;
    if (t.fx & kTimeHalf) part = ((float)(cycle & 1) + part) / 2;
    if (t.fx & kTimeDouble) part *= 2;
    const auto wrap = [](float x, float by) { return x - floorf(x / by) * by; };
    const float at = (float)t.at / 64;
    if (t.len) part = at + wrap(wrap(part - at, 1), (float)t.len / 64);
    return wrap(part + (float)t.jump / 8, 1);
}

void Editor::timePoll(bool clock, int32_t cycle, float part) {
    timeRows();
    const uint32_t mine = timeMask();
    for (int r = 0; r < kPerfRows; r++) {
        const int s = timeRow_[r];
        const int8_t head = clock && s >= 0 ? (int8_t)((int)(timePlace(time_[s], cycle, part) * 32) & 31) : -1;
        const uint32_t notes = s >= 0 ? out_->notes(s, mine) : 0;
        if (head != timeHead_[r] || notes != timeNotes_[r]) perfShown_++;
        timeHead_[r] = head;
        timeNotes_[r] = notes;
    }
}

// The held ones end (leaving the page), or all of them
void Editor::timeDrop(bool all) {
    bool any = false;
    for (int s = 0; s < kSlots; s++) {
        TimePart& t = time_[s];
        if (!t.on() && !t.held) continue;
        if (all || !t.keep) t.part(0, 0);
        t.fx &= all ? 0 : t.fxKeep;
        t.held = 0;
        timeChanged(s);
        any = true;
    }
    if (!any) return;
    perfFrom_ = 0;
    perfSync();
}

void Editor::timePad(int pad, bool shift) {
    const int row = pad / kPerfCols, col = pad % kPerfCols, s = timeRow_[row];
    if (s < 0) return;
    TimePart& t = time_[s];
    const uint16_t bit = (uint16_t)(1u << col);
    timeLast_ = (int8_t)s;
    const bool isPart = kTimePartPads & bit;
    // one that stays, pressed again; or a keyboard that tells no key ups
    const bool off = (t.held & bit) || (!shift && timeLit(pad) && (isPart ? t.keep && !(t.held & kTimePartPads) : true));
    if (off) {
        t.held &= isPart ? (uint16_t)~kTimePartPads : (uint16_t)~bit;
        if (isPart) t.part(0, 0);
        else t.fx &= (uint8_t)~timeFx(col);
    } else {
        const bool between = isPart && col < kSampleSlots && !timeRoll_[timeWhen_];  // else the last pad pressed counts
        if (isPart && !between) t.held &= (uint16_t)~kTimePartPads;
        t.held |= bit;
        const uint16_t pads = t.held & 0xFF;
        if (!isPart) {
            const uint8_t f = timeFx(col);
            if (f != kTimeRev) t.fx &= (uint8_t)~(kTimeHalf | kTimeDouble);
            t.fx |= f;
            t.fxKeep = (uint8_t)(shift ? t.fxKeep | f : t.fxKeep & ~f);
        } else {
            if (!(t.held & kTimePartPads & ~bit)) t.keep = false;
            t.keep |= shift;
            int32_t cycle;
            float part = 0, cps = 0;
            if (!out_ || !out_->clock(cycle, part, cps)) part = cps = 0;
            part += 0.04f * cps;  // (when the player changes)
            const uint32_t notes = timeNotes_[row];
            if (col == kTimeFreezeCol) {  // the last note that started
                int k = (int)(part * 32) & 31;
                for (int i = 0; i < 32 && !(notes >> k & 1); i++) k = (k - 1) & 31;
                t.part(k * 2, 4);
                t.freeze = true;
            } else if (timeRoll_[timeWhen_] == 255) {
                t.part(0, 0);
                t.jump = (int8_t)(col - ((int)(part * 8 + 0.4f) & 7));
            } else if (timeRoll_[timeWhen_]) {  // a roll: the pad's first note
                int k = col * 4;
                while (k < col * 4 + 4 && !(notes >> k & 1)) k++;
                t.part((k < col * 4 + 4 ? k : col * 4) * 2, timeRoll_[timeWhen_]);
            } else {
                int lo = 0, hi = 7;
                while (!(pads >> lo & 1)) lo++;
                while (!(pads >> hi & 1)) hi--;
                t.part(lo * 8, (hi - lo + 1) * 8);
            }
        }
    }
    timeTell(s);
}

void Editor::timeRelease(int pad) {
    const int s = timeRow_[pad / kPerfCols], col = pad % kPerfCols;
    const uint16_t bit = (uint16_t)(1u << col);
    if (s < 0 || !(time_[s].held & bit)) return;
    TimePart& t = time_[s];
    t.held &= (uint16_t)~bit;
    if (!(kTimePartPads & bit)) {
        if (t.fxKeep & timeFx(col)) return;
        t.fx &= (uint8_t)~timeFx(col);
    } else {
        if (t.held & kTimePartPads || t.keep) return;
        t.part(0, 0);
    }
    timeTell(s);
}

// Track s has changed: the player, and the code in the info line
void Editor::timeTell(int s) {
    Label l = slotName(s) + (time_[s].on() ? ": " : " is back in time");
    Str<24> f;
    for (int i = 0; timeFn(time_[s], i, f); i++) l += i ? " $ " : "", l += f;
    info(l);
    timeChanged(s);
    perfFrom_ = 0;
    perfSync();
}

void Editor::timeWheel(int n) {
    static const uint8_t kLen[] = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64};
    constexpr int kLast = (int)sizeof kLen - 1;
    TimePart& t = time_[timeLast_];
    uint8_t* roll = (uint8_t)(timeRoll_[timeWhen_] + 1) > 1 ? &timeRoll_[timeWhen_] : nullptr;
    if (!roll && !t.len) return info("the wheel changes how long a roll or a loop is");
    const int was = roll ? *roll : t.len;
    int k = 0;
    while (k < kLast && kLen[k] < was) k++;
    k = std::max(0, std::min(k + n, kLast));
    if (roll) *roll = kLen[k];
    perfShown_++;
    if (!t.len) return;
    t.len = kLen[k];
    timeChanged(timeLast_);
    if (perfNow_ - perfSynced_ >= 100) perfSync();  // else the next poll that is
}

void Editor::timeKey(int key, bool shift) {
    perfShown_++;
    if (key < kPerfTrack0) return timePad(key, shift);
    if (key >= kPerfWhen0 && key < kPerfDrop) {
        timeWhen_ = (uint8_t)(key - kPerfWhen0);
        return;
    }
    switch (key) {
        case kPerfMore:
        case kPerfLess: return timeWheel(key == kPerfMore ? 1 : -1);
        case kPerfNext:
        case kPerfPrev:
            timeTop_ += key == kPerfNext ? 1 : -1;
            for (TimePart& t : time_) {  // other tracks under the fingers: what is held stays on
                if (t.held & kTimePartPads) t.keep = true;
                if (t.held) t.fxKeep |= t.fx;
                t.held = 0;
            }
            return timeRows();
        case kPerfDrop:
        case kPerfClear: return info("back in time"), timeDrop(true);
        case kPerfKeep: return perfKeep();
        default: return;
    }
}

}  // namespace tc
TC_COLD_END
