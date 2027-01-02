// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// A project's instrument banks (1.2, docs/tidal_instruments.md): eight banks
// A to H of 48 slots. An instrument's id is bank * 48 + slot. Only the
// numbers and names; the table itself is the caller's (core/tidal on the
// device, project.cpp in the desktop app).
#pragma once
#include <stdint.h>

namespace tc {

constexpr int kBanks = 8;
constexpr int kBankSlots = 48;
constexpr int kBankSounds = kBanks * kBankSlots;

constexpr int bankOf(int id) { return id / kBankSlots; }
constexpr int bankSlot(int id) { return id % kBankSlots; }
constexpr int soundId(int bank, int slot) { return bank * kBankSlots + slot; }
constexpr char bankLetter(int bank) { return (char)('A' + bank); }

// The bank's folder inside a project's `instruments`: "" for A (as before
// 1.2), then "/B" to "/H".
const char* bankFolder(int bank);

// `base`, or `base` with the lowest number from 2 up that isn't taken
// (kick -> kick2), written to `out`. Names are compared as code sees them
// (sampleToken: 15 characters, ignoring case), so a long name is cut to
// make room for its number. False if no number was free.
using NameTaken = bool (*)(void* ctx, const char* token);
bool freeSoundName(char* out, int cap, const char* base, NameTaken taken, void* ctx);

// The engine's slots, used as a cache of the 384.
struct CacheSlot {
    int16_t id = -1;     // the instrument it holds, -1 = none
    bool pinned = false; // sounding, queued, needed, or not saved yet
    uint32_t used = 0;   // when it was last needed (larger = later)
    bool ahead = false;  // not needed, but loaded ahead: it would be loaded again if it went
};
// The slot for a new instrument: an empty one, else the one unused for
// longest, else -1. `ahead`: for one that is itself only loaded ahead, which
// never takes the slot of another such (they would take turns for ever).
int pickCacheSlot(const CacheSlot* s, int n, bool ahead = false);

}  // namespace tc
