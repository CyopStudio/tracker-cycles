// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// core/libs/Audio/player_pan.h: each of a track's players keeps its own pan
// (`jux` on the Original Tracker), and the track is only split while they differ.
#include <stdio.h>
#include <stdlib.h>

#include "../../core/libs/Audio/player_pan.h"

namespace {
int gPass = 0, gFail = 0;
#define PEXPECT(c, ...)                                 \
    do {                                                \
        if (c) gPass++;                                 \
        else {                                          \
            gFail++;                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

using Pan = PlayerPan<3>;
constexpr int32_t U = Pan::kUnity;
constexpr int kBlock = 128;

// what player i gets on a side at the start and the end of the block
void sides(const Pan& p, int i, int side, int32_t& from, int32_t& to) {
    int32_t step;
    p.ramp(i, side, kBlock, from, step);
    to = from + step * kBlock;
    if (!p.split()) {  // the last node pans the mono track
        from = (int32_t)(((int64_t)from * p.track(side)) >> 16);
        to = (int32_t)(((int64_t)to * p.track(side)) >> 16);
    }
}

void expectSides(const Pan& p, int i, int32_t l, int32_t r, const char* what) {
    const int32_t want[2] = {l, r};
    for (int side = 0; side < 2; side++) {
        int32_t from, to;
        sides(p, i, side, from, to);
        PEXPECT(abs(from - want[side]) <= 1 && abs(to - want[side]) <= kBlock, "%s: player %d side %d: %d..%d, not %d",
                what, i, side, (int)from, (int)to, (int)want[side]);
    }
}

void after(Pan& p, uint32_t present) {
    for (int i = 0; i < 3; i++)
        if (present & (1u << i)) p.settle(i);
}
}  // namespace

void testPlayerPan(int& pass, int& fail) {
    {  // jux: both copies in one block, the right one quieter
        Pan p;
        p.volume(0, U / 2), p.pan(0, U, 0);
        p.volume(1, U / 4), p.pan(1, 0, U);
        PEXPECT(p.plan(3) == Pan::kSplit && p.split() && p.snap(), "jux: split at once");
        expectSides(p, 0, U / 2, 0, "jux");
        expectSides(p, 1, 0, U / 4, "jux");
        PEXPECT(p.send() == 1 << 14, "jux: the sends get both whole, not %d", (int)p.send());
        after(p, 3);
        PEXPECT(p.plan(3) == Pan::kSame, "stays split");
        after(p, 3);
        // the left one ends: mono, on the right
        PEXPECT(p.plan(2) == Pan::kJoin && !p.split() && p.snap() && !p.track(0) && p.track(1) == U, "join");
        expectSides(p, 1, 0, U / 4, "after the join");
        after(p, 2);
    }
    {  // one note at a time, or equal pans: never split; no slide from the last note's side
        Pan p;
        p.volume(0, U), p.pan(0, U, 0);
        PEXPECT(p.plan(1) == Pan::kSame && p.snap() && p.track(0) == U && !p.track(1), "hard left from the start");
        after(p, 1);
        PEXPECT(p.plan(1) == Pan::kSame && !p.snap(), "goes on");
        after(p, 1);
        p.silent();
        p.volume(2, U), p.pan(2, 0, U);
        PEXPECT(p.plan(4) == Pan::kSame && p.snap() && !p.track(0) && p.track(1) == U, "hard right after a gap");
        after(p, 4);
        p.volume(1, U), p.pan(1, 0, U);
        PEXPECT(p.plan(6) == Pan::kSame && !p.split() && p.send() == 1 << 14, "equal pans stay mono");
        after(p, 6);
    }
    {  // a tail keeps its side when a note elsewhere starts
        Pan p;
        p.volume(0, U), p.pan(0, U, 0);
        p.plan(1), after(p, 1);
        p.volume(1, U), p.pan(1, U, U);
        PEXPECT(p.plan(3) == Pan::kSplit && p.track(0) == U && !p.track(1), "the mono pan until now");
        expectSides(p, 0, U, 0, "tail");
        expectSides(p, 1, U, U, "new note");
        // left 1 + 1, right 0 + 1: two notes, so 2/3 of the sides' sum
        PEXPECT(abs(p.send() - (1 << 14) * 2 / 3) <= 1, "send level %d", (int)p.send());
        after(p, 3);
        // a pan that moves (its LFO) slides over a block
        p.pan(1, U / 2, U);
        PEXPECT(p.plan(3) == Pan::kSame, "still split");
        int32_t from, to;
        sides(p, 1, 0, from, to);
        PEXPECT(from == U && abs(to - U / 2) <= kBlock, "slides %d..%d", (int)from, (int)to);
        after(p, 3);
        // the same player's next note jumps
        p.volume(1, U), p.pan(1, 0, U);
        p.plan(3);
        expectSides(p, 1, 0, U, "retrigger");
        after(p, 3);
    }
    {  // the loudest there is, and silence
        Pan p;
        for (int i = 0; i < 3; i++) p.volume(i, 16 * U), p.pan(i, U, i ? U : 0);
        p.plan(7);
        for (int i = 0; i < 3; i++) expectSides(p, i, 16 * U, i ? 16 * U : 0, "loud");
        PEXPECT(abs(p.send() - (1 << 14) * 3 / 5) <= 1, "loud send level %d", (int)p.send());
        after(p, 7);
        for (int i = 0; i < 3; i++) p.volume(i, 0);
        p.plan(7);
        PEXPECT(p.send() == 1 << 14, "volume 0 doesn't divide by 0");
    }
    pass += gPass;
    fail += gFail;
}
