// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Instrument banks: numbers, names, and which engine slot is reused.
#include <stdio.h>
#include <string.h>

#include <set>
#include <string>

#include "mapping.h"
#include "sound_banks.h"

using namespace tc;

namespace {
int gPass = 0, gFail = 0;
#define BEXPECT(cond, ...)                              \
    do {                                                \
        if (cond) gPass++;                              \
        else {                                          \
            gFail++;                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

std::set<std::string> gNames;
std::string add(const char* base) {  // adds it, returns the name it got
    char out[33];
    if (!freeSoundName(out, sizeof out, base,
                       [](void*, const char* t) { return gNames.count(t) > 0; }, nullptr))
        return "none";
    char tok[16];
    sampleToken(out, tok, sizeof tok);
    BEXPECT(gNames.insert(tok).second, "'%s' as '%s' was taken", base, tok);
    return out;
}

// The background loader (core/tidal/tidal_banks.cpp, next() and slotFor()) without the card:
// `plays` sounds of bank A and the page's `page` sounds of bank B are needed, the rest of the
// banks up to `spareBanks` is loaded ahead. How many loads until it is done; -1: it never is.
int loadsUntilIdle(int plays, int page, int perBank, int spareBanks, int* ready) {
    CacheSlot s[kBankSlots];
    bool tried[kBankSounds] = {};
    auto needed = [&](int id) { return bankOf(id) == 0 ? id < plays : bankOf(id) == 1 && bankSlot(id) < page; };
    auto slotOf = [&](int id) {
        for (int k = 0; k < kBankSlots; k++)
            if (s[k].id == id) return k;
        return -1;
    };
    uint32_t now = 0;
    // what was there before: another page's sounds, from bank H
    for (int k = 0; k < kBankSlots; k++) s[k].id = (int16_t)soundId(7, k);
    for (int loads = 0; loads < 5000; loads++) {
        now++;
        int id = -1;
        bool ahead = false;
        for (int i = 0; i < 2 * kBankSlots && id < 0; i++)
            if (needed(i) && slotOf(i) < 0) id = i;
        for (int i = kBankSlots; i < (1 + spareBanks) * kBankSlots && id < 0; i++)
            if (bankSlot(i) < perBank && !tried[i] && slotOf(i) < 0) id = i, ahead = true;
        if (id < 0) {
            *ready = 0;
            for (int i = 0; i < 2 * kBankSlots; i++) *ready += needed(i) && slotOf(i) >= 0;
            return loads;
        }
        for (CacheSlot& c : s) {
            c.pinned = needed(c.id);
            c.ahead = bankOf(c.id) >= 1 && bankOf(c.id) <= spareBanks;
            if (c.pinned) c.used = now;
        }
        const int k = pickCacheSlot(s, kBankSlots, ahead);
        if (k < 0) tried[id] = true;
        else s[k].id = (int16_t)id, s[k].used = now;
    }
    return -1;
}
}  // namespace

void testSoundBanks(int& pass, int& fail) {
    BEXPECT(kBankSounds == 384 && soundId(1, 2) == 50 && bankOf(50) == 1 && bankSlot(50) == 2, "ids");
    BEXPECT(bankLetter(7) == 'H' && !strcmp(bankFolder(0), "") && !strcmp(bankFolder(1), "/B") &&
                !strcmp(bankFolder(7), "/H"), "folders");

    BEXPECT(add("kick") == "kick" && add("kick") == "kick2" && add("Kick") == "Kick3", "numbered");
    BEXPECT(add("my snare") == "my snare" && add("my_snare") == "my_snare2", "compared as code sees them");
    // 15 characters count: a long name makes room for its number
    BEXPECT(add("averylongsamplename") == "averylongsamplename", "long");
    BEXPECT(add("averylongsamplename") == "averylongsampl2", "long, numbered");
    std::string last;
    for (int i = 0; i < 383; i++) last = add("averylongsamplename");
    BEXPECT(last == "averylongsam385" , "a full project: %s", last.c_str());

    CacheSlot s[3];
    s[0] = {5, false, 30};
    s[1] = {6, false, 20};
    s[2] = {-1, false, 99};
    BEXPECT(pickCacheSlot(s, 3) == 2, "an empty slot first");
    s[2].id = 7;
    BEXPECT(pickCacheSlot(s, 3) == 1, "then the longest unused");
    s[1].pinned = true;
    BEXPECT(pickCacheSlot(s, 3) == 0, "never a pinned one");
    s[0].pinned = s[2].pinned = true;
    BEXPECT(pickCacheSlot(s, 3) == -1, "none left");

    s[0] = {5, false, 30, true};
    s[1] = {6, false, 20, true};
    s[2] = {7, false, 40, false};
    BEXPECT(pickCacheSlot(s, 3, true) == 2, "loading ahead takes the slot of one that isn't");
    s[2].ahead = true;
    BEXPECT(pickCacheSlot(s, 3, true) == -1, "and never one loaded ahead: they would take turns for ever");
    BEXPECT(pickCacheSlot(s, 3) == 1, "what is needed takes any");

    // 9 sounds play, the page has 9 of its bank's 45: 54 don't fit in 48 slots
    int ready = 0;
    int n = loadsUntilIdle(9, 9, 45, 1, &ready);
    BEXPECT(n > 0 && n < 100 && ready == 18, "the page's bank beside what plays: %d loads, %d ready", n, ready);
    n = loadsUntilIdle(22, 22, 44, 1, &ready);
    BEXPECT(n > 0 && n < 100 && ready == 44, "two large pages: %d loads, %d ready", n, ready);
    n = loadsUntilIdle(9, 9, 45, 6, &ready);  // as Launch: every page's sounds
    BEXPECT(n > 0 && n < 400 && ready == 18, "every page ahead: %d loads, %d ready", n, ready);
    n = loadsUntilIdle(9, 9, 20, 1, &ready);
    BEXPECT(n > 0 && n < 50 && ready == 18, "all of it fits: %d loads, %d ready", n, ready);
    pass += gPass;
    fail += gFail;
}
