// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See sound_banks.h.
#include "sound_banks.h"

#include <stdio.h>
#include <string.h>

#include "mapping.h"

namespace tc {

const char* bankFolder(int bank) {
    static const char* const kFolder[kBanks] = {"", "/B", "/C", "/D", "/E", "/F", "/G", "/H"};
    return kFolder[bank < 0 || bank >= kBanks ? 0 : bank];
}

bool freeSoundName(char* out, int cap, const char* base, NameTaken taken, void* ctx) {
    constexpr int kToken = 15;
    char tok[kToken + 1];
    if (cap <= kToken) return false;
    snprintf(out, (size_t)cap, "%s", base);
    sampleToken(out, tok, sizeof tok);
    if (!taken(ctx, tok)) return true;
    // cut at the extension, as sampleToken does: "808.kick" has the name "808"
    sampleToken(base, tok, sizeof tok);
    const int len = (int)strlen(tok);
    for (int n = 2; n <= kBankSounds + 1; n++) {
        const int digits = n < 10 ? 1 : n < 100 ? 2 : 3;
        const int keep = len + digits > kToken ? kToken - digits : len;
        snprintf(out, (size_t)cap, "%.*s%d", keep, base, n);
        sampleToken(out, tok, sizeof tok);
        if (!taken(ctx, tok)) return true;
    }
    return false;
}

int pickCacheSlot(const CacheSlot* s, int n, bool ahead) {
    int best = -1;
    for (int i = 0; i < n; i++) {
        if (s[i].id < 0 && !s[i].pinned) return i;
        if (s[i].pinned || (ahead && s[i].ahead)) continue;
        if (best < 0 || (int32_t)(s[i].used - s[best].used) < 0) best = i;
    }
    return best;
}

}  // namespace tc
