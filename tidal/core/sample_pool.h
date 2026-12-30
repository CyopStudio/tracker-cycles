// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Which instruments a block needs, and where their samples go in memory
// (1.2, instruments per page: docs/tidal_instruments.md). Only decides: the
// caller reads the card, copies and mutes (core/tidal on the device).
#pragma once
#include <stdint.h>

#include "tree.h"

namespace tc {

// ---- the instruments a block names ------------------------------------------
// Calls `fn` for every word of the patterns given to `s` / `sound` under
// `root` (a block or an expression), lets followed; `node` is the MWord.
// A name used twice comes twice.
using SoundFn = void (*)(void* ctx, const Program& p, uint16_t node);
void forEachSound(const Program& p, uint16_t root, SoundFn fn, void* ctx);

// ---- sample memory -----------------------------------------------------------
constexpr int kPoolBlocks = 49;  // 48 instruments and the old place of one being moved

struct PoolBlock {
    uint32_t at = 0, size = 0;  // bytes; size 0: nothing in memory
    uint32_t used = 0;          // when it was last needed (larger = later)
    bool needed = false;        // playing, or named on the page shown: stays loaded
    bool busy = false;          // a note sounds from it, or is queued
    bool fixed = false;         // can't move now (streaming; the old place of a moved sample)
    bool keep = false;          // can't be read back from the card (not saved yet): stays loaded
};

enum class PoolDo : uint8_t {
    Load,    // read the wanted sample to `at`
    Evict,   // unload `block`
    Copy,    // copy `block` to `at` (free, no overlap): notes carry on
    Shift,   // move `block` down to `at`, over itself: only between its notes
    Wait,    // something sounding is in the way: ask again later
    NoRoom,  // doesn't fit beside what is needed
};
struct PoolStep {
    PoolDo what;
    int block;
    uint32_t at;
};

// The next step towards room for `size` bytes in a pool of `capacity`.
// Do it, then ask again until Load or NoRoom. Order: a free gap; unloading
// what isn't needed, longest unused first, while the total is too small;
// then closing gaps by copies; unloading the rest; moving in place last.
PoolStep poolStep(const PoolBlock* b, int n, uint32_t capacity, uint32_t size);
constexpr uint32_t poolRound(uint32_t bytes) { return (bytes + 3) & ~3u; }

}  // namespace tc
