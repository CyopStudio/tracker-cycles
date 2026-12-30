// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Prints a .pti as the desktop app reads it: mode, streamed, frames, then for
// every slice its length and its pitch in Hz (from zero crossings).
#include <stdio.h>

#include "../../desktop/pti.h"

int main(int argc, char** argv) {
    for (int a = 1; a < argc; a++) {
        desk::Pti p;
        std::string err;
        if (!desk::readPti(argv[a], p, err, true)) {
            printf("ERROR %s\n", err.c_str());
            continue;
        }
        printf("%s mode=%d streamed=%d frames=%u", p.token.c_str(), p.mode, p.streamed, p.frames);
        std::vector<uint32_t> at = p.slices;
        if (at.empty()) at.push_back(0);
        for (size_t i = 0; i < at.size(); i++) {
            const uint32_t e = i + 1 < at.size() ? at[i + 1] : p.frames;
            int first = -1, last = -1, n = 0;
            for (uint32_t k = at[i] + 1; k < e; k++)
                if (p.pcm[k - 1] < 0 && p.pcm[k] >= 0) {
                    if (first < 0) first = (int)k;
                    else n++;
                    last = (int)k;
                }
            printf(" %u:%d", e - at[i], n ? (int)(44100.0 * n / (last - first) + 0.5) : 0);
        }
        printf("\n");
    }
}
