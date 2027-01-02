// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Scheduler tests (docs/tidal_scheduler.md section 9): a fake interrupt
// ticks the block clock, a fake main loop calls update() at irregular
// intervals, a recording voice logs what would play. Expected onsets come
// from querying the engine directly over the whole span, timed with exact
// 128-bit arithmetic.
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "check.h"
#include "clock_follow.h"
#include "engine.h"
#include "parse.h"
#include "sample_pool.h"
#include "scheduler.h"

using namespace tc;

namespace {

int* gPassP;
int* gFailP;

#define SEXPECT(cond, ...)                              \
    do {                                                \
        if (cond) {                                     \
            (*gPassP)++;                                \
        } else {                                        \
            (*gFailP)++;                                \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

constexpr int64_t kFsNum = 750000, kFsDen = 17;  // MK66 44117.647 Hz

Program gEdit, gLive;
Event gBuf[1024], gRefBuf[4096];
Entry gStorage[Scheduler::kStorageEntries];
Scheduler gS;

uint8_t hashNote(const char* s, float n) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return (uint8_t)((h + (int)n * 7) & 127);
}

// Test mapping: note = hash of (s, n), dur from legato.
bool mapEvent(const Program& p, int slot, const Event& e, float lenSamples, Entry& out) {
    const char* s = "";
    float n = 0, legato = 0;
    bool slide = false, tie = false;
    if (e.isMap)
        for (int i = 0; i < e.nctl; i++) {
            const Ctl& c = e.ctl[i];
            const char* name = controlDef(c.key).name;
            if (c.tag == 's' && c.str < kEngineStr) s = p.str(c.str);
            else if (!strcmp(name, "n") || !strcmp(name, "note")) n = c.f;
            else if (!strcmp(name, "legato")) legato = c.f;
            else if (!strcmp(name, "voices")) out.voices = (uint8_t)c.f;
            else if (!strcmp(name, "slid") && c.f != 0) slide = true;
            else if (!strcmp(name, "time") && c.f == 0) tie = true;
        }
    if (slot >= kSampleSlots) out.voices = (uint8_t)((slide ? kEntrySlide : 0) | (tie ? kEntryTie : 0));
    out.kind = EntryKind::Note;
    out.chan = (uint8_t)slot;
    out.note = hashNote(s, n);
    out.vel = 100;
    out.dur = legato > 0 ? (uint32_t)(lenSamples * legato) : 0;
    return true;
}

struct TMapper : Mapper {
    bool map(const Program& p, int slot, const Event& e, float, float lenSamples, Entry& out) override {
        return mapEvent(p, slot, e, lenSamples, out);
    }
} gMapper;

struct Rec {
    uint32_t at;   // block it played in
    int slot;
    uint32_t block;
    uint8_t offset;
    uint8_t note;
    uint32_t late;
    uint16_t tag = 0;  // noteOn: what it returned; noteOff: what came back
    int seq = 0;       // order of every noteOn / noteOff
    int64_t sample() const { return (int64_t)block * kBlockSamples + offset; }
};
struct RecVoice : Voice {
    std::vector<Rec> on;
    std::vector<Rec> off;
    int mutedNotes = 0;
    void mutedNote(int, const Entry&) override { mutedNotes++; }
    int allOffs = 0;
    uint32_t now = 0;
    uint16_t nextTag = 1;
    int seq = 0;
    uint16_t noteOn(int slot, const Entry& e, uint32_t late) override {
        on.push_back(Rec{now, slot, e.block, e.offset, e.note, late, nextTag, seq++});
        return nextTag++;
    }
    void noteOff(int slot, uint8_t, uint8_t note, uint8_t offset, uint16_t tag) override {
        off.push_back(Rec{now, slot, now, offset, note, 0, tag, seq++});
    }
    void allOff() override { allOffs++; }
} gVoice;

// Exact piecewise-linear cycle -> sample reference.
struct Seg {
    Q c0;
    __int128 sN, sD;  // sample at c0 = sN / sD
    Q cps;
};
std::vector<Seg> gSegs;

int64_t refSample(Q q) {
    const Seg* s = &gSegs[0];
    for (const Seg& g : gSegs)
        if (!(q < g.c0)) s = &g;
    Q d = q - s->c0;
    // s->sN/s->sD + d.n/d.d * fsNum*cps.d / (fsDen*cps.n)
    __int128 n2 = (__int128)d.n * kFsNum * s->cps.d, d2 = (__int128)d.d * kFsDen * s->cps.n;
    __int128 num = s->sN * d2 + n2 * s->sD, den = s->sD * d2;
    __int128 f = num / den;
    if (num % den != 0 && num < 0) f--;
    return (int64_t)f;
}
void refReset(Q cps) {
    gSegs.clear();
    gSegs.push_back(Seg{Q{0, 1}, 0, 1, cps});
}
void refCps(Q at, Q cps) {
    const Seg& s = gSegs.back();
    Q d = at - s.c0;
    __int128 n2 = (__int128)d.n * kFsNum * s.cps.d, d2 = (__int128)d.d * kFsDen * s.cps.n;
    gSegs.push_back(Seg{at, s.sN * d2 + n2 * s.sD, s.sD * d2, cps});
}

void reset(int bufCap = 1024) {
    gLive.clear();
    memset(gStorage, 0xA5, sizeof gStorage);  // the scheduler must not rely on zeroed storage
    gS.init(&gLive, gBuf, bufCap, &gMapper, gStorage);
    gVoice = RecVoice();
    refReset(Q{23, 40});
}

bool load(const char* text) {
    Error e, ce;
    gEdit.clear();
    bool ok = parseFile(gEdit, text, (int)strlen(text), e) && checkProgram(gEdit, ce);
    SEXPECT(ok, "parse %s: %s%s", text, e.msg, ce.msg);
    return ok;
}

bool evalSlot(int slot) {
    Error e;
    bool ok = gS.evaluate(gEdit, slot, e);
    SEXPECT(ok, "evaluate d%d: %s", slot + 1, e.msg);
    return ok;
}

// Run the fake interrupt to block `until`, the fake main loop every 1..maxGap
// blocks (random). `hook(block)` runs on the main loop before update().
template <class F>
void run(uint32_t until, int maxGap, F hook) {
    uint32_t next = gS.block();
    while (gS.block() < until) {
        uint32_t b = gS.block();
        if (b >= next) {
            hook(b);
            gS.update();
            next = b + 1 + (uint32_t)(rand() % maxGap);
        }
        gVoice.now = b;
        gS.tick(gVoice);
    }
}
void run(uint32_t until, int maxGap) {
    run(until, maxGap, [](uint32_t) {});
}

struct Onset {
    int slot;
    int64_t sample;
    uint8_t note;
    bool operator<(const Onset& o) const {
        return slot != o.slot ? slot < o.slot : sample != o.sample ? sample < o.sample : note < o.note;
    }
};

void refOnsetsPart(int slot, Q a, Q b, std::vector<Onset>& out);

// Onsets of slot `slot` of gEdit over [a, b), timed by the reference.
void refOnsets(int slot, Q a, Q b, std::vector<Onset>& out) {
    // quarter-cycle pieces (the arena holds 1024 events)
    for (Q s = a; s < b;) {
        Q e = qmin(b, qint(qfloor(s * qint(4)) + 1) / qint(4));
        refOnsetsPart(slot, s, e, out);
        s = e;
    }
}

void refOnsetsPart(int slot, Q a, Q b, std::vector<Onset>& out) {
    Error err;
    uint16_t expr = gEdit.at(gEdit.block[slot]).first;
    int n = queryPattern(gEdit, expr, Arc{a, b}, gRefBuf, 4096, err);
    SEXPECT(n >= 0, "reference query: %s", err.msg);
    int keyNudge = controlKey("nudge");
    for (int i = 0; i < n; i++) {
        const Event& e = gRefBuf[i];
        if (!e.hasWhole || !(e.whole.s == e.part.s)) continue;
        Entry en;
        memset(&en, 0, sizeof en);
        mapEvent(gEdit, slot, e, 0, en);
        int64_t s = refSample(e.whole.s);
        for (int c = 0; c < e.nctl; c++)
            if (e.ctl[c].key == keyNudge) s += (int64_t)(e.ctl[c].f * kFsNum / kFsDen);
        out.push_back(Onset{slot, s, en.note});
    }
}

// Compare two onset lists (sample within +-1).
bool sameOnsets(std::vector<Onset> got, std::vector<Onset> want, const char* what) {
    std::sort(got.begin(), got.end());
    std::sort(want.begin(), want.end());
    bool ok = got.size() == want.size();
    for (size_t i = 0; ok && i < got.size(); i++)
        ok = got[i].slot == want[i].slot && got[i].note == want[i].note && llabs(got[i].sample - want[i].sample) <= 1;
    if (!ok) {
        printf("  %s: got %zu onsets, want %zu\n", what, got.size(), want.size());
        for (size_t i = 0; i < std::max(got.size(), want.size()) && i < 400; i++) {
            bool g = i < got.size(), w = i < want.size();
            bool same = g && w && got[i].slot == want[i].slot && got[i].note == want[i].note &&
                        llabs(got[i].sample - want[i].sample) <= 1;
            if (same) continue;
            printf("    [%zu] got %d/%lld/%d  want %d/%lld/%d\n", i, g ? got[i].slot : -1,
                   g ? (long long)got[i].sample : -1LL, g ? got[i].note : -1, w ? want[i].slot : -1,
                   w ? (long long)want[i].sample : -1LL, w ? want[i].note : -1);
            break;
        }
    }
    SEXPECT(ok, "%s: onsets differ", what);
    return ok;
}

std::vector<Onset> played(int64_t from, int64_t to) {
    std::vector<Onset> v;
    for (const Rec& r : gVoice.on)
        if (r.sample() >= from && r.sample() < to) v.push_back(Onset{r.slot, r.sample(), r.note});
    return v;
}

// ---- tests ---------------------------------------------------------------------

void testConversion() {
    reset();
    int bad = 0, badInv = 0;
    for (int i = 0; i < 20000; i++) {
        static const int dens[] = {1, 2, 3, 4, 5, 7, 8, 12, 16, 24, 48, 64, 96, 256, 1024};
        int32_t d = dens[rand() % 15];
        Q q = qmake(rand() % (100000 * d), d);  // up to 100k cycles (~2 days)
        int64_t s = gS.sampleAt(q), r = refSample(q);
        if (llabs(s - r) > 1) {
            if (bad++ < 5) printf("  sampleAt %d/%d: %lld want %lld\n", q.n, q.d, (long long)s, (long long)r);
        }
        Q back = gS.cycleAt(r);
        Q err = q - back;  // cycleAt rounds down to 1/4096 cycle (from the exact sample, floored)
        if (err < Q{-1, 4096} || Q{2, 4096} < err) {
            if (badInv++ < 5) printf("  cycleAt(%lld) = %d/%d, want ~%d/%d\n", (long long)r, back.n, back.d, q.n, q.d);
        }
    }
    SEXPECT(bad == 0, "sampleAt off by more than one sample in %d of 20000", bad);
    SEXPECT(badInv == 0, "cycleAt off in %d of 20000", badInv);
    SEXPECT(gS.window() == (Q{1, 16}), "window at cps 0.575 = %d/%d, want 1/16", gS.window().n, gS.window().d);
}

// Several slots, irregular main loop: everything plays exactly as queried.
void testPlayback() {
    reset();
    if (!load("d1 $ s \"bd*4 [sd cp]\" # n \"<0 2>\"\n"
              "d2 $ s \"hh*8\" # pan sine\n"
              "d3 $ every 3 (fast 2) $ s \"arpy*3\" # n \"0 .. 2\"\n"
              "d4 $ s \"bd? sd*3 ~ [~ cp]\" # nudge 0.01\n"
              "d9 $ n \"c'maj e4\" # s \"midi\" # legato 1\n"))
        return;
    const int slots[] = {0, 1, 2, 3, 8};
    for (int s : slots) evalSlot(s);
    const Q from = Q{1, 1}, to = Q{9, 1};
    uint32_t end = (uint32_t)(refSample(to) / kBlockSamples) + 20;
    run(end, 40);
    std::vector<Onset> want;
    for (int s : slots) refOnsets(s, from, to, want);
    sameOnsets(played(refSample(from) - 1, refSample(to) - 1), want, "5 slots, 8 cycles");
    SEXPECT(played(0, refSample(from) - 1).empty(), "notes before the launch cycle");
    int late = 0;
    std::map<int, int64_t> last;
    bool mono = true;
    for (const Rec& r : gVoice.on) {
        late += r.late != 0;
        if (last.count(r.slot) && r.sample() < last[r.slot]) mono = false;
        last[r.slot] = r.sample();
    }
    SEXPECT(late == 0, "%d notes late (4 sample slots never hit the cap)", late);
    SEXPECT(mono, "a slot's notes played out of order");
    SEXPECT(gS.stats().dropped == 0 && gS.stats().skips == 0, "dropped %u skips %u", gS.stats().dropped,
            gS.stats().skips);
    // MIDI legato 1: each note gets its noteOff after one event length
    int offs9 = 0;
    for (const Rec& r : gVoice.off) offs9 += r.slot == 8;
    int ons9 = 0;
    for (const Rec& r : gVoice.on) ons9 += r.slot == 8;
    SEXPECT(offs9 >= ons9 - 4 && offs9 <= ons9, "d9: %d noteOns, %d noteOffs", ons9, offs9);
}

// update() every block (like the device main loop): most calls return at
// once, and nothing is lost or late; an evaluate during the idle stretch
// still switches on time.
void testIdleUpdates() {
    reset();
    if (!load("d1 $ s \"bd*4\"\nd2 $ s \"hh*8\"\nd9 $ n \"0 7\" # s \"midi\" # legato 0.5\n")) return;
    evalSlot(0);
    evalSlot(8);
    const uint32_t mid = (uint32_t)(refSample(Q{5, 2}) / kBlockSamples);
    run((uint32_t)(refSample(Q{7, 1}) / kBlockSamples) + 20, 1, [&](uint32_t b) {
        if (b == mid) evalSlot(1);  // d2 joins at cycle 3
    });
    std::vector<Onset> want;
    refOnsets(0, Q{1, 1}, Q{7, 1}, want);
    refOnsets(8, Q{1, 1}, Q{7, 1}, want);
    refOnsets(1, Q{3, 1}, Q{7, 1}, want);
    sameOnsets(played(0, refSample(Q{7, 1}) - 1), want, "update() every block");
    int late = 0;
    for (const Rec& r : gVoice.on) late += r.late != 0;
    SEXPECT(late == 0, "%d notes late", late);
    const SchedulerStats& st = gS.stats();
    uint32_t calls = (uint32_t)(refSample(Q{7, 1}) / kBlockSamples);
    SEXPECT(st.idleUpdates > calls * 9 / 10, "only %u of ~%u update() calls returned at once", st.idleUpdates,
            calls);
}

// 8 sample slots hitting together: at most 4 starts per block, the rest one
// block later, fairly; MIDI never waits.
void testNoteStartCap() {
    reset();
    std::string text;
    for (int i = 1; i <= 12; i++) text += "d" + std::to_string(i) + " $ s \"bd*4\"\n";
    if (!load(text.c_str())) return;
    for (int i = 0; i < 12; i++) evalSlot(i < 8 ? i : i);
    uint32_t end = (uint32_t)(refSample(Q{17, 1}) / kBlockSamples);
    run(end, 30);
    std::map<uint32_t, int> perBlock;
    int lateCount[16] = {0}, total[16] = {0};
    uint32_t maxLate = 0;
    bool midiLate = false;
    for (const Rec& r : gVoice.on) {
        if (r.slot < kSampleSlots) {
            perBlock[r.at]++;
            lateCount[r.slot] += r.late > 0;
            total[r.slot]++;
            maxLate = std::max(maxLate, r.late);
        } else if (r.late) {
            midiLate = true;
        }
    }
    int maxPer = 0;
    for (auto& kv : perBlock) maxPer = std::max(maxPer, kv.second);
    SEXPECT(maxPer <= 4, "%d sample note starts in one block", maxPer);
    SEXPECT(maxLate == 1, "max lateness %u blocks, want 1", maxLate);
    SEXPECT(!midiLate, "MIDI notes were held back");
    SEXPECT(total[0] == 64, "slot 1 played %d notes, want 64", total[0]);
    for (int i = 0; i < kSampleSlots; i++)
        SEXPECT(lateCount[i] > total[i] / 5 && lateCount[i] < total[i] * 4 / 5,
                "slot %d late %d of %d times (round robin)", i + 1, lateCount[i], total[i]);
}

// Re-evaluating switches exactly at the launch time; nothing lost or doubled.
void testSwitch() {
    struct Mode {
        const char* code;
        int k;  // 0 = d1 $, >0 jumpMod k, <0 jumpIn -k
    } modes[] = {{"d1 $ s \"sd*16\"\n", 0},
                 {"jumpMod 1 4 $ s \"sd*16\"\n", 4},
                 {"jumpIn 1 2 $ s \"sd*16\"\n", -2}};
    for (const Mode& m : modes) {
        for (int rep = 0; rep < 12; rep++) {
            reset();
            if (!load("d1 $ s \"bd*16\"\n")) return;
            evalSlot(0);
            // evaluate at a random time in cycle [2, 4)
            int64_t s0 = refSample(Q{2, 1}), s1 = refSample(Q{4, 1});
            uint32_t evalBlock = (uint32_t)((s0 + rand() % (s1 - s0)) / kBlockSamples);
            if (rep == 0) evalBlock = (uint32_t)(refSample(Q{3, 1}) / kBlockSamples) - 1;  // just before a cycle
            Q sw{0, 1};
            bool done = false;
            run(evalBlock + 1, 25, [&](uint32_t b) {
                if (done || b < evalBlock) return;
                done = true;
                // the launch time, from the exact block time
                Q nowC = gS.cycleAt((int64_t)b * kBlockSamples);
                int64_t f = qfloor(nowC);
                if (m.k == 0) sw = qint(f + 1);
                else if (m.k > 0) sw = qint((f / m.k + 1) * m.k);
                else sw = qint((qint(f) == nowC ? f : f + 1) - m.k);
                load(m.code);
                evalSlot(0);
            });
            if (!done) {  // the main loop skipped past evalBlock
                Q nowC = gS.cycleAt((int64_t)gS.block() * kBlockSamples);
                int64_t f = qfloor(nowC);
                sw = m.k == 0 ? qint(f + 1) : m.k > 0 ? qint((f / m.k + 1) * m.k)
                                                     : qint((qint(f) == nowC ? f : f + 1) - m.k);
                load(m.code);
                evalSlot(0);
            }
            Q endC = sw + qint(2);
            run((uint32_t)(refSample(endC) / kBlockSamples) + 10, 25);
            std::vector<Onset> want;
            if (!load("d1 $ s \"bd*16\"\n")) return;
            refOnsets(0, Q{1, 1}, sw, want);
            load(m.code);
            refOnsets(0, sw, endC, want);
            char what[64];
            snprintf(what, sizeof what, "switch k=%d at %d/%d", m.k, sw.n, sw.d);
            if (!sameOnsets(played(0, refSample(endC) - 1), want, what)) return;
        }
    }
}

// cps change mid-pattern: no gap, no duplicate, new tempo from the anchor.
void testCps() {
    reset();
    if (!load("d1 $ s \"bd*8\"\nd2 $ s \"hh*3\"\n")) return;
    evalSlot(0);
    evalSlot(1);
    uint32_t at = (uint32_t)(refSample(Q{33, 10}) / kBlockSamples);
    run(at, 20);
    gS.setCps(Q{1, 1});
    Q t = gS.anchorCycle();
    SEXPECT(t > gS.cycleAt((int64_t)at * kBlockSamples), "cps change at %d/%d is in the past", t.n, t.d);
    refCps(t, Q{1, 1});
    Q endC{10, 1};
    run((uint32_t)(refSample(endC) / kBlockSamples) + 10, 20);
    std::vector<Onset> want;
    refOnsets(0, Q{1, 1}, endC, want);
    refOnsets(1, Q{1, 1}, endC, want);
    sameOnsets(played(0, refSample(endC) - 1), want, "cps 0.575 -> 1");
    SEXPECT(gS.window() == (Q{1, 8}), "window at cps 1 = %d/%d, want 1/8", gS.window().n, gS.window().d);

    // two quick changes: the second waits for the first
    gS.setCps(Q{1, 2});
    Q t1 = gS.anchorCycle();
    refCps(t1, Q{1, 2});
    gS.setCps(Q{3, 4});
    run((uint32_t)(refSample(t1) / kBlockSamples) + 2, 20);
    gS.update();
    Q t2 = gS.anchorCycle();
    SEXPECT(t1 < t2, "second cps change at %d/%d, first at %d/%d", t2.n, t2.d, t1.n, t1.d);
    refCps(t2, Q{3, 4});
    Q end2 = t2 + qint(3);
    run((uint32_t)(refSample(end2) / kBlockSamples) + 10, 20);
    want.clear();
    refOnsets(0, Q{1, 1}, end2, want);
    refOnsets(1, Q{1, 1}, end2, want);
    sameOnsets(played(0, refSample(end2) - 1), want, "cps 1 -> 0.5 -> 0.75");
}

// Main loop stalls: short ones are covered by the lookahead; long ones drop
// what can't play in time and resume on the grid.
void testStall() {
    reset();
    if (!load("d1 $ s \"hh*16\"\n")) return;
    evalSlot(0);
    const uint32_t blocksPerMs100 = (uint32_t)(0.1 * kFsNum / kFsDen / kBlockSamples);  // ~34
    uint32_t a = (uint32_t)(refSample(Q{2, 1}) / kBlockSamples);
    run(a, 20);
    // 100 ms stall: nothing lost
    for (uint32_t i = 0; i < blocksPerMs100; i++) {
        gVoice.now = gS.block();
        gS.tick(gVoice);
    }
    Q mid{4, 1};
    run((uint32_t)(refSample(mid) / kBlockSamples), 20);
    std::vector<Onset> want;
    refOnsets(0, Q{1, 1}, mid, want);
    sameOnsets(played(0, refSample(mid) - 1), want, "100 ms stall");
    SEXPECT(gS.stats().dropped == 0 && gS.stats().skips == 0, "100 ms stall: dropped %u skips %u",
            gS.stats().dropped, gS.stats().skips);
    // 2 s stall
    uint32_t stallFrom = gS.block();
    for (uint32_t i = 0; i < blocksPerMs100 * 20; i++) {
        gVoice.now = gS.block();
        gS.tick(gVoice);
    }
    uint32_t stallTo = gS.block();
    Q endC{9, 1};
    run((uint32_t)(refSample(endC) / kBlockSamples), 20);
    SEXPECT(gS.stats().skips >= 1, "2 s stall: no horizon skip");
    // every note played is on the grid and on time, once
    std::vector<Onset> grid;
    refOnsets(0, Q{1, 1}, endC, grid);
    std::map<int64_t, int> onGrid;
    for (const Onset& o : grid) onGrid[o.sample] = 0;
    int off = 0, dup = 0, tooLate = 0;
    for (const Rec& r : gVoice.on) {
        auto it = onGrid.lower_bound(r.sample() - 1);
        if (it == onGrid.end() || llabs(it->first - r.sample()) > 1) off++;
        else if (it->second++) dup++;
        if (r.late > 7) tooLate++;
    }
    SEXPECT(off == 0 && dup == 0 && tooLate == 0, "2 s stall: %d off-grid, %d doubled, %d too late", off, dup,
            tooLate);
    // nothing missing outside the stall (+ lookahead + window)
    int missing = 0;
    int64_t gapFrom = (int64_t)stallFrom * kBlockSamples, gapTo = (int64_t)(stallTo + 2) * kBlockSamples;
    for (auto& kv : onGrid)
        if (!kv.second && (kv.first < gapFrom || kv.first >= gapTo)) missing++;
    SEXPECT(missing == 0, "2 s stall: %d notes missing outside the stall", missing);
}

// Denser than a ring holds per window: windows split, the slot waits for
// room, nothing is lost or overwritten.
void testDense() {
    reset();
    if (!load("setcps 1\nd1 $ s \"bd*1024\"\n")) return;
    gS.setCps(Q{1, 1});
    refCps(gS.anchorCycle(), Q{1, 1});
    evalSlot(0);
    Q endC{4, 1};
    run((uint32_t)(refSample(endC) / kBlockSamples) + 10, 5);
    std::vector<Onset> want;
    refOnsets(0, Q{1, 1}, endC, want);
    sameOnsets(played(0, refSample(endC) - 1), want, "bd*1024 at cps 1");
    SEXPECT(gS.stats().splits > 0, "no window splits");
    SEXPECT(gS.stats().dropped == 0, "dense: %u dropped", gS.stats().dropped);
}

// Mono slots: of several starts due in one block only the last plays (sample
// slots); MIDI slots play every note.
void testMono() {
    reset();
    gS.setMonoSlots(true);
    if (!load("d1 $ s \"bd*1024\"\nd9 $ s \"bd*1024\"\n")) return;
    evalSlot(0);
    evalSlot(8);
    Q endC{3, 1};
    run((uint32_t)(refSample(endC) / kBlockSamples) + 10, 5);
    std::vector<Onset> ref;
    refOnsets(0, Q{1, 1}, endC, ref);
    std::sort(ref.begin(), ref.end());
    std::vector<Onset> want;  // last onset per block
    for (size_t i = 0; i < ref.size(); i++)
        if (i + 1 == ref.size() || ref[i + 1].sample / kBlockSamples != ref[i].sample / kBlockSamples)
            want.push_back(ref[i]);
    std::vector<Onset> got, midi;
    for (const Onset& o : played(0, refSample(endC) - 1)) (o.slot == 0 ? got : midi).push_back(o);
    sameOnsets(got, want, "mono bd*1024");
    SEXPECT(want.size() < ref.size() * 3 / 4, "test pattern too sparse (%zu of %zu)", want.size(), ref.size());
    std::vector<Onset> wantMidi;
    refOnsets(8, Q{1, 1}, endC, wantMidi);
    sameOnsets(midi, wantMidi, "MIDI slot not mono");
    SEXPECT(gS.stats().superseded >= ref.size() - want.size(), "superseded %u, want >= %zu", gS.stats().superseded,
            ref.size() - want.size());
    SEXPECT(gS.stats().dropped == 0 && gS.stats().capped == 0, "mono: dropped %u capped %u", gS.stats().dropped,
            gS.stats().capped);
}

// N players per sample slot: of the starts due in one block the last N play;
// noteOffs of overlapping notes stay pending and come back with their
// noteOn's tag (players 1: a new note cancels them, as before).
void testPlayers() {
    reset();
    gS.setSlotPlayers(3);
    if (!load("d1 $ s \"bd*4096\"\n")) return;  // ~7 starts per block
    evalSlot(0);
    Q endC{3, 1};
    run((uint32_t)(refSample(endC) / kBlockSamples) + 10, 5);
    std::vector<Onset> ref;  // one cycle past the end: starts there supersede in the last block
    refOnsets(0, Q{1, 1}, Q{4, 1}, ref);
    std::sort(ref.begin(), ref.end());
    std::vector<Onset> want;  // last 3 onsets per block
    for (size_t i = 0; i < ref.size(); i++) {
        int later = 0;
        for (size_t j = i + 1; j < ref.size() && ref[j].sample / kBlockSamples == ref[i].sample / kBlockSamples; j++)
            later++;
        if (later < 3 && ref[i].sample < refSample(endC) - 1) want.push_back(ref[i]);
    }
    run((uint32_t)(refSample(Q{4, 1}) / kBlockSamples), 5);
    ref.erase(std::remove_if(ref.begin(), ref.end(), [&](const Onset& o) { return o.sample >= refSample(endC) - 1; }),
              ref.end());
    sameOnsets(played(0, refSample(endC) - 1), want, "3 players bd*4096");
    SEXPECT(want.size() < ref.size() * 3 / 4, "test pattern too sparse (%zu of %zu)", want.size(), ref.size());
    SEXPECT(gS.stats().superseded >= ref.size() - want.size(), "superseded %u, want >= %zu", gS.stats().superseded,
            ref.size() - want.size());

    // each start's own voices: 1 -> only the last per block, 2 -> last 2
    for (int v : {1, 2}) {
        reset();
        gS.setSlotPlayers(3);
        std::string code = "d1 $ s \"bd*1536\" # voices " + std::to_string(v) + "\n";
        if (!load(code.c_str())) return;
        evalSlot(0);
        run((uint32_t)(refSample(Q{4, 1}) / kBlockSamples), 5);
        std::vector<Onset> r2;
        refOnsets(0, Q{1, 1}, Q{4, 1}, r2);
        std::sort(r2.begin(), r2.end());
        std::vector<Onset> w2;
        for (size_t i = 0; i < r2.size(); i++) {
            int later = 0;
            for (size_t j = i + 1; j < r2.size() && r2[j].sample / kBlockSamples == r2[i].sample / kBlockSamples; j++)
                later++;
            if (later < v && r2[i].sample < refSample(endC) - 1) w2.push_back(r2[i]);
        }
        std::vector<Onset> g2 = played(0, refSample(endC) - 1);
        sameOnsets(g2, w2, v == 1 ? "3 players, voices 1" : "3 players, voices 2");
    }

    // overlapping notes: every noteOff, with its own note's tag, once
    for (int players : {3, 1}) {
        reset();
        gS.setSlotPlayers(players);
        if (!load("d1 $ n \"0 1 2 3\" # s \"arpy\" # legato 2.5\n")) return;
        evalSlot(0);
        run((uint32_t)(refSample(Q{6, 1}) / kBlockSamples), 5);
        std::vector<uint16_t> seen;
        int wrong = 0;
        for (const Rec& o : gVoice.off) {
            bool ok = false;
            for (const Rec& n : gVoice.on)
                if (n.tag == o.tag && n.note == o.note && n.slot == o.slot) ok = true;
            if (!ok) wrong++;
            seen.push_back(o.tag);
        }
        std::sort(seen.begin(), seen.end());
        const bool dup = std::adjacent_find(seen.begin(), seen.end()) != seen.end();
        SEXPECT(!wrong && !dup, "players %d: %d noteOffs with a wrong tag, duplicates %d", players, wrong, (int)dup);
        const size_t ons = gVoice.on.size(), offs = gVoice.off.size();
        if (players == 3)
            SEXPECT(ons >= 16 && offs + 3 >= ons, "3 players: %zu notes, only %zu noteOffs", ons, offs);
        else
            SEXPECT(offs <= 1, "1 player: %zu noteOffs (a new note cancels them)", offs);
    }
}

// Mute: a muted slot's notes don't play but its timing goes on (after
// unmuting, notes are exactly where the reference has them); others play.
void testMute() {
    reset();
    if (!load("d1 $ s \"bd*4\"\nd2 $ s \"hh*8\"\n")) return;
    evalSlot(0);
    evalSlot(1);
    const uint32_t c2 = (uint32_t)(refSample(Q{2, 1}) / kBlockSamples);
    const uint32_t c3 = (uint32_t)(refSample(Q{3, 1}) / kBlockSamples);
    run(c2, 5);
    gS.setMuted(0, true);
    SEXPECT(gS.muted(0) && !gS.muted(1), "mute flags");
    run(c3, 5);
    gS.setMuted(0, false);
    run((uint32_t)(refSample(Q{5, 1}) / kBlockSamples), 5);
    std::vector<Onset> want, got, ref;
    refOnsets(0, Q{1, 1}, Q{5, 1}, ref);
    for (const Onset& o : ref) {
        const int64_t blk = o.sample / kBlockSamples;
        if (o.slot == 0 && blk >= c2 && blk < c3) continue;  // muted cycle(s)
        if (o.sample < refSample(Q{5, 1}) - 1) want.push_back(o);
    }
    std::vector<Onset> d2ref;
    refOnsets(1, Q{1, 1}, Q{5, 1}, d2ref);
    for (const Onset& o : d2ref)
        if (o.sample < refSample(Q{5, 1}) - 1) want.push_back(o);
    std::sort(want.begin(), want.end());
    got = played(0, refSample(Q{5, 1}) - 1);
    std::sort(got.begin(), got.end());
    sameOnsets(got, want, "d1 muted for a cycle, d2 throughout");
    SEXPECT(gS.stats().muted >= 3, "muted starts counted: %u", gS.stats().muted);
    gS.unmuteAll();
    SEXPECT(!gS.muted(0) && !gS.muted(1), "unmuteAll");
}

// Acid lines on MIDI slots (docs/tidal_acid.md): Slide notes end after the
// next note-on, ties and same-pitch slides extend the held note, a repeated
// pitch still sounding is released before it starts again.
struct AcidLog {
    std::vector<Rec> ons, offs;  // slot 8, in seq order
};
AcidLog acidRun(const char* code, int cycles) {
    reset();
    AcidLog l;
    std::string text = std::string("d9 $ ") + code + "\n";
    if (!load(text.c_str()) || !evalSlot(8)) return l;
    run((uint32_t)(refSample(Q{cycles + 1, 1}) / kBlockSamples) + 20, 3);
    const int64_t end = refSample(Q{cycles + 1, 1}) - 1;  // notes of cycles 1..cycles (offs: all)
    for (const Rec& r : gVoice.on)
        if (r.slot == 8 && r.sample() < end) l.ons.push_back(r);
    for (const Rec& r : gVoice.off)
        if (r.slot == 8) l.offs.push_back(r);
    return l;
}
// the first noteOff of `note` after seq `from`, or nullptr
const Rec* offAfter(const AcidLog& l, uint8_t note, int from) {
    for (const Rec& r : l.offs)
        if (r.note == note && r.seq > from) return &r;
    return nullptr;
}

void testAcid() {
    const uint8_t n0 = hashNote("", 0), n1 = hashNote("", 1), n2 = hashNote("", 2), n3 = hashNote("", 3),
                  n5 = hashNote("", 5);
    SEXPECT(n0 != n1 && n1 != n2 && n2 != n3 && n0 != n5 && n1 != n5, "test notes distinct");
    // a slide note's off goes out after the next note-on; other notes end first
    {
        AcidLog l = acidRun("n \"0 1 2 3\" # legato 1 # slid \"0 1 0 0\"", 3);
        int checked = 0;
        bool ok = l.ons.size() >= 12;
        for (size_t i = 0; ok && i + 1 < l.ons.size(); i++) {
            const Rec* off = offAfter(l, l.ons[i].note, l.ons[i].seq);
            ok = off != nullptr;
            if (!ok) break;
            const bool slide = l.ons[i].note == n1;
            ok = slide ? off->seq > l.ons[i + 1].seq : off->seq < l.ons[i + 1].seq;
            if (slide) ok = ok && off->at <= l.ons[i + 1].at + 1;  // at most a block after the next note-on
            checked++;
        }
        SEXPECT(ok && checked >= 11, "slide order (%zu ons, %d checked)", l.ons.size(), checked);
    }
    // a chain of slides across many block boundaries (ends and onsets round
    // to different blocks now and then): every note still overlaps the next
    {
        AcidLog l = acidRun("n \"{0 1 2 3 5}%64\" # legato 1 # slid \"1\"", 8);
        bool ok = l.ons.size() >= 64 * 7;
        size_t bad = 0;
        for (size_t i = 0; ok && i + 1 < l.ons.size(); i++) {
            const Rec* off = offAfter(l, l.ons[i].note, l.ons[i].seq);
            if (!off || off->seq < l.ons[i + 1].seq || off->at > l.ons[i + 1].at + 1) bad++;
        }
        SEXPECT(ok && bad == 0, "slide chain: %zu ons, %zu not overlapping the next", l.ons.size(), bad);
        SEXPECT(l.offs.size() + 1 >= l.ons.size(), "slide chain: every note ends (%zu offs)", l.offs.size());
    }
    // same-pitch slide = tie: no second note-on, one off at the end of both
    {
        AcidLog l = acidRun("n \"0 0 1 1\" # legato 1 # slid \"1 0 0 0\"", 3);
        size_t c0 = 0, c1 = 0;
        for (const Rec& r : l.ons) (r.note == n0 ? c0 : c1)++;
        SEXPECT(c0 * 2 == c1 && c0 >= 3, "same-pitch slide: %zu note-ons of 0, %zu of 1", c0, c1);
        bool ok = true;
        for (const Rec& r : l.ons)
            if (r.note == n0) {
                const Rec* off = offAfter(l, n0, r.seq);
                // ends just before the first note 1 of the cycle (half a cycle later)
                ok = ok && off && off->at + 2 >= (uint32_t)(r.at + refSample(Q{1, 2}) / kBlockSamples);
            }
        SEXPECT(ok, "same-pitch slide holds over both steps");
        SEXPECT(gS.stats().tied >= 3, "tied counted: %u", gS.stats().tied);
    }
    // ties: no note-on, the held note lasts to the tie's end
    {
        AcidLog l = acidRun("time \"1 0 0 1\" # n \"0 5 5 1\" # legato 1", 3);
        size_t c0 = 0, c5 = 0, c1 = 0;
        for (const Rec& r : l.ons) (r.note == n0 ? c0 : r.note == n5 ? c5 : c1)++;
        SEXPECT(c5 == 0 && c0 >= 3 && c0 == c1, "ties: %zu / %zu / %zu note-ons of 0 / 5 / 1", c0, c5, c1);
        bool ok = c0 > 0;
        for (const Rec& r : l.ons)
            if (r.note == n0) {
                const Rec* off = offAfter(l, n0, r.seq);
                const uint32_t want = (uint32_t)((r.sample() + refSample(Q{3, 4})) / kBlockSamples);
                ok = ok && off && off->at + 1 >= want && off->at <= want + 1;
            }
        SEXPECT(ok, "tied note ends after three steps");
    }
    // a chain of ties across many block boundaries (a note's end can round
    // into the block before its tie): every tie extends, none starts a note
    {
        AcidLog l = acidRun("time \"{1 0}%64\" # n \"{0 1 2 3 5}%64\" # legato 1", 16);
        SEXPECT(l.ons.size() == 32 * 16, "tie chain: %zu note-ons, want %d", l.ons.size(), 32 * 16);
    }
    // a tie with nothing held (after a rest) plays as a note
    {
        AcidLog l = acidRun("time \"~ 0 1 1\" # n \"0 1 2 3\" # legato 1", 3);
        size_t c1 = 0, c2 = 0;
        for (const Rec& r : l.ons) (r.note == n1 ? c1 : c2)++;
        SEXPECT(c1 >= 3 && c2 == 2 * c1, "tie after a rest: %zu note-ons of 1, %zu others", c1, c2);
    }
    // tie then slide: the tied note slides into the next one
    {
        AcidLog l = acidRun("time \"1 0 1 1\" # n \"0 0 2 3\" # slid \"0 1 0 0\" # legato 1", 3);
        bool ok = l.ons.size() >= 9;
        for (size_t i = 0; ok && i + 1 < l.ons.size(); i++)
            if (l.ons[i].note == n0) {
                const Rec* off = offAfter(l, n0, l.ons[i].seq);
                ok = off && off->seq > l.ons[i + 1].seq && l.ons[i + 1].note == n2;
            }
        SEXPECT(ok, "tie then slide: the held note overlaps the next");
    }
    // a pitch still sounding is released before it starts again (was on on off off)
    {
        AcidLog l = acidRun("n \"0 0\" # legato 2", 3);
        bool ok = l.ons.size() >= 6;
        for (size_t i = 0; ok && i + 1 < l.ons.size(); i++) {
            int between = 0;
            for (const Rec& r : l.offs) between += r.seq > l.ons[i].seq && r.seq < l.ons[i + 1].seq;
            ok = between == 1;
        }
        SEXPECT(ok, "retrigger: one note-off between repeated note-ons (%zu ons)", l.ons.size());
    }
    // hush releases a held slide
    {
        reset();
        if (load("d9 $ n \"0 1\" # legato 1 # slid \"1\"\n") && evalSlot(8)) {
            run((uint32_t)(refSample(Q{3, 2}) / kBlockSamples), 3);
            const int alls = gVoice.allOffs;
            gS.hush();
            run((uint32_t)(refSample(Q{2, 1}) / kBlockSamples), 3);
            SEXPECT(gVoice.allOffs == alls + 1, "hush: all notes off");
        }
    }
}

void testHushAndErrors() {
    reset();
    if (!load("d1 $ s \"bd*8\"\nd9 $ n \"0 3\" # s \"midi\" # legato 2\n")) return;
    evalSlot(0);
    evalSlot(8);
    uint32_t h = (uint32_t)(refSample(Q{5, 2}) / kBlockSamples);
    run(h, 10);
    gS.hush();
    size_t before = gVoice.on.size();
    run(h + 2000, 10);
    SEXPECT(gVoice.on.size() == before, "%zu notes after hush", gVoice.on.size() - before);
    SEXPECT(gVoice.allOffs == 1, "allOff called %d times", gVoice.allOffs);
    SEXPECT(!gS.playing(0) && !gS.playing(8), "slots still playing after hush");

    // silence switches like an evaluation: notes until the next cycle
    reset();
    if (!load("d1 $ s \"bd*8\"\n")) return;
    evalSlot(0);
    uint32_t sb = (uint32_t)(refSample(Q{21, 10}) / kBlockSamples);
    run(sb, 10);
    gS.silence(0);
    run(sb + 3000, 10);
    std::vector<Onset> want;
    refOnsets(0, Q{1, 1}, Q{3, 1}, want);
    sameOnsets(played(0, 1LL << 40), want, "silence at 2.1");

    // a query that can't fit even the smallest window fails the slot only
    reset(8);
    if (!load("d1 $ s \"bd*16384\"\nd2 $ s \"sd\"\n")) return;
    evalSlot(0);
    evalSlot(1);
    run((uint32_t)(refSample(Q{3, 1}) / kBlockSamples), 10);
    SEXPECT(gS.error(0) != nullptr, "dense slot with a tiny buffer did not fail");
    SEXPECT(gS.error(1) == nullptr, "d2 failed too");
    int sd = 0;
    for (const Rec& r : gVoice.on) sd += r.slot == 1;
    SEXPECT(sd == 2, "d2 played %d notes, want 2", sd);
}

}  // namespace

// Lit steps (device highlighting): every played entry leaves a record of
// its event's source steps (live node ids), in play order; the ring keeps
// the latest kLitRing when nobody takes them.
void testLit() {
#if TC_EVENT_SRC
    reset();
    static uint16_t litSrc[Scheduler::kLitSrcWords];
    static LitRecord litRing[kLitRing];
    memset(litSrc, 0x5A, sizeof litSrc);  // must not rely on zeroed storage
    gS.setLitStorage(litSrc, litRing);
    // d3's layers come out of the query out of time order (1 1 5 -> 1 5 1):
    // the sort must carry each entry's steps along
    if (!load("d1 $ s \"bd sd\" # n \"0 1\"\n"
              "d2 $ s \"hh*4\"\n"
              "d3 $ n \"[1*2, 5]\" # s \"arpy\"\n"
              // five patterns (an acid line's worth): every one's step lights
              "d4 $ s \"cp\" # n \"2\" # gain \"0.9\" # pan \"0.5\" # speed \"2\"\n"))
        return;
    uint16_t root[4] = {0, 0, 0, 0};
    Error e;
    SEXPECT(gS.evaluate(gEdit, 0, e, &root[0]) && gS.evaluate(gEdit, 1, e, &root[1]) &&
                gS.evaluate(gEdit, 2, e, &root[2]) && gS.evaluate(gEdit, 3, e, &root[3]),
            "evaluate: %s", e.msg);
    uint16_t atoms[3][16];
    int na[3];
    for (int s = 0; s < 3; s++) na[s] = atomOrder(gLive, root[s], atoms[s], 16);
    SEXPECT(na[0] == 4 && na[1] == 2, "atoms: d1 %d (want 4), d2 %d (want 2: hh, 4)", na[0], na[1]);
    auto idx = [&](int s, uint16_t node) {
        for (int k = 0; k < na[s]; k++)
            if (atoms[s][k] == node) return k;
        return -1;
    };
    std::vector<LitRecord> got;
    const uint32_t end = (uint32_t)(refSample(Q{6, 1}) / kBlockSamples);
    run(end, 30, [&](uint32_t) {
        LitRecord buf[64];
        int n;
        while ((n = gS.takeLit(buf, 64)) > 0) got.insert(got.end(), buf, buf + n);
    });
    LitRecord buf[64];
    int n;
    while ((n = gS.takeLit(buf, 64)) > 0) got.insert(got.end(), buf, buf + n);
    SEXPECT(got.size() == gVoice.on.size(), "%zu lit records for %zu notes", got.size(), gVoice.on.size());
    int bad = 0, k1 = 0;
    std::map<int, int> noteOf;
    for (size_t i = 0; i < got.size() && i < gVoice.on.size(); i++) {
        const LitRecord& l = got[i];
        const Rec& r = gVoice.on[i];
        bool ok = l.slot == r.slot && l.block == r.block && l.offset == r.offset;
        if (l.slot == 0) {  // bd / sd with 0 / 1, alternating
            ok = ok && l.n == 2 && idx(0, l.src[0]) == k1 % 2 && idx(0, l.src[1]) == 2 + k1 % 2;
            k1++;
        } else if (l.slot == 1) {
            ok = ok && l.n == 1 && idx(1, l.src[0]) == 0;
        } else if (l.slot == 3) {  // cp, 2, 0.9, 0.5, 2: all five
            ok = ok && l.n == 5;
            for (int k = 0; ok && k < 5; k++) ok = isStepAtom(gLive.at(l.src[k]).kind);
        } else {  // d3: a step's number always plays the same note
            ok = ok && l.slot == 2 && l.n >= 1 && gLive.at(l.src[0]).kind == Kind::MNum;
            const int v = ok ? (int32_t)gLive.at(l.src[0]).a : 0;
            if (ok && noteOf.count(v)) ok = noteOf[v] == r.note;
            if (ok) noteOf[v] = r.note;
        }
        if (!ok && bad++ < 3)
            printf("  lit %zu: slot %d block %u n %d src %d (%s %d) %d (%s %d) (note: slot %d block %u note %d)\n", i,
                   l.slot, l.block, l.n, l.src[0], kindName(gLive.at(l.src[0]).kind), (int32_t)gLive.at(l.src[0]).a,
                   l.src[1], kindName(gLive.at(l.src[1]).kind), (int32_t)gLive.at(l.src[1]).a, r.slot, r.block, r.note);
    }
    SEXPECT(bad == 0, "%d lit records don't match their notes", bad);
    // muted: nothing plays, the steps still come
    {
        const size_t played = gVoice.on.size();
        const int before = gVoice.mutedNotes;
        gS.setMuted(0, true), gS.setMuted(1, true);
        run(gVoice.now + 690, 5);
        int lit = 0;
        for (n = gS.takeLit(buf, 64); n > 0; n = gS.takeLit(buf, 64))
            for (int i = 0; i < n; i++) lit += buf[i].slot < 2;
        SEXPECT(lit > 0 && lit == gVoice.mutedNotes - before, "muted: %d lit, %d notes", lit, gVoice.mutedNotes - before);
        for (size_t i = played; i < gVoice.on.size(); i++) SEXPECT(gVoice.on[i].slot > 1, "a muted slot played");
        gS.unmuteAll();
    }
    // nobody takes them: the latest kLitRing stay
    gVoice.on.clear();
    run((uint32_t)(refSample(Q{60, 1}) / kBlockSamples), 30);
    got.clear();
    while ((n = gS.takeLit(buf, 64)) > 0) got.insert(got.end(), buf, buf + n);
    SEXPECT(gVoice.on.size() > (size_t)kLitRing, "only %zu notes for the overrun test", gVoice.on.size());
    SEXPECT(got.size() == (size_t)kLitRing && got.back().block == gVoice.on.back().block,
            "overrun: %zu records (want %d), last block %u (want %u)", got.size(), kLitRing,
            got.empty() ? 0 : got.back().block, gVoice.on.empty() ? 0 : gVoice.on.back().block);
#endif
}

// Punch-ins: a held `ply 4` / `rev` starts and ends mid-cycle, and the
// pattern keeps its place; the queue ahead is thrown away and refilled.
void testPunch() {
    for (const char* move : {"ply 4", "rev", "fast 2"}) {
        reset();
        char text[256];
        // d1 plain, d2 the same pattern under the move, d3 qtrigger (its start must stay)
        snprintf(text, sizeof text,
                 "d1 $ every 3 (fast 2) $ s \"bd*4 [sd cp]\" # n \"<0 2>\"\n"
                 "d2 $ %s $ every 3 (fast 2) $ s \"bd*4 [sd cp]\" # n \"<0 2>\"\n"
                 "d4 $ %s $ silence\n",
                 move, move);
        if (!load(text)) return;
        evalSlot(0);
        const uint16_t app = gEdit.at(gEdit.block[3]).first;
        const int64_t kLead = 1764;  // 40 ms
        const int nodes0 = gLive.liveNodes();
        const uint32_t on = (uint32_t)(refSample(Q{27, 10}) / kBlockSamples);
        const uint32_t off = (uint32_t)(refSample(Q{53, 10}) / kBlockSamples);
        int64_t onAt = 0, offAt = 0;
        run((uint32_t)(refSample(Q{8, 1}) / kBlockSamples), 6, [&](uint32_t b) {
            if (!onAt && b >= on) {
                uint16_t from = 0, to = 0;
                SEXPECT(!gS.punch(0, gEdit, 0, kLead), "nothing to take off yet");
                onAt = (int64_t)b * kBlockSamples + kLead;
                SEXPECT(gS.punch(0, gEdit, app, kLead, &from, &to), "%s: punch", move);
                uint16_t a[32], c[32];
                SEXPECT(atomOrder(gLive, from, a, 32) == atomOrder(gLive, to, c, 32), "%s: copy's steps", move);
                SEXPECT(!gS.punch(0, gEdit, app, kLead), "%s: a switch is pending", move);
            } else if (onAt && !offAt && b >= off) {
                SEXPECT(gS.punched(0), "%s: punched", move);
                offAt = (int64_t)b * kBlockSamples + kLead;
                SEXPECT(gS.punch(0, gEdit, 0, kLead), "%s: release", move);
            }
        });
        SEXPECT(!gS.punched(0), "%s: off", move);
        SEXPECT(gLive.liveNodes() == nodes0, "%s: %d nodes, %d before", move, gLive.liveNodes(), nodes0);
        SEXPECT(gS.stats().dropped == 0, "%s: %u dropped", move, gS.stats().dropped);
        for (const Rec& r : gVoice.on) SEXPECT(r.late <= 2, "%s: a note %u blocks late", move, r.late);
        // d1's notes: the plain pattern outside [onAt, offAt), the moved one inside
        std::vector<Onset> plain, moved, want;
        refOnsets(0, Q{1, 1}, Q{8, 1}, plain);
        refOnsets(1, Q{1, 1}, Q{8, 1}, moved);
        const int64_t slack = refSample(Q{1, 1}) / Scheduler::kNowGrid + 2;  // the switch rounds down to the grid
        auto near = [&](int64_t s) { return llabs(s - onAt) <= slack || llabs(s - offAt) <= slack; };
        for (Onset o : plain)
            if ((o.sample < onAt || o.sample >= offAt) && !near(o.sample)) want.push_back(o);
        for (Onset o : moved)
            if (o.sample >= onAt && o.sample < offAt && !near(o.sample)) want.push_back(Onset{0, o.sample, 0});
        std::vector<Onset> got;
        for (Onset o : played(refSample(Q{1, 1}) - 1, refSample(Q{8, 1}) - 1)) {
            if (near(o.sample)) continue;
            if (o.sample >= onAt && o.sample < offAt) o.note = 0;  // mapEvent hashes by slot-free name: compared by time
            got.push_back(o);
        }
        sameOnsets(got, want, move);
    }
    {  // a punch that is too much: the plain pattern plays on, without a gap
        reset();
        if (!load("d1 $ s \"bd*4\"\nd2 $ ply 90 $ ply 90 $ silence\n")) return;
        evalSlot(0);
        run((uint32_t)(refSample(Q{3, 2}) / kBlockSamples), 6);
        const int nodes0 = gLive.liveNodes();
        SEXPECT(gS.punch(0, gEdit, gEdit.at(gEdit.block[1]).first, 1764), "punch");
        run((uint32_t)(refSample(Q{4, 1}) / kBlockSamples), 6);
        SEXPECT(gS.takePunchFailed() == 1 && !gS.takePunchFailed(), "reported once");
        SEXPECT(!gS.error(0) && gS.playing(0), "no error: it plays");
        SEXPECT(gLive.liveNodes() == nodes0, "%d nodes, %d before", gLive.liveNodes(), nodes0);
        std::vector<Onset> want, got = played(refSample(Q{2, 1}) - 1, refSample(Q{4, 1}) - 1);
        refOnsets(0, Q{2, 1}, Q{4, 1}, want);
        sameOnsets(got, want, "too much");
        SEXPECT(gS.punch(0, gEdit, 0, 1764), "and it can be taken off");
        run((uint32_t)(refSample(Q{5, 1}) / kBlockSamples), 6);
        SEXPECT(!gS.punched(0) && gLive.liveNodes() == nodes0, "off");
        // the stack's floor: an error, not a crash
        volatile char here = 0;
        engineSetStackFloor((uintptr_t)&here - 3000);
        Error e;
        static Event out[64];
        const int n = queryPattern(gEdit, gEdit.at(gEdit.block[0]).first, Arc{Q{0, 1}, Q{1, 1}}, out, 64, e);
        engineSetStackFloor(0);
        SEXPECT(n < 0 && strstr(e.msg, "too deeply"), "stack floor: %d %s", n, e.msg);
        // a song's block with every layer on (cycle 0): 22 KB on the Tracker,
        // which has about 28 (it was 35 and stopped). About 25 KB here at -O2, was 36.
        if (!load("d1 $ loopAt 1 $ every 15 rev $ every' 32 31 (hurry 0.5) $ every' 64 62 (hurry 0.5) "
                  "$ every 8 (scramble 8) $ every' 16 15 (scramble 4) $ foldEvery [4, 11] (jux (rev . (# gain 0.6))) "
                  "$ slice 8 \"{0 1 2 1 0 [2 2]}%8\" $ s \"breaks165\" # speed 0.9486 # gain 0.8 # legato 1 "
                  "# crush 12 # shape 0.9 # distort 0.4\n")) return;
#if defined(__x86_64__) && defined(__OPTIMIZE__)
        engineSetStackFloor((uintptr_t)&here - 31 * 1024);
#endif
        Error e2;
        const int n2 = queryPattern(gEdit, gEdit.at(gEdit.block[0]).first, Arc{Q{0, 1}, Q{1, 16}}, out, 64, e2);
        engineSetStackFloor(0);
        SEXPECT(n2 > 0, "nested layers fit the stack: %d %s", n2, e2.msg);
    }
    // evaluate over a held punch: the new pattern, no punch left
    reset();
    if (!load("d1 $ s \"bd*4\"\nd2 $ ply 2 $ silence # n 3\n")) return;
    evalSlot(0);
    run((uint32_t)(refSample(Q{3, 2}) / kBlockSamples), 6);
    const int nodes0 = gLive.liveNodes();
    SEXPECT(gS.punch(0, gEdit, gEdit.at(gEdit.block[1]).first, 1000), "punch");
    run((uint32_t)(refSample(Q{17, 10}) / kBlockSamples), 6);
    evalSlot(0);
    SEXPECT(!gS.punch(0, gEdit, 0, 1000), "no release while an evaluate waits");
    run((uint32_t)(refSample(Q{5, 2}) / kBlockSamples), 6);
    SEXPECT(!gS.punched(0) && gS.playing(0) && gLive.liveNodes() == nodes0, "evaluate over a punch: %d nodes, %d before",
            gLive.liveNodes(), nodes0);
    uint32_t at = 0;
    SEXPECT(gS.nextStart(0, at) && at >= gS.block() && !gS.nextStart(7, at), "nextStart");
    // code without a silence is refused; a drop: the punch comes off at the bar, not before
    SEXPECT(!gS.punch(0, gEdit, gEdit.at(gEdit.block[0]).first, 1000), "code without a silence");
    SEXPECT(gLive.liveNodes() == nodes0, "refused: %d nodes, %d before", gLive.liveNodes(), nodes0);
    const uint16_t code2 = gEdit.at(gEdit.block[1]).first;
    SEXPECT(gS.punch(0, gEdit, code2, 1000), "punch before the drop");
    run((uint32_t)(refSample(Q{27, 10}) / kBlockSamples), 6);
    gVoice.on.clear();
    SEXPECT(gS.punch(0, gEdit, 0, 1000, nullptr, nullptr, Q{3, 1}), "drop at 3");
    run((uint32_t)(refSample(Q{29, 10}) / kBlockSamples), 6);
    // the drop is queued: one more punch counts from it on
    SEXPECT(gS.punch(0, gEdit, code2, 1000), "punch between the drop and its bar");
    run((uint32_t)(refSample(Q{4, 1}) / kBlockSamples) + 1, 6);
    const int before = (int)played(0, refSample(Q{3, 1}) - 2).size();
    const int in = (int)played(refSample(Q{3, 1}) - 1, refSample(Q{4, 1}) - 1).size();
    SEXPECT(before == 2 && in == 8, "drop at the bar: %d notes before, %d in the cycle after", before, in);
    // hush with a punch held
    SEXPECT(gS.punch(0, gEdit, gEdit.at(gEdit.block[1]).first, 1000), "punch again");
    gS.hush();
    SEXPECT(!gS.punched(0) && gLive.liveNodes() == 0, "hush: %d nodes left", gLive.liveNodes());
}

// ---- an outside MIDI clock (docs/tidal_midi_clock.md) ----
// The device's glue (core/tidal/tidal_player.cpp) around a clock with uneven
// pulses. Real time is in blocks; notes are logged with the one they played in.
struct Outside {
    ClockFollow f;
    double now = 0, next = 0, bpm = 120, jitter = 0;  // next: the next pulse; jitter: blocks, +-
    double due = 0;
    bool clockOn = true, sends = true;
    int fill = 0;           // blocks the main loop takes for a restart
    int busy = 0;
    int32_t base = 0;
    float part = 0, per = 0;
    int64_t s0 = 0;
    std::vector<std::pair<double, Rec>> heard;
    int cuts = 0;
    static constexpr double kPerSecond = 750000.0 / 17 / kBlockSamples;

    double pulseBlocks() const { return kPerSecond * 60 / bpm / 24; }
    void snap() {
        s0 = (int64_t)(gS.block() + 1) * kBlockSamples;
        const Q c = gS.cycleAt(s0), cps = gS.cpsAt(c);
        const int64_t p = (int64_t)c.n * 96;
        base = (int32_t)(p / c.d);
        part = (float)(p % c.d) / (float)c.d;
        per = (float)((double)cps.n / cps.d * 96 / kPerSecond);
    }
    void pulseTime() { due = next + jitter * (2.0 * rand() / RAND_MAX - 1); }
    void block() {
        // interrupt
        while (sends && due <= now) f.clock(), next += pulseBlocks(), pulseTime();
        int n = f.step(base, part + (float)((int64_t)gS.block() * kBlockSamples - s0) / kBlockSamples * per, per, 0,
                       clockOn, true);
        if (f.takeCut()) gS.quiet(gVoice), cuts++;
        while (n--) {
            const size_t had = gVoice.on.size();
            gVoice.now = gS.block();
            gS.tick(gVoice);
            for (size_t i = had; i < gVoice.on.size(); i++) heard.push_back({now, gVoice.on[i]});
        }
        now++;
        // main loop
        uint32_t id;
        int32_t at;
        if (f.wanted(id, at)) {
            if (busy < fill) return (void)busy++;
            busy = 0;
            gS.restart(qmake(at, 96));
            gS.update();
            snap();
            f.ready(id);
        }
        if (f.settled()) {
            const int bpm10 = (int)(f.perBlock() * kPerSecond * 25 + 0.5);
            const Q cps = gS.cps();
            if (fabs((double)cps.n / cps.d * 2400 - bpm10) >= 2.5) gS.setCps(qmake(bpm10, 2400));
        }
        gS.update();
        if ((int64_t)now % 7 == 0) snap();
    }
    void run(double seconds) {
        for (double end = now + seconds * kPerSecond; now < end;) block();
    }
    // farthest a note since `from` was from the clock's 1/16s (a note every 6 pulses), in blocks
    double worst(double from) const {
        double w = 0;
        for (const auto& h : heard) {
            if (h.first < from) continue;
            const double d = (h.first - next) / (pulseBlocks() * 6);  // next: some pulse, on a multiple of ...
            const double q = d * 6 - floor(d * 6 + 0.5);              // ... one: from the nearest pulse
            w = std::max(w, fabs(q) * pulseBlocks());
        }
        return w;
    }
    int late() const {
        int n = 0;
        for (const auto& h : heard) n += h.second.late > 0;
        return n;
    }
};

void outside(Outside& o, const char* code, Q cps) {
    reset();
    gS.setCps(cps);
    load(code);
    evalSlot(0);
    gS.update();
    o.snap();
    o.pulseTime();
}

void testOutsideClock() {
    const double kSec = Outside::kPerSecond;
    for (double jitter : {0.0, 0.35, 1.0})  // 0, +-1 and +-2.9 ms
        for (double bpm : {61.3, 120.0, 174.0, 240.0}) {
            Outside o;
            o.bpm = bpm, o.jitter = jitter;
            outside(o, "d1 $ s \"bd*16\"\n", Q{23, 40});
            o.run(8);
            const double from = o.now, before = (double)o.heard.size();
            o.run(20);
            const double w = o.worst(from), n = o.heard.size() - before, want = bpm / 60 * 4 * 20;
            SEXPECT(w < 1.6 + jitter * 0.6, "%.1f BPM +-%.2f blocks: a note %.2f blocks off", bpm, jitter, w);
            SEXPECT(fabs(n - want) <= 1, "%.1f BPM: %.0f notes in 20 s, want %.1f", bpm, n, want);
            SEXPECT(gS.stats().dropped == 0, "%.1f BPM: %u notes dropped", bpm, gS.stats().dropped);
            const double got = (double)gS.cps().n / gS.cps().d * 240;
            SEXPECT(fabs(got - bpm) < 0.5, "%.1f BPM +-%.2f: setcps went to %.2f", bpm, jitter, got);
        }
    {  // another tempo: the queued notes go along
        Outside o;
        o.jitter = 0.35;
        outside(o, "d1 $ s \"bd*16\"\n", Q{1, 2});
        o.run(6);
        for (double bpm : {126.0, 100.0, 150.0}) {
            o.bpm = bpm;
            const double at = o.now;
            o.run(1.5);
            const double during = o.worst(at);
            const double from = o.now;
            o.run(4);
            SEXPECT(o.worst(from) < 1.9, "to %.0f BPM: %.2f blocks off after 1.5 s", bpm, o.worst(from));
            SEXPECT(during < 8, "to %.0f BPM: %.2f blocks off on the way", bpm, during);
        }
        SEXPECT(gS.stats().dropped == 0, "tempo changes: %u notes dropped", gS.stats().dropped);
        // the clock goes away: the music goes on at its tempo
        o.sends = false;
        const size_t had = o.heard.size();
        o.run(8);
        SEXPECT(!o.f.following() && abs((int)(o.heard.size() - had) - 80) <= 1, "without a clock: %d notes in 8 s, want 80",
                (int)(o.heard.size() - had));
    }
    {  // Stop, Start: the first note is on the first pulse
        Outside o;
        outside(o, "d1 $ s \"<bd sn hh cp>*4\"\n", Q{1, 2});
        o.run(5.3);
        o.f.stop();
        o.run(1);
        SEXPECT(o.cuts == 1 && o.f.held(), "Stop: %d cuts", o.cuts);
        size_t had = o.heard.size();
        o.run(2);
        SEXPECT(o.heard.size() == had, "stopped: %d notes", (int)(o.heard.size() - had));
        // evaluated while stopped: from the first beat on
        load("d1 $ s \"<sn bd hh cp>*4\"\n");
        evalSlot(0);
        gS.switchNow(0, 0);
        o.run(0.5);
        o.f.start();
        const double pulse = ceil(o.next);
        o.run(3);
        SEXPECT(o.heard.size() > had && o.heard[had].first == pulse && o.heard[had].second.note == hashNote("sn", 0),
                "Start: the first note in block %.0f, want %.0f", o.heard.size() > had ? o.heard[had].first : -1, pulse);
        SEXPECT(gS.cycleAt((int64_t)gS.block() * kBlockSamples) < (Q{8, 5}), "Start: from the first cycle");
        // Continue: where it stopped (1.5 cycles), from the next pulse on
        o.f.stop();
        const Q was = gS.cycleAt((int64_t)gS.block() * kBlockSamples);
        o.run(1);
        o.f.resume();
        o.run(0.1);
        const Q is = gS.cycleAt((int64_t)gS.block() * kBlockSamples);
        SEXPECT(!(is < was) && is < was + (Q{1, 10}), "Continue: at %.3f, stopped at %.3f", (double)is.n / is.d,
                (double)was.n / was.d);
        // a song position (bar 3) and Continue
        o.f.stop();
        o.f.songPosition(32);
        o.run(0.5);
        had = o.heard.size();
        o.f.resume();
        o.run(1);
        const Q bar3 = gS.cycleAt((int64_t)gS.block() * kBlockSamples);
        SEXPECT(o.heard.size() == had + 2 && !(bar3 < Q{2, 1}) && bar3 < (Q{13, 5}), "from bar 3: at %.3f after a second",
                (double)bar3.n / bar3.d);
        // hush lets go of it
        o.f.stop();
        o.run(0.2);
        o.f.release();
        had = o.heard.size();
        o.run(2);
        SEXPECT(o.heard.size() > had && o.worst(o.now - kSec) < 1.6, "let go: plays, on the clock (%.2f)", o.worst(o.now - kSec));
    }
    {  // Start while it plays, a main loop that takes 60 ms for it
        Outside o;
        outside(o, "d1 $ s \"bd*16\"\n", Q{1, 2});
        o.run(5.2);
        o.fill = 20;
        const size_t had = o.heard.size();
        const double at = o.now;
        o.next = at + 1, o.pulseTime();
        o.f.start();
        o.run(4);
        SEXPECT(o.heard.size() > had && o.heard[had].first < at + 26 && o.heard[had].second.late == 0,
                "Start while playing: the first note after %.0f blocks", o.heard[had].first - at);
        SEXPECT(o.worst(at + 0.4 * kSec) < 1.6, "Start while playing: %.2f blocks off after 0.4 s", o.worst(at + 0.4 * kSec));
    }
    {  // Transport in without a clock: at its own tempo
        Outside o;
        o.sends = o.clockOn = false;
        outside(o, "d1 $ s \"bd*4\"\n", Q{1, 2});
        o.run(1);
        o.f.stop();
        o.run(1);
        const size_t had = o.heard.size();
        o.f.start();
        o.run(1.9);
        SEXPECT(o.heard.size() == had + 4, "Start without a clock: %d notes in a bar, want 4", (int)(o.heard.size() - had));
    }
}

// A set of many pages, each with sounds of its own: the names of what no longer
// plays make room (LoadTest, page 25: "live program full")
void testManyNames() {
    reset();
    if (!load("d2 $ s \"stays\"\n")) return;
    evalSlot(1);
    for (int page = 0; page < 60; page++) {
        char t[128];
        int n = snprintf(t, sizeof t, "d1 $ s \"");
        for (int i = 0; i < 8; i++) n += snprintf(t + n, sizeof t - n, "p%dx%d ", page, i);
        snprintf(t + n, sizeof t - n, "\"\n");
        if (!load(t) || !evalSlot(0)) return;
        run(gS.block() + 1600, 10);  // the switch has happened
        uint16_t now, next;
        std::string got;
        for (int i = 0; i < 2; i++) {
            gS.playingRoots(i, now, next);
            forEachSound(gLive, now, [](void* to, const Program& p, uint16_t w) {
                *static_cast<std::string*>(to) += std::string(p.str((int)p.at(w).a)) + " ";
            }, &got);
        }
        SEXPECT("d1 $ s \"" + got.substr(0, got.size() - 6) + "\"\n" == t && got.substr(got.size() - 6) == "stays ",
                "page %d plays %s", page, got.c_str());
    }
}

void testScheduler(int& pass, int& fail) {
    gPassP = &pass;
    gFailP = &fail;
    int f0 = fail;
    srand(1234);
    testConversion();
    testPlayback();
    testNoteStartCap();
    testSwitch();
    testCps();
    testStall();
    testDense();
    testMono();
    testPlayers();
    testMute();
    testPunch();
    testIdleUpdates();
    testHushAndErrors();
    testManyNames();
    testLit();
    testAcid();
    testOutsideClock();
    printf("scheduler: %s\n", fail == f0 ? "ok" : "FAILED");
}
