// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
#include "sample_pool.h"

#include "library.h"

#ifdef __arm__
#pragma GCC optimize("Os")
#endif

namespace tc {
namespace {

struct SoundWalk {
    const Program& p;
    SoundFn fn;
    void* ctx;
    int s, sound;

    bool isSound(uint16_t n) const {
        const Node& nd = p.at(n);
        if (nd.kind == Kind::Fn) return (int)nd.a == s || (int)nd.a == sound;
        if (nd.kind == Kind::Compose)  // (s . fast 2) "bd"
            for (uint16_t c = nd.first; c; c = p.at(c).next)
                if (isSound(c)) return true;
        return false;
    }
    void walk(uint16_t n, bool in, int lets) {
        const Node& nd = p.at(n);
        if (nd.kind == Kind::MWord) {
            if (in) fn(ctx, p, n);
            return;
        }
        if (nd.kind == Kind::Var) {
            const uint16_t e = lets < kMaxLetDepth ? p.varExpr(n) : 0;
            if (e) walk(e, in, lets + 1);
            return;
        }
        if (nd.kind == Kind::App && nd.first && isSound(nd.first)) in = true;
        for (uint16_t c = nd.first; c; c = p.at(c).next) walk(c, in, lets);
    }
};

struct Pool {
    const PoolBlock* b;
    int n;
    uint32_t cap;

    // the lowest block at or above `from`, or -1
    int above(uint32_t from) const {
        int best = -1;
        for (int i = 0; i < n; i++)
            if (b[i].size && b[i].at >= from && (best < 0 || b[i].at < b[best].at)) best = i;
        return best;
    }
    // the gap at or after `pos`: [pos, end), and the block that ends it (-1: the end)
    bool nextGap(uint32_t& pos, uint32_t& end, int& block) const {
        while (pos < cap) {
            block = above(pos);
            end = block < 0 ? cap : b[block].at;
            if (end > pos) return true;
            pos = b[block].at + poolRound(b[block].size);
        }
        return false;
    }
    // the smallest gap from `from` on that holds `size`
    bool fit(uint32_t size, uint32_t from, uint32_t& at) const {
        uint32_t pos = from, end, best = 0;
        int k;
        for (; nextGap(pos, end, k); pos = end)
            if (end - pos >= size && (!best || end - pos < best)) {
                best = end - pos;
                at = pos;
            }
        return best != 0;
    }
};

}  // namespace

void forEachSound(const Program& p, uint16_t root, SoundFn fn, void* ctx) {
    if (!root) return;
    SoundWalk w{p, fn, ctx, libFind("s", 1), libFind("sound", 5)};
    w.walk(root, false, 0);
}

PoolStep poolStep(const PoolBlock* b, int n, uint32_t capacity, uint32_t size) {
    const Pool pool{b, n, capacity};
    size = poolRound(size);
    uint32_t at = 0;
    if (size <= capacity && pool.fit(size, 0, at)) return {PoolDo::Load, -1, at};

    uint32_t used = 0, stays = 0;
    int victim = -1;  // unneeded and silent, the longest unused

    for (int i = 0; i < n; i++) {
        if (!b[i].size) continue;
        const uint32_t s = poolRound(b[i].size);
        used += s;
        if (b[i].needed || b[i].keep) stays += s;
        else if (!b[i].busy && !b[i].fixed && (victim < 0 || b[i].used < b[victim].used)) victim = i;
    }
    if (size > capacity || stays > capacity - size) return {PoolDo::NoRoom, -1, 0};
    if (used > capacity - size) return victim >= 0 ? PoolStep{PoolDo::Evict, victim, 0} : PoolStep{PoolDo::Wait, -1, 0};

    // enough in total: close the lowest gap a block above it can leave
    uint32_t pos = 0, end = 0;
    int k = -1, shift = -1;
    uint32_t shiftTo = 0;
    for (; pool.nextGap(pos, end, k); pos = end) {
        if (k < 0) break;
        if (b[k].fixed) continue;
        const uint32_t s = poolRound(b[k].size);
        if (s <= end - pos) return {PoolDo::Copy, k, pos};
        if (pool.fit(s, end, at)) return {PoolDo::Copy, k, at};
        if (shift < 0) {
            shift = k;
            shiftTo = pos;
        }
    }
    if (victim >= 0) return {PoolDo::Evict, victim, 0};
    if (shift >= 0) return {PoolDo::Shift, shift, shiftTo};
    return {PoolDo::Wait, -1, 0};
}

}  // namespace tc
