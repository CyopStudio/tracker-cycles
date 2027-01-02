// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See tidal_banks.h.
#include "tidal_banks.h"

#pragma GCC optimize("Os")
#include <stdio.h>
#include <string.h>

#include "Platform.h"
#include "Tracker.h"
#include "VoiceStreamManager.h"
#include "cr_section_macros.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "mtAudioEngine.h"
#include "mtStructs.h"
#include "tidal_editor.h"
#include "tidal_player.h"
#include "../../tidal/core/mapping.h"
#include "../../tidal/core/sample_pool.h"

extern int16_t externalRamSampleMemory[SAMPLE_MEMORY_SIZE / 2];

namespace banks {
namespace {

static_assert(tc::kBankSlots == kSampleInstrumentsCount, "a bank is as large as the engine's slot list");
constexpr int kSlots = kSampleInstrumentsCount;
constexpr int kTokenLen = 15;
constexpr uint32_t kRead = 16 * 1024;     // read from the card per pass
constexpr uint32_t kCopy = 4096;          // copied in memory at a time
constexpr uint32_t kSliceUs = 2000;       // of memory work per pass
constexpr float kAhead = 0.15f;           // music queued before any work is done
constexpr uint32_t kGiveUpMs = 10000;     // for something that sounds to end
constexpr uint32_t kLookMs = 100;         // the names that play / are on the page
constexpr int kPeaksPerPass = 4;          // of a streamed sample's waveform

struct Bits {
    uint32_t w[(tc::kBankSounds + 31) / 32];
    bool has(int id) const { return w[id >> 5] >> (id & 31) & 1; }
    void set(int id) { w[id >> 5] |= 1u << (id & 31); }
    void reset(int id) { w[id >> 5] &= ~(1u << (id & 31)); }
    void clear() { memset(w, 0, sizeof w); }
};

struct Table {
    strInstrument ins[tc::kBankSounds];
    char name[tc::kBankSounds][kTokenLen + 1];  // as code sees it, "" = not in the project
    uint32_t hash[tc::kBankSounds];
    int8_t slot[tc::kBankSounds];  // the engine slot that holds it, or -1
};
// raw: SDRAM isn't up for constructors
__NOINIT(EXTERNAL_RAM) unsigned char tableRaw[sizeof(Table)] __attribute__((aligned(8)));
Table& T() { return *reinterpret_cast<Table*>(tableRaw); }

int16_t gHeld[kSlots];
uint32_t gUsed[kSlots];  // ms
uint32_t gVersion = 1;
uint32_t gShown = 1;   // shownVersion()
bool gNamesStale = true;
bool gReady = false;
int gBank = 0;
int gInUse = -1;
int gKeep = -1;        // as gInUse
int gCurrent = 0;
int gOther = -1;
bool gReserved = false;
Bits gPlay, gPage;
Bits gBad;     // couldn't be read, or doesn't fit: not tried again until something changes
Bits gNoRoom;  // of gBad: it doesn't fit
Bits gSaved;   // audioIsSaved()
Bits gSkip;    // no free room for it while nothing needs it
bool gFull = false;  // no slot for another one loaded ahead
int gNumbered = -1;  // takeNumbered()
char gNumberedBase[kTokenLen + 1];
char gWanted[kTokenLen + 1];

// The names in every page's code, for named(): by hash, with the pages
struct PageWord {
    uint32_t hash, pages;  // a bit per page
    bool lets;
};
constexpr int kPageWords = 640;
__NOINIT(EXTERNAL_RAM) PageWord gWords[kPageWords];
int gWordN = -1;     // -1: not read yet
bool gWordsAll = false;  // else a page couldn't be read, or there are too many
uint32_t gWordsAt = 0;   // the code's change count
// by id, from gWords: asked for every sound several times per load
__NOINIT(EXTERNAL_RAM) int16_t gWordOf[tc::kBankSounds];  // in gWords, or -1
bool gWordOfStale = true;
// names -> ids: open addressing by hash, the lowest id of a name first
constexpr uint32_t kIndex = 1024;
__NOINIT(EXTERNAL_RAM) int16_t gIndex[kIndex];
// stateOf(): what was found for the names asked last
struct Known {
    uint32_t hash, version;
    State state;
};
__NOINIT(EXTERNAL_RAM) Known gKnown[64];

enum class Phase : uint8_t { Idle, Find, Room, Copy, Read, Peaks };
Phase gPhase = Phase::Idle;
struct Load {
    int id, slot;
    bool optional;       // only into free room
    bool stream, stereo;
    uint32_t offset;     // of the audio in the file
    uint32_t frames;     // per channel
    uint32_t bytes;      // in memory
    uint32_t at, pos;
    uint32_t since;      // ms
    FileSystem::FileHandle file;
    char path[PATCH_SIZE];
} gL;
// a sample being moved, then its old place until the last note there ends
struct Move {
    int slot;
    uint32_t from, to, size, pos;
} gMv;
tc::PoolBlock gGhost;
uint32_t gGhostSince = 0;
uint32_t gLookedAt = 0;

uint32_t ms() { return Tracker::getInstance()->getPlatform()->getTimer()->millis(); }
uint32_t us() { return Tracker::getInstance()->getPlatform()->getTimer()->micros(); }
uint32_t poolBytes() { return gReserved ? EDIT_BUFF_OFFSET : mtProject.max_memory; }
uint8_t* pool() { return reinterpret_cast<uint8_t*>(externalRamSampleMemory); }
uint8_t* addressOf(int slot) {
    return reinterpret_cast<uint8_t*>(mtProject.sampleMemory[slot].address[strSampleMemory::Channel::kLeft]);
}
uint32_t moveUs(uint32_t bytes) { return bytes / 6; }

float ahead() {
#ifdef TC_TIDAL_PLAYER
    return tidalPlayerAheadSeconds();
#else
    return 1e9f;
#endif
}
bool nextStart(int slot, uint32_t& inUs) {
#ifdef TC_TIDAL_PLAYER
    return tidalPlayerNextStart(slot, inUs);
#else
    (void)slot, (void)inUs;
    return false;
#endif
}

bool sounds(const uint8_t* lo, const uint8_t* hi) {
    for (playerEngine& track : instrumentPlayer)
        for (uint8_t k = 0; k < playerEngine::kTidalPlayers; k++) {
            const uint8_t* a = reinterpret_cast<const uint8_t*>(track.tidalSampleAddress(k));
            if (a && a >= lo && a < hi) return true;
        }
    return false;
}
bool slotSounds(int slot) {
    const uint32_t size = newFileManager.getSampleMemorySize(slot, slot);
    return size && sounds(addressOf(slot), addressOf(slot) + size);
}

uint32_t hashOf(const char* s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}

void refreshNames() {
    gNamesStale = false;
    Table& t = T();
    bool other = false;
    for (int id = 0; id < tc::kBankSounds; id++) {
        const strInstrument& ins = info(id);
        char tok[kTokenLen + 1] = "";
        if (ins.isActive == 1) tc::sampleToken(ins.sample.file_name, tok, sizeof tok);
        if (strcmp(tok, t.name[id])) {
            memcpy(t.name[id], tok, sizeof tok);
            t.hash[id] = hashOf(tok);
            other = true;
        }
    }
    if (other) gVersion++, gShown++, gWordOfStale = true;
    memset(gIndex, -1, sizeof gIndex);
    for (int id = 0; id < tc::kBankSounds; id++) {
        if (!t.name[id][0]) continue;
        uint32_t k = t.hash[id] % kIndex;
        while (gIndex[k] >= 0) k = (k + 1) % kIndex;
        gIndex[k] = (int16_t)id;
    }
}

int findToken(const char* tok, int except = -1) {
    if (gNamesStale) refreshNames();
    if (!tok[0]) return -1;
    const Table& t = T();
    const uint32_t h = hashOf(tok);
    for (uint32_t k = h % kIndex; gIndex[k] >= 0; k = (k + 1) % kIndex) {
        const int id = gIndex[k];
        if (t.hash[id] == h && id != except && !strcmp(t.name[id], tok)) return id;
    }
    return -1;
}

// `name` as sampleToken writes it; false: too long to be one
bool lower(const char* name, char* low) {
    int n = 0;
    for (; name[n]; n++) {
        if (n == kTokenLen) return false;
        low[n] = (char)(name[n] >= 'A' && name[n] <= 'Z' ? name[n] + 32 : name[n]);
    }
    low[n] = 0;
    return true;
}

#ifdef TIDAL_EDITOR
void addWord(void*, int page, const char* name) {
    char low[kTokenLen + 1];
    if (!lower(name, low)) return;
    const uint32_t h = hashOf(low);
    int i = 0;
    while (i < gWordN && gWords[i].hash != h) i++;
    if (i == kPageWords) {
        gWordsAll = false;
        return;
    }
    if (i == gWordN) gWords[gWordN++] = PageWord{h, 0, false};
    if (page >= 0) gWords[i].pages |= 1u << page;
    else gWords[i].lets = true;
}
#endif
const PageWord* pageWord(int id) {
#ifdef TIDAL_EDITOR
    if (gNamesStale) refreshNames();
    const uint32_t at = tidalEditorChanges();
    if (gWordN < 0 || at != gWordsAt) {
        gWordsAt = at;
        gWordN = 0;
        gWordsAll = true;
        if (!tidalEditorAllSounds(addWord, nullptr)) gWordsAll = false;
        gWordOfStale = true;
    }
    if (gWordOfStale) {
        gWordOfStale = false;
        memset(gWordOf, -1, sizeof gWordOf);
        for (int i = 0; i < tc::kBankSounds; i++)
            for (int k = 0; T().name[i][0] && k < gWordN && gWordOf[i] < 0; k++)
                if (gWords[k].hash == T().hash[i]) gWordOf[i] = (int16_t)k;
    }
    if (gWordOf[id] >= 0) return &gWords[gWordOf[id]];
#else
    (void)id;
#endif
    return nullptr;
}

[[maybe_unused]] void addName(void* ctx, const tc::Program& p, uint16_t node) {
    const int id = find(p.str((int)p.at(node).a));
    if (id >= 0) static_cast<Bits*>(ctx)->set(id);
}

// what plays and what the page names, from the code as it is now
void look() {
    gLookedAt = ms();
    Bits play, page;
    play.clear();
    page.clear();
#ifdef TC_TIDAL_PLAYER
    tidalPlayerSounds(addName, &play);
#endif
#ifdef TIDAL_EDITOR
    tidalEditorPageSounds(addName, &page);
    for (int i = 0; const char* name = tidalEditorWanted(i); i++)  // a Launch pad waits for it: as if it played
        if (const int id = find(name); id >= 0) play.set(id);
    if (const uint32_t pages = tidalEditorLaunchPages())  // the pages Launch shows as well
        for (int id = 0; id < tc::kBankSounds; id++)
            if (const PageWord* w = active(id) ? pageWord(id) : nullptr; w && (w->pages & pages)) page.set(id);
#endif
    if (memcmp(&play, &gPlay, sizeof play) || memcmp(&page, &gPage, sizeof page)) {
        gPlay = play;
        gPage = page;
        gBad.clear();
        gSkip.clear();
        gNoRoom.clear();
        gFull = false;
        gVersion++;
        gShown++;
    }
    for (int s = 0; s < kSlots; s++)
        if (gHeld[s] >= 0 && (gPlay.has(gHeld[s]) || gPage.has(gHeld[s]) || gHeld[s] == gInUse || gHeld[s] == gKeep)) gUsed[s] = gLookedAt;
}

// `by`: the sound it would make room for. What plays goes before what the page
// (in Launch: four of them) only shows.
bool needed(int slot, int by = -1) {
    const int id = gHeld[slot];
    if (id < 0) return false;
    if (gPlay.has(id) || id == gInUse || id == gKeep || (id == gL.id && gPhase != Phase::Idle)) return true;
    return gPage.has(id) && !(by >= 0 && gPlay.has(by));
}

// a sound's state changed: redrawn only if the page shows it
void touched(int id) {
    gVersion++;
    if (id >= 0 && gPage.has(id)) gShown++;
}

// The slot forgets its instrument; the settings are back in the table.
void empty(int slot) {
    if (gHeld[slot] < 0) return;
    store(slot);
    unload(slot);
    T().slot[gHeld[slot]] = -1;
    gHeld[slot] = -1;
    mtProject.instrument[slot].isActive = 0;
}

int blocks(tc::PoolBlock* b, bool optional) {
    for (int s = 0; s < kSlots; s++) {
        b[s] = tc::PoolBlock();
        b[s].size = newFileManager.getSampleMemorySize(s, s);
        if (!b[s].size) continue;
        b[s].at = (uint32_t)(addressOf(s) - pool());
        b[s].used = gUsed[s];
        b[s].needed = optional || needed(s, gL.id);
        b[s].keep = newFileManager.isInstrumentSampleChanged(s);
        // in this order: a note that leaves the queue in between sounds by then
        uint32_t due = 0;
        const bool queued = nextStart(s, due);
        const bool sounding = slotSounds(s);
        // what stays can only be moved in a gap between its notes
        b[s].busy = sounding || (queued && (!b[s].needed || due < moveUs(b[s].size) + 20000));
        b[s].fixed = mtProject.sampleMemory[s].isStreamed && (sounding || queued);
    }
    b[kSlots] = gGhost;
    return kSlots + 1;
}

void closeFile() {
    if (gL.file) newFileManager.getFileSystem()->closeFile(gL.file);
    gL.file = nullptr;
}

void finish(bool ok, bool noRoom = false) {
    closeFile();
    gPhase = Phase::Idle;
    if (gL.id < 0) return;
    engine.clearBlockedNoteOnFromInstrument((int8_t)gL.slot);
    if (!ok) {
        unload(gL.slot);
        (gL.optional && gL.frames ? gSkip : gBad).set(gL.id);
        if (noRoom) gNoRoom.set(gL.id);
    } else {
        gUsed[gL.slot] = ms();
    }
    touched(gL.id);
    gL.id = -1;
}

bool findFile() {
    strInstrument& ins = mtProject.instrument[gL.slot];
    uint32_t bytes = 0;
    if (!audioFile(gL.id, gL.path, sizeof gL.path, gL.offset, bytes)) return false;
    // files whose length doesn't match their audio: the audio counts
    if (!ins.sample.length || (ins.sample.length * 2 != bytes && ins.sample.length * 4 != bytes)) {
        ins.sample.length = bytes / 2;
        newFileManager.setInstrumentStructChanged(gL.slot);
    }
    gL.frames = ins.sample.length;
    gL.stereo = gL.frames * 4 == bytes && newFileManager.getSampleMode() == FileManagerOperation::kLeftAndRight;
    return gL.frames > 0;
}

void setSize(bool stream) {
    gL.stream = stream;
    const uint32_t f = stream && gL.frames > kStreamPreCacheFrames ? kStreamPreCacheFrames : gL.frames;
    gL.bytes = tc::poolRound(f * 2 * (gL.stereo ? 2 : 1));
}
bool canStream() {
    return gL.frames > kStreamPreCacheFrames && isPlayModeStreamable(mtProject.instrument[gL.slot].playMode);
}

int slotFor(int id, bool optional);

bool begin(int id, bool optional) {
    const int slot = slotFor(id, optional);
    if (slot < 0) {
        if (optional) gFull = true;  // no slot for the others either
        else gBad.set(id), gNoRoom.set(id), touched(id);
        return false;
    }
    gL.id = id;
    gL.slot = slot;
    gL.optional = optional;
    gL.frames = 0;
    gL.pos = 0;
    gL.file = nullptr;
    gL.since = ms();
    gPhase = Phase::Find;
    engine.setBlockedNoteOnFromInstrument((int8_t)slot);
    return true;
}

// Moves gMv on by up to 2 ms (`all`: to the end); true when done.
bool copyOn(bool all) {
    const uint32_t t0 = us();
    while (gMv.pos < gMv.size) {
        const uint32_t n = gMv.size - gMv.pos < kCopy ? gMv.size - gMv.pos : kCopy;
        memmove(pool() + gMv.to + gMv.pos, pool() + gMv.from + gMv.pos, n);
        gMv.pos += n;
        if (!all && us() - t0 >= kSliceUs) break;
    }
    return gMv.pos >= gMv.size;
}

void startReading() {
    strSampleMemory& m = mtProject.sampleMemory[gL.slot];
    m.isStreamed = gL.stream;
    m.isStereo = gL.stereo;
    m.ramFrames = m.preCacheFrames = gL.stream ? kStreamPreCacheFrames : gL.frames;
    m.fileDataOffset = gL.offset;
    FileSystem* fs = newFileManager.getFileSystem();
    if (gL.stream) {
        // reads the start of the sample at once (64 KB); its waveform follows
        newFileManager.setSampleAddress(gL.slot, pool() + gL.at, gL.stereo);
        const bool ok = voiceStreamManager.setupInstrumentStream(gL.slot, gL.path, gL.offset, gL.frames, gL.stereo, false);
        if (!ok) return finish(false);
        newFileManager.completeLoadedInstrumentStruct(gL.slot, true, gL.frames);
        newFileManager.refreshUsedMemory();
        finish(true);
        return;
    }
    auto [ok, fh] = fs->openFile(gL.path, FileSystem::kRead);
    if (!ok || !fh) return finish(false);
    gL.file = fh;
    if (!fs->seekFile(gL.offset, fh)) return finish(false);
    gL.pos = 0;
    gPhase = Phase::Read;
}

void room() {
    tc::PoolBlock b[tc::kPoolBlocks];
    look();  // before anything is unloaded: what plays may have changed since
    const int n = blocks(b, gL.optional);
    const tc::PoolStep s = tc::poolStep(b, n, poolBytes(), gL.bytes);
    switch (s.what) {
        case tc::PoolDo::Load:
            gL.at = s.at;
            startReading();
            return;
        case tc::PoolDo::Evict:
            unload(s.block);
            return;
        case tc::PoolDo::Copy:
            gMv = Move{s.block, b[s.block].at, s.at, b[s.block].size, 0};
            gPhase = Phase::Copy;
            return;
        case tc::PoolDo::Shift: {
            if (gL.optional) return finish(false);
            const uint32_t t = moveUs(b[s.block].size);
            if (ahead() * 1e6f < (float)(t + 80000)) break;  // wait for more music in the queue
            const bool stereo = mtProject.sampleMemory[s.block].isStereo;
            gMv = Move{s.block, b[s.block].at, s.at, b[s.block].size, 0};
            engine.setBlockedNoteOnFromInstrument((int8_t)s.block);
            copyOn(true);
            newFileManager.setSampleAddress(s.block, pool() + s.at, stereo);
            engine.clearBlockedNoteOnFromInstrument((int8_t)s.block);
            return;
        }
        case tc::PoolDo::NoRoom:
            if (!gL.stream && canStream() && !gL.optional) return setSize(true);  // only its start in memory
            return finish(false, !gL.optional);
        case tc::PoolDo::Wait: break;
    }
    if (gL.optional || ms() - gL.since > kGiveUpMs) finish(false, !gL.optional);
}

void readOn() {
    FileSystem* fs = newFileManager.getFileSystem();
    const uint32_t bytes = gL.frames * 2 * (gL.stereo ? 2 : 1);
    const uint32_t n = bytes - gL.pos < kRead ? bytes - gL.pos : kRead;
    if (fs->readFile(pool() + gL.at + gL.pos, n, gL.file) != (int32_t)n) return finish(false);
    gL.pos += n;
    if (gL.pos < bytes) return;
    newFileManager.setSampleAddress(gL.slot, pool() + gL.at, gL.stereo);
    newFileManager.completeLoadedInstrumentStruct(gL.slot, true, gL.frames);
    newFileManager.refreshUsedMemory();
    finish(true);
}

void step() {
    switch (gPhase) {
        case Phase::Find:  // opens a few files: a pass of its own
            if (!findFile()) return finish(false);
            setSize(canStream() && mtProject.instrument[gL.slot].isStreamPreferred());
            gPhase = Phase::Room;
            break;
        case Phase::Room: room(); break;
        case Phase::Copy:
            if (copyOn(false)) {
                const bool stereo = mtProject.sampleMemory[gMv.slot].isStereo;
                newFileManager.setSampleAddress(gMv.slot, pool() + gMv.to, stereo);
                gGhost = tc::PoolBlock();
                gGhost.at = gMv.from;
                gGhost.size = gMv.size;
                gGhost.needed = gGhost.busy = gGhost.fixed = true;
                gGhostSince = ms();
                gPhase = Phase::Room;
            }
            break;
        case Phase::Read: readOn(); break;
        default: gPhase = Phase::Idle; break;
    }
}

// loaded ahead by next(), if there is room
bool spare(int id) {
#ifdef TIDAL_EDITOR
    if (tidalEditorLaunchPages() && pageWord(id)) return true;
#endif
    return tc::bankOf(id) == gBank;
}

bool wants(int id) { return active(id) && !loaded(id) && !gBad.has(id); }

void next() {
    // what plays (after the Sample Editor), what a screen works on, the page
    const Bits* order[] = {&gPlay, &gPage};
    if (gInUse >= 0 && wants(gInUse)) {
        begin(gInUse, false);
        return;
    }
    for (const Bits* b : order)
        for (int id = 0; id < tc::kBankSounds; id++)
            if (b->has(id) && wants(id)) {
                begin(id, false);
                return;
            }
#ifdef TIDAL_EDITOR
    if (!gFull && tidalEditorLaunchPages())  // Launch: the other pages, into free room
        for (int id = 0; id < tc::kBankSounds; id++)
            if (wants(id) && !gSkip.has(id) && pageWord(id)) {
                begin(id, true);
                return;
            }
#endif
    // then the pads' bank, only into free room
    for (int k = 0; k < tc::kBankSlots && !gFull; k++) {
        const int id = tc::soundId(gBank, k);
        if (wants(id) && !gSkip.has(id)) {
            begin(id, true);
            return;
        }
    }
    // the waveforms of streamed samples, a few points at a time
    for (int s = 0; s < kSlots; s++)
        if (gHeld[s] >= 0 && addressOf(s) && mtProject.sampleMemory[s].isStreamed &&
            !mtProject.sampleMemory[s].hasWaveformPeaks) {
            voiceStreamManager.readWaveformPeaks(s, kPeaksPerPass);
            return;
        }
}

bool staysFor(int slot, int by) {
    uint32_t due;
    return needed(slot, by) || newFileManager.isInstrumentSampleChanged(slot) || nextStart(slot, due) || slotSounds(slot);
}

// `optional`: for a sound loaded ahead, which leaves the others loaded ahead alone
int slotFor(int id, bool optional) {
    if (id < 0 || id >= tc::kBankSounds) return -1;
    Table& t = T();
    if (t.slot[id] >= 0) return t.slot[id];
    look();
    int slot = tc::bankSlot(id);  // a project with one bank: every instrument in its own slot
    if (gHeld[slot] >= 0) {
        tc::CacheSlot c[kSlots];
        for (int s = 0; s < kSlots; s++) {
            c[s].id = gHeld[s];
            c[s].pinned = gHeld[s] >= 0 && staysFor(s, id);
            c[s].ahead = optional && gHeld[s] >= 0 && addressOf(s) && spare(gHeld[s]);
            // one without a sample in memory goes first
            c[s].used = addressOf(s) ? gUsed[s] : gUsed[s] - 0x40000000u;
        }
        slot = tc::pickCacheSlot(c, kSlots, optional);
        if (slot < 0) return -1;
        empty(slot);
    }
    mtProject.instrument[slot] = t.ins[id];  // its address is null: silent until loaded
    mtProject.instrument[slot].sample.address = nullptr;
    gHeld[slot] = (int16_t)id;
    t.slot[id] = (int8_t)slot;
    gUsed[slot] = ms();
    newFileManager.clearInstrumentChanged(slot);
    gVersion++;
    return slot;
}

}  // namespace

void init() {
    Table& t = T();
    memset(&t, 0, sizeof t);
    memset(t.slot, -1, sizeof t.slot);
    memset(gHeld, -1, sizeof gHeld);
    memset(gUsed, 0, sizeof gUsed);
    gPlay.clear();
    gPage.clear();
    gBad.clear();
    gSkip.clear();
    gFull = false;
    gNoRoom.clear();
    gSaved.clear();
    gWordN = -1;
    gNamesStale = gWordOfStale = true;
    memset(gKnown, 0, sizeof gKnown);
    gL.id = -1;
    gL.file = nullptr;
    gGhost = tc::PoolBlock();
    gReady = true;
}

void clear() {
    cancel();
    newFileManager.releaseAllSampleMemory();
    for (int s = 0; s < kSlots; s++) {
        voiceStreamManager.clearInstrumentMetadata(s);
        mtProject.instrument[s].isActive = 0;
        mtProject.instrument[s].sample.file_name[0] = 0;
    }
    init();
    gBank = 0;
    gInUse = gKeep = gOther = gNumbered = -1;
    gCurrent = 0;
    changed();
}

// ---- the table ----------------------------------------------------------------
const strInstrument& info(int id) {
    const int s = T().slot[id];
    return s >= 0 ? mtProject.instrument[s] : T().ins[id];
}
strInstrument& stored(int id) { return T().ins[id]; }
bool active(int id) { return id >= 0 && id < tc::kBankSounds && info(id).isActive == 1; }
int activeCount(int bank) {
    int n = 0;
    for (int id = 0; id < tc::kBankSounds; id++) n += (bank < 0 || tc::bankOf(id) == bank) && active(id);
    return n;
}
void changed() {
    gNamesStale = true;
    gBad.clear();
    gSkip.clear();
    gFull = false;
    gNoRoom.clear();
    gVersion++;
    gShown++;
}
uint32_t version() { return gVersion; }
uint32_t shownVersion() { return gShown; }

int find(const char* name) {
    char low[kTokenLen + 1];
    return lower(name, low) ? findToken(low) : -1;
}
const char* name(int id) {
    if (gNamesStale) refreshNames();
    return T().name[id];
}

bool freeName(char* out, int cap, const char* base, int id) {
    changed();
    tc::freeSoundName(out, cap, base,
                      [](void* except, const char* tok) { return findToken(tok, *static_cast<int*>(except)) >= 0; }, &id);
    if (!strcmp(out, base)) return false;
    tc::sampleToken(base, gNumberedBase, sizeof gNumberedBase);
    gNumbered = id;
    return true;
}
int takeNumbered(char* base, int cap) {
    const int id = gNumbered;
    snprintf(base, (size_t)cap, "%s", gNumberedBase);
    gNumbered = -1;
    return id;
}

// ---- engine slots --------------------------------------------------------------
int held(int slot) { return slot >= 0 && slot < kSlots ? gHeld[slot] : -1; }
int slotOf(int id) { return id >= 0 && id < tc::kBankSounds ? T().slot[id] : -1; }
int fileNumber(int slot) { return held(slot) + 1; }
bool loaded(int id) {
    const int s = slotOf(id);
    return s >= 0 && addressOf(s) && !(gPhase != Phase::Idle && gL.id == id);
}

bool stays(int slot) { return staysFor(slot, -1); }

int take(int id) { return slotFor(id, false); }

void store(int slot) {
    if (held(slot) < 0) return;
    if (newFileManager.isInstrumentStructChanged(slot)) newFileManager.saveInstrumentStructToWorkspace(slot);
    strInstrument& t = T().ins[gHeld[slot]];
    t = mtProject.instrument[slot];
    t.sample.address = nullptr;
}

void drop(int id) {
    if (gL.id == id) cancel();
    const int slot = slotOf(id);
    if (slot >= 0) {
        newFileManager.clearInstrumentChanged(slot);
        newFileManager.completeLoadedInstrumentStruct(slot, false);
        empty(slot);
    }
    memset(&T().ins[id], 0, sizeof(strInstrument));
    changed();
}

// ---- memory ----------------------------------------------------------------------
bool playing(int id) { return gPlay.has(id); }
bool onPage(int id) { return gPage.has(id); }
bool named(int id) {
    if (playing(id) || onPage(id)) return true;
    return active(id) && (pageWord(id) || !gWordsAll);
}
int pagesNaming(int id, char* out, int cap) {
    int n = 0, len = 0;
    out[0] = 0;
    const PageWord* w = active(id) ? pageWord(id) : nullptr;
    for (int p = 0; w && p <= 32; p++) {
        if (p < 32 ? !(w->pages >> p & 1) : !w->lets) continue;
#ifdef TIDAL_EDITOR
        const char* page = p < 32 ? tidalEditorPageName(p) : "lets";
        if (len < cap) len += snprintf(out + len, (size_t)(cap - len), n ? ", %s" : "%s", page);
#endif
        n++;
    }
    return n;
}
uint32_t staysBytes(int exceptSlot) {
    look();
    uint32_t n = 0;
    for (int s = 0; s < kSlots; s++)
        if (s != exceptSlot && stays(s)) n += newFileManager.getSampleMemorySize(s, s);
    return n;
}
void unload(int slot) {
    newFileManager.releaseSampleMemory(slot);
    voiceStreamManager.clearInstrumentMetadata(slot);
    newFileManager.clearSampleChanged(slot);
    touched(gHeld[slot]);
}
uint32_t lastUsed(int slot) { return gUsed[slot]; }

void audioChanged(int id) {
    if (id >= 0) gSaved.reset(id);
}
void audioSaved(int id) { gSaved.set(id); }
bool audioIsSaved(int id) { return gSaved.has(id); }

bool audioFile(int id, char* file, int cap, uint32_t& offset, uint32_t& bytes, const char* path, const char* name) {
    FileSystem* fs = newFileManager.getFileSystem();
    for (int k = 0; k < 2; k++) {
        if (k == 0) snprintf(file, (size_t)cap, cWorkspaceInstrumentFileFormatNew, id + 1);
        else if (!newFileManager.resolveProjectSoundPath(id, file, (size_t)cap, path, name)) return false;
        if (!newFileManager.getPtiFileDataOffset(file, offset)) continue;
        const uint32_t size = fs->getFileSize(file);
        bytes = size > offset ? size - offset : 0;
        if (bytes) return true;
        engine.updateSdStream();
    }
    return false;
}

void rebindStreams() {
    char file[PATCH_SIZE];
    uint32_t offset, bytes;
    for (int s = 0; s < kSlots; s++)
        if (gHeld[s] >= 0 && addressOf(s) && mtProject.sampleMemory[s].isStreamed &&
            audioFile(gHeld[s], file, sizeof file, offset, bytes))
            voiceStreamManager.rebindInstrumentStreamFile(s, file, offset);
}

// ---- loading ------------------------------------------------------------------------
State state(int id) {
    if (!active(id)) return State::Missing;
    if (loaded(id)) return State::Loaded;
    return gNoRoom.has(id) ? State::NoRoom : gBad.has(id) ? State::Missing : State::Loading;
}
State stateOf(const char* name) {
    char low[kTokenLen + 1];
    if (!lower(name, low)) return State::Missing;
    if (gNamesStale) refreshNames();
    const uint32_t h = hashOf(low);
    Known& k = gKnown[h % 64];
    if (k.hash != h || k.version != gVersion) {
        const int id = findToken(low);
        k.hash = h;
        k.state = id < 0 ? State::Missing : state(id);
        k.version = gVersion;
    }
    return k.state;
}
bool busy() { return gPhase != Phase::Idle; }

void settle() {
    cancel();
    if (gGhost.size) newFileManager.stopNotesFromMemory(pool() + gGhost.at, pool() + gGhost.at + gGhost.size);
    gGhost = tc::PoolBlock();
}

void cancel() {
    if (gPhase == Phase::Idle) return;
    closeFile();
    gPhase = Phase::Idle;
    if (gL.id >= 0) {
        if (addressOf(gL.slot)) unload(gL.slot);
        engine.clearBlockedNoteOnFromInstrument((int8_t)gL.slot);
    }
    gL.id = -1;
}

void update() {
    if (!gReady || newFileManager.getCurrentOperation() != fmNoOperation) return;
#ifdef TC_TIDAL_PLAYER
    if (tidalPlayerCardSuspended()) return;
#endif
    if (gGhost.size && ms() - gGhostSince > 10 && !sounds(pool() + gGhost.at, pool() + gGhost.at + gGhost.size))
        gGhost = tc::PoolBlock();
    if (ahead() < kAhead) return;
    // the screen and the keys share this loop: a pause as long as the work
    // just done, three times that for what is only loaded ahead, none for
    // what should be sounding already
    static uint32_t from = 0, rest = 0;
    if (us() - from < rest) return;
    const uint32_t t0 = us();
    bool hurry = false, spares = false;
    if (gPhase == Phase::Idle) {
        if (ms() - gLookedAt < kLookMs) return;
        look();
        next();  // the work itself starts with the next pass
    } else {
        hurry = gPlay.has(gL.id);
#ifdef TIDAL_EDITOR
        if (tidalEditorWanted(0)) hurry = false;  // the pad waits, nothing is missing
#endif
        spares = gL.optional;
        step();
        if (gPhase == Phase::Idle) gLookedAt = ms() - kLookMs;
    }
    engine.updateSdStream();
    from = us();
    rest = hurry ? 0 : (from - t0) * (spares ? 3 : 1);
}

void lookNow() { look(); }

bool loadNow(int id) {
    if (loaded(id)) return true;
    if (!active(id) || newFileManager.getCurrentOperation() != fmNoOperation) return false;
    if (gPhase != Phase::Idle && gL.id != id) cancel();
    gBad.reset(id);
    gNoRoom.reset(id);
    if (gPhase == Phase::Idle && !begin(id, false)) return false;
    gL.since = ms() - kGiveUpMs + 2000;  // a screen waits for it
    while (gPhase != Phase::Idle) {
        step();
        engine.updateSdStream();
#ifdef TC_TIDAL_PLAYER
        tidalPlayerRefill();
#endif
    }
    return loaded(id);
}

void setPageBank(int bank) {
    if (bank < 0 || bank >= tc::kBanks || bank == gBank) return;
    gBank = bank;
    gBad.clear();
    gSkip.clear();
    gFull = false;
    gNoRoom.clear();
}
int pageBank() { return gBank; }

void reserveEditBuffer(bool on) {
    if (on == gReserved) return;
    settle();
    gReserved = on;
    const uint8_t* lo = pool() + EDIT_BUFF_OFFSET;
    if (on)
        for (int s = 0; s < kSlots; s++)
            if (addressOf(s) && addressOf(s) + newFileManager.getSampleMemorySize(s, s) > lo) unload(s);
    gBad.clear();
    gSkip.clear();
    gFull = false;
    gNoRoom.clear();
    newFileManager.refreshUsedMemory();
}

// ---- the instrument the screens show -------------------------------------------------
int current() { return gCurrent; }
int currentOther() { return gOther; }
void setCurrent(int id) {
    if (id < 0 || id >= tc::kBankSounds) return;
    gCurrent = id;
    gOther = -1;
}
void setCurrentOther(int n) { gOther = n; }
void keep(int slot) { gKeep = held(slot); }
int currentSlot() {
    const int slot = take(gCurrent);
    return slot < 0 ? 0 : slot;
}
bool openCurrent(bool load) {
    gKeep = -1;
    if (gOther >= 0) {
        gInUse = -1;
        mtProject.values.lastUsedInstrument = (uint8_t)gOther;
        return true;
    }
    gInUse = gCurrent;
    const int slot = take(gCurrent);
    if (slot < 0) {  // 48 others play: the screen keeps the one it had
        const int had = held(mtProject.values.lastUsedInstrument);
        if (had >= 0) gCurrent = had;
        gInUse = had;
        return false;
    }
    mtProject.values.lastUsedInstrument = (uint8_t)slot;
    return !load || !active(gCurrent) || loadNow(gCurrent);
}
void closeCurrent() { gInUse = -1; }

bool rename(int id, const char* name) {
    char free[SAMPLE_NAME_SIZE + 1], was[kTokenLen + 1], now[kTokenLen + 1];
    snprintf(was, sizeof was, "%s", banks::name(id));
    const bool theirs = was[0] && findToken(was) == id;  // else code means another one by it
    const bool numbered = freeName(free, sizeof free, name, id);
    const int slot = take(id);
    strInstrument& ins = slot >= 0 ? mtProject.instrument[slot] : T().ins[id];
    snprintf(ins.sample.file_name, sizeof free, "%s", free);
    if (slot >= 0) newFileManager.setInstrumentStructChanged(slot);
    changed();
    tc::sampleToken(free, now, sizeof now);
    if (theirs && now[0] && strcmp(was, now)) {
#ifdef TC_TIDAL_PLAYER
        tidalPlayerRenameSound(was, now);  // what plays goes on
#endif
#ifdef TIDAL_EDITOR
        tidalEditorRenameSound(was, now);
#endif
    }
    return numbered;
}

void setWanted(const char* name) { snprintf(gWanted, sizeof gWanted, "%s", name); }
bool takeWanted(char* out, int cap) {
    snprintf(out, (size_t)cap, "%s", gWanted);
    gWanted[0] = 0;
    return out[0] != 0;
}

}  // namespace banks
