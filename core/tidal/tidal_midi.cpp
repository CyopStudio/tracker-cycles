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
constexpr const char* kSharedDir = "/Tidal/Midi";  // the rig every project uses
// raw storage + placement-new: SDRAM isn't up when static constructors run
__NOINIT(EXTERNAL_RAM) unsigned char gSetRaw[sizeof(tc::IdentitySet)] __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) char gNames[kMaxFiles * (kMaxName + 2)];
__NOINIT(EXTERNAL_RAM) char* gList[kMaxFiles];
constexpr const char* kChannels = "/Tidal/Channels.txt";  // set in Config > MIDI devices
__NOINIT(EXTERNAL_RAM) char gChannels[1600];              // that file: ~70 devices
bool gChannelsDirty = false;                              // not written yet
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

namespace {
// Every <dir>/*.txt into the set (project: replacing shared identities of
// the same name). `shown` is the folder as messages name it. Returns how
// many files failed; the first failure goes to msg when it is still empty.
int loadFolder(Platform* platform, const char* dir, const char* shown, bool project, int& replaced, char* msg, int cap) {
    tc::IdentitySet& s = set();
    FileSystem* fs = platform->getFileSystem();
    if (!fs->exists(dir)) return 0;
    int n = kMaxFiles;
    fs->listDirContents(dir, FileSystem::kFiles, [](const char* name) { return isTxt(name); }, gNames, sizeof gNames,
                        kMaxName, n, gList);
    int failed = 0;
    for (int i = 0; i < n; i++) {
        const char* name = gList[i][0] == '/' ? gList[i] + 1 : gList[i];
        char path[256];
        if (snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path) continue;
        const char* text = nullptr;
        int len = 0;
        char m[96];
        tc::IdentError err;
        bool rep = false;
        if (!tidalPlayerReadText(path, text, len, m, sizeof m)) {
            if (!failed++ && !msg[0]) snprintf(msg, cap, "%s/%s: %s", shown, name, m);
        } else if (!s.load(text, len, err, project, &rep)) {
            if (!failed++ && !msg[0]) {
                if (err.line) snprintf(msg, cap, "%s/%s:%d: %s", shown, name, err.line, err.msg);
                else snprintf(msg, cap, "%s/%s: %s", shown, name, err.msg);
            }
        } else if (rep) {
            replaced++;
        }
    }
    return failed;
}
}  // namespace

int tidalIdentitiesLoad(Platform* platform, const char* projectDir, char* msg, int cap) {
    tc::IdentitySet& s = set();
    s.clear();
    msg[0] = 0;
    gStatusLine[0] = 0;
    if (!platform) return 0;
    // the shared rig first, then the project's own files (a name both have:
    // the project's wins, in the shared one's place)
    int replaced = 0;
    int failed = loadFolder(platform, kSharedDir, kSharedDir + 1, false, replaced, msg, cap);
    char dir[256];
    if (projectDir && snprintf(dir, sizeof dir, "%s/Midi", projectDir) < (int)sizeof dir)
        failed += loadFolder(platform, dir, "Midi", true, replaced, msg, cap);
    if (!gChannelsDirty) {
        const char* text = nullptr;
        int len = 0;
        char m[96];
        gChannels[0] = 0;
        if (tidalPlayerReadText(kChannels, text, len, m, sizeof m)) snprintf(gChannels, sizeof gChannels, "%s", text);
    }
    s.applyChannels(gChannels);
    if (failed) snprintf(gStatusLine, sizeof gStatusLine, "%d file%s not loaded, first: %s", failed,
                         failed == 1 ? "" : "s", msg);
    return s.count();
}

const char* tidalDeviceChannel(int i, uint8_t*& chan) {
    tc::IdentitySet& s = set();
    if (i >= s.count()) return nullptr;
    chan = s.channel(i);
    return s.at(i).name;
}

void tidalDeviceChannelsChanged() {
    set().storeChannels(gChannels, sizeof gChannels);
    gChannelsDirty = true;
}

bool tidalDeviceChannelsUpdate(Platform* platform, char* msg, int cap) {
    if (!gChannelsDirty) return true;
    gChannelsDirty = false;  // also on a failure: don't retry every pass
    platform->getFileSystem()->mkdir(0, "/Tidal");  // (devices only in the project's folder)
    return tidalPlayerWriteText(kChannels, gChannels, (int)strlen(gChannels), msg, cap);
}

int tidalIdentitiesStatus(char* buf, int cap) {
    const tc::IdentitySet& s = set();
    int n = snprintf(buf, cap, "MIDI identities:");
    if (s.count() == 0) n += snprintf(buf + n, n < cap ? cap - n : 0, " none (/Tidal/Midi/*.txt, project folder/Midi/*.txt)");
    // `*`: the project's own file (new, or replacing the shared one)
    for (int i = 0; i < s.count() && n < cap; i++) {
        const tc::Identity& id = s.at(i);
        const char* star = s.fromProject(i) ? "*" : "";
        n += snprintf(buf + n, cap - n, id.nchan == 2 ? " %s%s (%d,%d)" : " %s%s (%d)", id.name, star, id.chan[0] + 1,
                      id.chan[1] + 1);
    }
    if (gStatusLine[0] && n < cap) n += snprintf(buf + n, cap - n, "\n  %s", gStatusLine);
    return n < cap ? n : cap - 1;
}
#endif
