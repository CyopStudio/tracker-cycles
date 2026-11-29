// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// MIDI identities on the device (see tidal_midi.h).
#include "tidal_midi.h"

#ifdef TIDAL_EDITOR
#include <new>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "Platform.h"
#include "cr_section_macros.h"
#include "tidal_player.h"
#include "../../tidal/core/midi_ident.h"

namespace {
constexpr int kMaxFiles = 32;  // more than kMaxIdents: some may fail
constexpr int kMaxName = 63;
// raw storage + placement-new: SDRAM isn't up when static constructors run
__NOINIT(EXTERNAL_RAM) unsigned char gSetRaw[sizeof(tc::IdentitySet)] __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) char gNames[kMaxFiles * (kMaxName + 2)];
__NOINIT(EXTERNAL_RAM) char* gList[kMaxFiles];
tc::IdentitySet* gSet = nullptr;
char gStatusLine[96];

tc::IdentitySet& set() {
    if (!gSet) {
        gSet = new (gSetRaw) tc::IdentitySet();
        gSet->clear();
    }
    return *gSet;
}

bool isTxt(const char* name) {
    const int n = (int)strlen(name);
    return name[0] != '.' && n > 4 && strcasecmp(name + n - 4, ".txt") == 0;
}
}  // namespace

const tc::IdentitySet& tidalIdentities() { return set(); }

int tidalIdentitiesLoad(Platform* platform, const char* projectDir, char* msg, int cap) {
    tc::IdentitySet& s = set();
    s.clear();
    msg[0] = 0;
    gStatusLine[0] = 0;
    if (!platform || !projectDir) return 0;
    char dir[256];
    if (snprintf(dir, sizeof dir, "%s/Midi", projectDir) >= (int)sizeof dir) return 0;
    FileSystem* fs = platform->getFileSystem();
    if (!fs->exists(dir)) return 0;
    int n = kMaxFiles;
    fs->listDirContents(dir, FileSystem::kFiles, [](const char* name) { return isTxt(name); }, gNames, sizeof gNames,
                        kMaxName, n, gList);
    int failed = 0;
    for (int i = 0; i < n; i++) {
        const char* name = gList[i][0] == '/' ? gList[i] + 1 : gList[i];
        char path[sizeof dir + kMaxName + 2];
        snprintf(path, sizeof path, "%s/%s", dir, name);
        const char* text = nullptr;
        int len = 0;
        char m[96];
        tc::IdentError err;
        if (!tidalPlayerReadText(path, text, len, m, sizeof m)) {
            if (!failed++) snprintf(msg, cap, "Midi/%s: %s", name, m);
        } else if (!s.load(text, len, err)) {
            if (!failed++) {
                if (err.line) snprintf(msg, cap, "Midi/%s:%d: %s", name, err.line, err.msg);
                else snprintf(msg, cap, "Midi/%s: %s", name, err.msg);
            }
        }
    }
    if (failed) snprintf(gStatusLine, sizeof gStatusLine, "%d file%s not loaded, first: %s", failed,
                         failed == 1 ? "" : "s", msg);
    return s.count();
}

int tidalIdentitiesStatus(char* buf, int cap) {
    const tc::IdentitySet& s = set();
    int n = snprintf(buf, cap, "MIDI identities:");
    if (s.count() == 0) n += snprintf(buf + n, n < cap ? cap - n : 0, " none (project folder/Midi/*.txt)");
    for (int i = 0; i < s.count() && n < cap; i++) {
        const tc::Identity& id = s.at(i);
        n += snprintf(buf + n, cap - n, id.nchan == 2 ? " %s (%d,%d)" : " %s (%d)", id.name, id.chan[0] + 1,
                      id.chan[1] + 1);
    }
    if (gStatusLine[0] && n < cap) n += snprintf(buf + n, cap - n, "\n  %s", gStatusLine);
    return n < cap ? n : cap - 1;
}
#endif
