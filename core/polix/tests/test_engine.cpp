// Host unit tests for the tracker-polix engine. Expected values come from the Metropolix
// manual v1.6.5 (page numbers in comments); see docs/polix_test_vectors.md.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../engine/polix_accum.h"
#include "../engine/polix_gates.h"
#include "../engine/polix_order.h"
#include "../engine/polix_track.h"

using namespace polix;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK_EQ_STR(actual, expected, what)                                                          \
    do                                                                                                \
    {                                                                                                 \
        g_checks++;                                                                                   \
        const std::string a_ = (actual), e_ = (expected);                                             \
        if (a_ != e_)                                                                                 \
        {                                                                                             \
            g_failures++;                                                                             \
            std::printf("FAIL %s\n  expected: %s\n  actual:   %s\n", (what), e_.c_str(), a_.c_str()); \
        }                                                                                             \
    } while (0)

#define CHECK(cond, what)                       \
    do                                          \
    {                                           \
        g_checks++;                             \
        if (!(cond))                            \
        {                                       \
            g_failures++;                       \
            std::printf("FAIL %s\n", (what));   \
        }                                       \
    } while (0)

static std::string join(const std::vector<int>& v)
{
    std::string s;
    for (size_t i = 0; i < v.size(); i++)
    {
        if (i)
            s += ' ';
        s += std::to_string(v[i]);
    }
    return s;
}

// ---------------------------------------------------------------- orders (p.71-74)

static std::string cycleString(Order o, Direction d, int n = 8)
{
    Rng rng;
    uint8_t buf[kMaxOrderCycle];
    const int len = buildOrderCycle(o, d, n, buf, rng);
    std::vector<int> v;
    for (int i = 0; i < len; i++)
        v.push_back(buf[i] + 1); // 1-based stage numbers like the manual
    return join(v);
}

static void testOrders()
{
    struct Case
    {
        Order order;
        const char* fwd;
        const char* rev;
    };
    // Spaces removed from the manual's grouped notation ("123 234" -> "1 2 3 2 3 4").
    const Case cases[] = {
        { Order::Linear, "1 2 3 4 5 6 7 8", "8 7 6 5 4 3 2 1" },
        { Order::PingPong, "1 2 3 4 5 6 7 8 8 7 6 5 4 3 2 1", "8 7 6 5 4 3 2 1 1 2 3 4 5 6 7 8" },
        { Order::Pendulum, "1 2 3 4 5 6 7 8 7 6 5 4 3 2", "8 7 6 5 4 3 2 1 2 3 4 5 6 7" },
        { Order::OddEven, "1 3 5 7 2 4 6 8", "8 6 4 2 7 5 3 1" },
        { Order::JumpBy2, "1 3 5 7", "8 6 4 2" },
        { Order::JumpBy3, "1 4 7 2 5 8 3 6", "8 5 2 7 4 1 6 3" },
        { Order::JumpBy4, "1 5", "8 4" },
        { Order::JumpBy5, "1 6 3 8 5 2 7 4", "8 3 6 1 4 7 2 5" },
        { Order::Hopscotch, "1 3 2 4 3 5 4 6 5 7 6 8 7 1 8 2", "8 6 7 5 6 4 5 3 4 2 3 1 2 8 1 7" },
        { Order::Arp3Shift1, "1 2 3 2 3 4 3 4 5 4 5 6 5 6 7 6 7 8 7 8 1 8 1 2",
          "8 7 6 7 6 5 6 5 4 5 4 3 4 3 2 3 2 1 2 1 8 1 8 7" },
        { Order::Arp4Shift2, "1 2 3 4 2 3 4 5 3 4 5 6 4 5 6 7 5 6 7 8 6 7 8 1 7 8 1 2 8 1 2 3",
          "8 7 6 5 7 6 5 4 6 5 4 3 5 4 3 2 4 3 2 1 3 2 1 8 2 1 8 7 1 8 7 6" },
        { Order::Arp4Shift1, "1 2 3 4 3 4 5 6 5 6 7 8 7 8 1 2", "8 7 6 5 6 5 4 3 4 3 2 1 2 1 8 7" },
        { Order::Converge, "1 8 2 7 3 6 4 5", "8 1 7 2 6 3 5 4" },
        { Order::Diverge, "4 5 3 6 2 7 1 8", "5 4 6 3 7 2 8 1" },
        { Order::Growing, "1 1 2 1 2 3 1 2 3 4 1 2 3 4 5 1 2 3 4 5 6 1 2 3 4 5 6 7 1 2 3 4 5 6 7 8",
          "8 8 7 8 7 6 8 7 6 5 8 7 6 5 4 8 7 6 5 4 3 8 7 6 5 4 3 2 8 7 6 5 4 3 2 1" },
        { Order::Shrinking, "1 2 3 4 5 6 7 8 1 2 3 4 5 6 7 1 2 3 4 5 6 1 2 3 4 5 1 2 3 4 1 2 3 1 2 1",
          "8 7 6 5 4 3 2 1 8 7 6 5 4 3 2 8 7 6 5 4 3 8 7 6 5 4 8 7 6 5 8 7 6 8 7 8" },
        { Order::PedalPoint, "1 2 1 3 1 4 1 5 1 6 1 7 1 8", "8 7 8 6 8 5 8 4 8 3 8 2 8 1" },
    };
    for (const Case& c : cases)
    {
        char what[64];
        std::snprintf(what, sizeof what, "order %d forward", static_cast<int>(c.order));
        CHECK_EQ_STR(cycleString(c.order, Direction::Forward), c.fwd, what);
        std::snprintf(what, sizeof what, "order %d reverse", static_cast<int>(c.order));
        CHECK_EQ_STR(cycleString(c.order, Direction::Reverse), c.rev, what);
    }

    // Shuffle: a permutation that repeats until restart (p.73).
    {
        Rng rng(1234);
        OrderWalker w;
        w.configure(Order::Shuffle, Direction::Forward, 8, rng);
        std::vector<int> first, second;
        for (int i = 0; i < 8; i++)
            first.push_back(w.next(rng));
        for (int i = 0; i < 8; i++)
            second.push_back(w.next(rng));
        CHECK_EQ_STR(join(first), join(second), "shuffle repeats its permutation");
        std::vector<int> sorted = first;
        std::sort(sorted.begin(), sorted.end());
        CHECK_EQ_STR(join(sorted), "0 1 2 3 4 5 6 7", "shuffle is a permutation");
    }

    // Quasi Random: never the same stage twice in a row when more than 2 stages (p.73).
    {
        Rng rng(99);
        OrderWalker w;
        w.configure(Order::QuasiRandom, Direction::Forward, 4, rng);
        int prev = -1;
        bool repeat = false, inRange = true;
        for (int i = 0; i < 2000; i++)
        {
            const int p = w.next(rng);
            repeat |= (p == prev);
            inRange &= (p >= 0 && p < 4);
            prev = p;
        }
        CHECK(!repeat, "quasi random never repeats");
        CHECK(inRange, "quasi random in range");
    }

    // Brownian: steps of -1/0/+1 (wrapping), trending forward (50/25/25, p.73).
    {
        Rng rng(7);
        OrderWalker w;
        w.configure(Order::Brownian, Direction::Forward, 8, rng);
        int prev = w.next(rng);
        bool ok = prev == 0;
        int fwd = 0, stay = 0, back = 0;
        for (int i = 0; i < 4000; i++)
        {
            const int p = w.next(rng);
            const int d = ((p - prev) % 8 + 8) % 8;
            if (d == 1)
                fwd++;
            else if (d == 0)
                stay++;
            else if (d == 7)
                back++;
            else
                ok = false;
            prev = p;
        }
        CHECK(ok, "brownian starts at stage 1 and moves by at most one");
        CHECK(fwd > 1800 && fwd < 2200 && stay > 850 && stay < 1150 && back > 850 && back < 1150,
              "brownian 50/25/25");
    }
}

// ---------------------------------------------------------------- track stepping (p.75-78, 88)

static std::string playStages(TrackConfig cfg, int pulses)
{
    Rng rng;
    TrackPlayer t;
    t.configure(cfg, rng);
    t.reset(rng);
    std::vector<int> v;
    for (int i = 0; i < pulses; i++)
    {
        const PulseEvent e = t.onGlobalPulse(rng);
        v.push_back(e.played ? e.stage + 1 : 0);
    }
    return join(v);
}

static void testTrack()
{
    TrackConfig cfg;
    CHECK_EQ_STR(playStages(cfg, 10), "1 2 3 4 5 6 7 8 1 2", "linear 8 stages");

    // p.75: STAGES = 3, PULSES = 4, every pulse count 1: S1 S2 S3 S1 | S1 S2 S3 S1
    cfg.stages = 3;
    cfg.pulses = 4;
    CHECK_EQ_STR(playStages(cfg, 12), "1 2 3 1 1 2 3 1 1 2 3 1", "LEN stages 3 pulses 4");

    // p.75: same with stage 2 pulse count 4: S1 S2 S2 S2 | ...
    cfg.pulseCount[1] = 4;
    CHECK_EQ_STR(playStages(cfg, 12), "1 2 2 2 1 2 2 2 1 2 2 2", "LEN pulses cut a stage short");

    // PULSES = Auto plays full pulse counts.
    cfg.pulses = 0;
    CHECK_EQ_STR(playStages(cfg, 12), "1 2 2 2 2 3 1 2 2 2 2 3", "LEN pulses auto");

    // OFFSET = 1 starts on stage 2 (p.75); the pool wraps past stage 8.
    TrackConfig off;
    off.stages = 3;
    off.offset = 6;
    CHECK_EQ_STR(playStages(off, 6), "7 8 1 7 8 1", "offset wraps");

    // SKIP: the stage does not exist (p.88).
    TrackConfig skip;
    skip.skipMask = (1 << 2) | (1 << 4) | (1 << 5); // stages 3, 5, 6 (manual example)
    CHECK_EQ_STR(playStages(skip, 7), "1 2 4 7 8 1 2", "skip stages 3 5 6");

    // Skipped pulses don't count toward PULSES.
    skip.pulses = 4;
    CHECK_EQ_STR(playStages(skip, 8), "1 2 4 7 1 2 4 7", "skip with pulses length");

    // CLOCK DIV /2: one track pulse every two global pulses.
    TrackConfig div;
    div.clockDiv = 2;
    CHECK_EQ_STR(playStages(div, 8), "1 0 2 0 3 0 4 0", "clock div 2");

    // CLOCK DIV with a PULSES-length reset keeps the divider phase.
    div.stages = 2;
    div.pulses = 3;
    CHECK_EQ_STR(playStages(div, 12), "1 0 2 0 1 0 1 0 2 0 1 0", "clock div with pulses reset");

    // Order + direction through the track: pendulum over 4 stages.
    TrackConfig pend;
    pend.stages = 4;
    pend.order = Order::Pendulum;
    CHECK_EQ_STR(playStages(pend, 8), "1 2 3 4 3 2 1 2", "pendulum 4 stages");

    // All stages skipped: nothing plays.
    TrackConfig none;
    none.skipMask = 0xFF;
    CHECK_EQ_STR(playStages(none, 3), "0 0 0", "all skipped");

    // First/last pulse flags (OUT A/B First Pulse / Last Pulse, p.116).
    {
        Rng rng;
        TrackPlayer t;
        TrackConfig c;
        c.stages = 4;
        c.pulses = 4;
        t.configure(c, rng);
        t.reset(rng);
        std::string flags;
        for (int i = 0; i < 8; i++)
        {
            const PulseEvent e = t.onGlobalPulse(rng);
            flags += e.firstPulse ? 'F' : (e.lastPulse ? 'L' : '.');
        }
        CHECK_EQ_STR(flags, "F..LF..L", "first/last pulse flags");
    }
}

// ---------------------------------------------------------------- accumulator (p.126-134)

static std::string accumRun(int amount, AccumOrder order, AccumPolarity pol, int steps, int pos = 9, int neg = 5)
{
    Rng rng;
    AccumLimits lim;
    lim.positive = static_cast<int8_t>(pos);
    lim.negative = static_cast<int8_t>(neg);
    lim.order = order;
    lim.polarity = pol;
    Accumulator a;
    a.reset();
    std::vector<int> v;
    for (int i = 0; i < steps; i++)
        v.push_back(a.trigger(amount, lim, rng));
    return join(v);
}

static void testAccumulator()
{
    using O = AccumOrder;
    using P = AccumPolarity;
    // Graph values read from p.128-131 (limits +9 / -5).
    CHECK_EQ_STR(accumRun(1, O::Wrap, P::Unipolar, 12), "0 1 2 3 4 5 6 7 8 9 0 1", "wrap unipolar +1");
    CHECK_EQ_STR(accumRun(4, O::Wrap, P::Unipolar, 8), "0 4 8 2 6 0 4 8", "wrap unipolar +4");
    CHECK_EQ_STR(accumRun(1, O::Wrap, P::Bipolar, 12), "0 1 2 3 4 5 6 7 8 9 -5 -4", "wrap bipolar +1");
    CHECK_EQ_STR(accumRun(4, O::Wrap, P::Bipolar, 9), "0 4 8 -3 1 5 9 -2 2", "wrap bipolar +4");
    CHECK_EQ_STR(accumRun(1, O::Pendulum, P::Unipolar, 21), "0 1 2 3 4 5 6 7 8 9 8 7 6 5 4 3 2 1 0 1 2",
                 "pendulum unipolar +1");
    CHECK_EQ_STR(accumRun(4, O::Pendulum, P::Unipolar, 13), "0 4 8 6 2 2 6 8 4 0 4 8 6",
                 "pendulum unipolar +4");
    CHECK_EQ_STR(accumRun(1, O::Pendulum, P::Bipolar, 26),
                 "0 1 2 3 4 5 6 7 8 9 8 7 6 5 4 3 2 1 0 -1 -2 -3 -4 -5 -4 -3", "pendulum bipolar +1");
    CHECK_EQ_STR(accumRun(4, O::Pendulum, P::Bipolar, 10), "0 4 8 6 2 -2 -4 0 4 8", "pendulum bipolar +4");
    CHECK_EQ_STR(accumRun(4, O::Hold, P::Unipolar, 6), "0 4 8 9 9 9", "hold clamps at the limit");
    CHECK_EQ_STR(accumRun(-3, O::Wrap, P::Unipolar, 5), "0 -3 0 -3 0", "wrap unipolar negative (limit -5)");

    // Random: stays in range, mostly moves with the amount's sign.
    {
        Rng rng(42);
        AccumLimits lim;
        lim.positive = 9;
        lim.negative = 5;
        lim.order = AccumOrder::Random;
        lim.polarity = AccumPolarity::Bipolar;
        Accumulator a;
        a.reset();
        bool inRange = true;
        for (int i = 0; i < 5000; i++)
        {
            const int v = a.trigger(3, lim, rng);
            inRange &= (v >= -5 && v <= 9);
        }
        CHECK(inRange, "random accumulation stays within the limits");
    }

    // p.126: Stage mode, stage 1 has +1, C-major C D E F: passes C D E F | D D E F | E D E F | F D E F
    {
        Rng rng;
        AccumLimits lim;
        lim.positive = 7;
        Accumulator perStage[4];
        const int amount[4] = { 1, 0, 0, 0 };
        const char* names = "CDEFGABC";
        std::string out;
        for (auto& a : perStage)
            a.reset();
        for (int pass = 0; pass < 4; pass++)
        {
            if (pass)
                out += '|';
            for (int s = 0; s < 4; s++)
                out += names[s + perStage[s].trigger(amount[s], lim, rng)];
        }
        CHECK_EQ_STR(out, "CDEF|DDEF|EDEF|FDEF", "stage mode example p.126");
    }

    // p.127: Track mode, one shared accumulator moved by stage 1's +1: C D E F | D E F G | ...
    {
        Rng rng;
        AccumLimits lim;
        lim.positive = 7;
        Accumulator track;
        track.reset();
        const int amount[4] = { 1, 0, 0, 0 };
        const char* names = "CDEFGABCDEF";
        std::string out;
        for (int pass = 0; pass < 4; pass++)
        {
            if (pass)
                out += '|';
            for (int s = 0; s < 4; s++)
            {
                // Track mode: each stage's amount moves the shared value on that stage's trigger.
                if (amount[s] != 0)
                    track.trigger(amount[s], lim, rng);
                out += names[s + track.current()];
            }
        }
        CHECK_EQ_STR(out, "CDEF|DEFG|EFGA|FGAB", "track mode example p.127");
    }
}

// ---------------------------------------------------------------- gates (p.94-97, 166-167)

static std::string gates(GateType type, int pc, int div, int pct, bool stretch, RatchetMode mode, int ratchets)
{
    GateParams p;
    p.type = type;
    p.pulseCount = static_cast<uint8_t>(pc);
    p.pulseDiv = static_cast<uint8_t>(div);
    p.gatePercent = static_cast<uint8_t>(pct);
    p.stretch = stretch;
    p.ratchetMode = mode;
    p.ratchets = static_cast<uint8_t>(ratchets);
    Gate g[kMaxStageGates];
    const int n = computeStageGates(p, g);
    std::string s;
    for (int i = 0; i < n; i++)
    {
        if (i)
            s += ' ';
        s += std::to_string(g[i].start) + ":" + std::to_string(g[i].end - g[i].start);
        if (g[i].tied)
            s += "T";
    }
    return s;
}

// "start:len" list for `count` gates of `len` every `period` ticks, from `from`.
static std::string train(int from, int period, int len, int count)
{
    std::string s;
    for (int i = 0; i < count; i++)
    {
        if (i)
            s += ' ';
        s += std::to_string(from + i * period) + ":" + std::to_string(len);
    }
    return s;
}

static void testGates()
{
    const auto M = GateType::Multi, S = GateType::Single;
    const auto MUL = RatchetMode::Multiply, PUL = RatchetMode::Pulse, GAT = RatchetMode::Gated;

    // Gate types (p.24)
    CHECK_EQ_STR(gates(GateType::Rest, 4, 1, 50, false, MUL, 1), "", "rest");
    CHECK_EQ_STR(gates(GateType::Hold, 3, 1, 50, false, MUL, 1), "0:288T", "hold ties into next stage");

    // Stretch OFF, p.94 (pulse count 4, gate 50%)
    CHECK_EQ_STR(gates(M, 4, 1, 50, false, MUL, 1), train(0, 96, 48, 4), "off g1 multi r1");
    CHECK_EQ_STR(gates(M, 4, 1, 50, false, MUL, 2), train(0, 48, 24, 8), "off g1 multi r2");
    CHECK_EQ_STR(gates(M, 4, 1, 50, false, MUL, 4), train(0, 24, 12, 16), "off g1 multi r4");
    CHECK_EQ_STR(gates(M, 4, 2, 50, false, MUL, 1), "0:48 192:48", "off g2 multi div2 r1");
    CHECK_EQ_STR(gates(M, 4, 2, 50, false, MUL, 2), "0:24 48:24 192:24 240:24", "off g2 multi div2 r2");
    CHECK_EQ_STR(gates(S, 4, 1, 50, false, MUL, 1), "0:48", "off g3 single r1");
    CHECK_EQ_STR(gates(S, 4, 1, 50, false, MUL, 4), train(0, 24, 12, 4), "off g3 single r4");

    // Stretch ON + Multiply, p.95
    CHECK_EQ_STR(gates(M, 4, 1, 50, true, MUL, 2), train(0, 48, 24, 8), "multiply row4 r2");
    CHECK_EQ_STR(gates(M, 4, 2, 50, true, MUL, 1), "0:96 192:96", "multiply row5 r1");
    CHECK_EQ_STR(gates(M, 4, 2, 50, true, MUL, 2), train(0, 96, 48, 4), "multiply row5 r2");
    CHECK_EQ_STR(gates(M, 4, 2, 50, true, MUL, 4), train(0, 48, 24, 8), "multiply row5 r4");
    CHECK_EQ_STR(gates(M, 4, 4, 50, true, MUL, 1), "0:192", "multiply row6 r1");
    CHECK_EQ_STR(gates(M, 4, 4, 50, true, MUL, 4), train(0, 96, 48, 4), "multiply row6 r4");
    CHECK_EQ_STR(gates(S, 3, 1, 50, true, MUL, 1), "0:144", "multiply row9 r1");
    CHECK_EQ_STR(gates(S, 3, 1, 50, true, MUL, 2), "0:72 144:72", "multiply row9 r2");
    CHECK_EQ_STR(gates(S, 3, 1, 50, true, MUL, 4), train(0, 72, 36, 4), "multiply row9 r4");

    // Stretch ON + Pulse, p.96
    CHECK_EQ_STR(gates(M, 4, 2, 50, true, PUL, 1), "0:96 192:96", "pulse row19 r1");
    CHECK_EQ_STR(gates(M, 4, 2, 50, true, PUL, 2), "0:24 48:24 192:24 240:24", "pulse row19 r2");
    CHECK_EQ_STR(gates(S, 3, 1, 50, true, PUL, 4), train(0, 24, 12, 4), "pulse row23 r4");

    // Stretch ON + Gated, p.97
    CHECK_EQ_STR(gates(M, 4, 1, 50, true, GAT, 2), train(0, 96, 24, 4), "gated row11 r2");
    CHECK_EQ_STR(gates(M, 4, 1, 50, true, GAT, 4), "0:12 24:12 96:12 120:12 192:12 216:12 288:12 312:12",
                 "gated row11 r4");
    CHECK_EQ_STR(gates(M, 4, 4, 50, true, GAT, 2), train(0, 48, 24, 4), "gated row13 r2");
    CHECK_EQ_STR(gates(M, 4, 4, 50, true, GAT, 4), train(0, 24, 12, 8), "gated row13 r4");
    CHECK_EQ_STR(gates(S, 3, 1, 50, true, GAT, 2), train(0, 48, 24, 3), "gated row16 r2");

    // Gate stretching examples, p.166-167: 75% gate, MULTI.
    // Row 3: stretch off, div 3 on a 4-pulse stage: extra gate on pulse 4.
    CHECK_EQ_STR(gates(M, 4, 3, 75, false, MUL, 1), "0:72 288:72", "stretch p.167 row3");
    // Row 4: stretch on: the pulse-4 note is 3 pulses long (216 ticks), cut one tick before the stage end.
    CHECK_EQ_STR(gates(M, 4, 3, 75, true, MUL, 1), "0:216 288:95", "stretch p.167 row4");
    // Row 6: div 2 on a 3-pulse stage: the final gate is cut one tick before the stage end.
    CHECK_EQ_STR(gates(M, 3, 2, 75, true, MUL, 1), "0:144 192:95", "stretch p.167 row6");
    CHECK_EQ_STR(gates(S, 2, 1, 99, true, MUL, 1), "0:190", "99% stretched");
    // 100% (hold override) ties into the next stage.
    CHECK_EQ_STR(gates(S, 2, 1, 100, false, MUL, 1), "0:192T", "100% ties");
    // Odd ratchet counts don't drift: 5 ratchets fill exactly one pulse.
    CHECK_EQ_STR(gates(S, 1, 1, 50, false, MUL, 5), "0:9 19:9 38:9 57:9 76:10", "5 ratchets");
}

int main()
{
    testOrders();
    testTrack();
    testAccumulator();
    testGates();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
