// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The instruments a block names, and the sample memory's plan: worked
// examples, then random loading and unloading on a simulated memory whose
// contents are checked after every step.
#include <stdio.h>
#include <string.h>

#include <random>
#include <string>
#include <vector>

#include "parse.h"
#include "sample_pool.h"

using namespace tc;

namespace {
int gPass = 0, gFail = 0;
#define PEXPECT(cond, ...)                              \
    do {                                                \
        if (cond) {                                     \
            gPass++;                                    \
        } else {                                        \
            gFail++;                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

std::string sounds(const char* code) {
    static Program p;
    Error e;
    if (!parseFile(p, code, (int)strlen(code), e)) return std::string("parse: ") + e.msg;
    std::string out;
    forEachSound(p, p.block[0], [](void* c, const Program& q, uint16_t n) {
        std::string& o = *(std::string*)c;
        if (!o.empty()) o += ' ';
        o += q.str((int)q.at(n).a);
    }, &out);
    return out;
}

void testNames() {
    const struct { const char *code, *want; } t[] = {
        {"d1 $ s \"bd sd\"", "bd sd"},
        {"d1 $ sound \"bd*2 <hh:3 ~>\"", "bd hh"},
        {"d1 $ n \"0 1\" # s \"drum\" # room 0.3", "drum"},
        {"d1 $ every 2 (# s \"cp\") $ s \"bd(3,8)\"", "cp bd"},
        {"d1 $ stack [s \"bd\", s \"hh*8\" # gain 0.8]", "bd hh"},
        {"d1 $ (s . fast 2) \"bd\"", "bd"},
        {"d1 $ s (every 2 (fast 2) \"bd cp\")", "bd cp"},
        {"let k = s \"kick\"\nd1 $ stack [k, s \"hh\"]", "kick hh"},
        {"let w = \"a b\"\nd1 $ s w", "a b"},
        {"d1 $ n \"0\"", ""},
    };
    for (auto& c : t) {
        const std::string got = sounds(c.code);
        PEXPECT(got == c.want, "%s: '%s', not '%s'", c.code, got.c_str(), c.want);
    }
}

PoolBlock blk(uint32_t at, uint32_t size, uint32_t used = 0, bool needed = false) {
    PoolBlock b;
    b.at = at, b.size = size, b.used = used, b.needed = needed;
    return b;
}
void expectStep(const char* what, std::vector<PoolBlock> b, uint32_t cap, uint32_t size, PoolDo d, int block, uint32_t at) {
    const PoolStep s = poolStep(b.data(), (int)b.size(), cap, size);
    PEXPECT(s.what == d && s.block == block && s.at == at, "%s: got %d block %d at %u", what, (int)s.what, s.block, s.at);
}

void testSteps() {
    expectStep("empty", {}, 100, 100, PoolDo::Load, -1, 0);
    expectStep("too big", {}, 100, 104, PoolDo::NoRoom, -1, 0);
    expectStep("smallest gap", {blk(40, 20), blk(80, 8)}, 100, 10, PoolDo::Load, -1, 88);
    expectStep("oldest goes", {blk(0, 40, 5), blk(40, 40, 3)}, 100, 40, PoolDo::Evict, 1, 0);
    expectStep("needed stays", {blk(0, 40, 5), blk(40, 40, 3, true)}, 100, 40, PoolDo::Evict, 0, 0);
    expectStep("no room", {blk(0, 40, 5, true), blk(40, 40, 3, true)}, 100, 40, PoolDo::NoRoom, -1, 0);
    std::vector<PoolBlock> ring = {blk(0, 80)};
    ring[0].busy = true;
    expectStep("still sounding", ring, 100, 40, PoolDo::Wait, -1, 0);
    ring[0].busy = false, ring[0].keep = true;
    expectStep("not on the card", ring, 100, 40, PoolDo::NoRoom, -1, 0);
    expectStep("copy down", {blk(20, 20, 0, true)}, 100, 80, PoolDo::Copy, 0, 0);
    expectStep("copy up", {blk(20, 28, 0, true), blk(80, 20, 0, true)}, 100, 40, PoolDo::Copy, 0, 48);
    expectStep("evict before a shift", {blk(20, 50, 0, true), blk(80, 10, 1)}, 100, 32, PoolDo::Evict, 1, 0);
    expectStep("shift", {blk(20, 60, 0, true)}, 100, 40, PoolDo::Shift, 0, 0);
    std::vector<PoolBlock> fixed = {blk(20, 60, 0, true)};
    fixed[0].fixed = true;
    expectStep("can't move now", fixed, 100, 40, PoolDo::Wait, -1, 0);
}

void testRandom() {
    std::mt19937 rng(12);
    auto r = [&](uint32_t n) { return (uint32_t)(rng() % n); };
    constexpr uint32_t kCap = 4096;
    int loads = 0, shifts = 0, copies = 0, evicts = 0, noRoom = 0, worst = 0, waits = 0;
    bool ok = true;
    std::vector<uint8_t> mem(kCap);
    std::vector<PoolBlock> b(24);
    uint32_t clock = 0;
    auto intact = [&] {
        for (size_t i = 0; i < b.size(); i++)
            for (uint32_t k = 0; k < b[i].size; k++)
                if (mem[b[i].at + k] != (uint8_t)(i * 37 + k * 11)) return false;
        return true;
    };
    for (int round = 0; round < 6000 && ok; round++) {
        uint32_t need = 0;
        for (auto& x : b) {
            x.needed = r(3) == 0;
            x.busy = r(12) == 0;
            x.fixed = r(12) == 0;
            if (x.needed) x.used = ++clock;
            if (x.size && (x.needed || x.keep)) need += poolRound(x.size);
        }
        const int w = (int)r((uint32_t)b.size());
        if (b[w].size) {
            if (b[w].needed) need -= poolRound(b[w].size);
            b[w].size = 0;
        }
        const uint32_t size = 1 + r(r(4) ? 400 : 1800);
        int steps = 0;
        for (;; steps++) {
            if (steps > 400) {
                ok = false;
                printf("no end after 400 steps, round %d\n", round);
                break;
            }
            const PoolStep s = poolStep(b.data(), (int)b.size(), kCap, size);
            if (s.what == PoolDo::Load) {
                for (size_t i = 0; i < b.size(); i++)
                    if (b[i].size && s.at < b[i].at + b[i].size && b[i].at < s.at + size) ok = false;
                if (s.at + size > kCap || s.at % 4) ok = false;
                b[w].at = s.at, b[w].size = size, b[w].used = ++clock;
                for (uint32_t k = 0; k < size; k++) mem[s.at + k] = (uint8_t)(w * 37 + k * 11);
                loads++;
                break;
            }
            if (s.what == PoolDo::NoRoom) {
                if (need + poolRound(size) <= kCap) ok = false;  // it would have fitted
                noRoom++;
                break;
            }
            if (s.what == PoolDo::Wait) {
                waits++;
                for (auto& x : b) x.busy = x.fixed = false;
                continue;
            }
            PoolBlock& x = b[s.block];
            if (s.what == PoolDo::Evict) {
                if (x.needed || x.busy || x.fixed) ok = false;
                x.size = 0;
                evicts++;
                continue;
            }
            if (x.fixed) ok = false;
            const uint32_t lo = s.at < x.at ? s.at : x.at, hi = s.at < x.at ? x.at : s.at;
            if (s.what == PoolDo::Copy) {
                if (lo + x.size > hi) ok = false;  // overlaps itself
                copies++;
            } else {
                if (s.at >= x.at) ok = false;
                shifts++;
            }
            memmove(&mem[s.at], &mem[x.at], x.size);
            x.at = s.at;
            if (!intact()) ok = false;  // moved over something else
        }
        if (steps > worst) worst = steps;
        if (!intact()) ok = false;
    }
    PEXPECT(ok, "random loading");
    PEXPECT(loads > 1000 && copies > 100 && shifts > 100 && evicts > 100 && noRoom > 10 && waits > 10,
            "every kind of step seen: %d %d %d %d %d %d", loads, copies, shifts, evicts, noRoom, waits);
    PEXPECT(worst < 60, "most steps for one load: %d", worst);
}
}  // namespace

void testSamplePool(int& pass, int& fail) {
    testNames();
    testSteps();
    testRandom();
    pass += gPass;
    fail += gFail;
}
