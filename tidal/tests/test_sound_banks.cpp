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
    pass += gPass;
    fail += gFail;
}
