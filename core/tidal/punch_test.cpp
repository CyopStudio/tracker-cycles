// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See punch_test.h; how to read the numbers: core/tidal/README.md.
#include "punch_test.h"

#ifdef TC_PUNCH_TEST
#pragma GCC optimize("Os")  // flash is tight; the copying is memcpy
#include <stdio.h>
#include <string.h>

#include "Platform.h"
#include "cr_section_macros.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "mtAudioEngine.h"
#include "mtStructs.h"
#include "tidal_config.h"
#include "tidal_device.h"
#include "tidal_editor.h"
#include "tidal_player.h"
#include "../../tidal/core/scheduler.h"
#include "../../tidal/editor/editor.h"

extern int16_t externalRamSampleMemory[SAMPLE_MEMORY_SIZE / 2];

namespace {

constexpr const char* kPath = "/punch_test.txt";
constexpr uint32_t kSampleHz = 44118;
constexpr uint32_t kBlockUs = 2902;

Platform* gPlat = nullptr;
bool gOpen = false;
char gLine[2][128];

uint32_t us() { return gPlat->getTimer()->micros(); }
uint32_t ms() { return gPlat->getTimer()->millis(); }
void irqOff() { __asm volatile("cpsid i" ::: "memory"); }
void irqOn() { __asm volatile("cpsie i" ::: "memory"); }

// ---- the report on the card ---------------------------------------------------
// Collected here, written when nothing is waiting for the main loop.
__NOINIT(EXTERNAL_RAM) char gReport[6 * 1024];
int gReportLen = 0;

template <class... A>
void report(const char* fmt, A... a) {
    const int room = (int)sizeof gReport - gReportLen;
    if (room < 2) return;
    const int n = snprintf(gReport + gReportLen, room, fmt, a...);
    gReportLen += n < room ? n : room - 1;
}

void writeReport() {
    if (!gReportLen || tidalPlayerAheadSeconds() < 0.2f || tidalPlayerCardSuspended() ||
        newFileManager.getCurrentOperation() != fmNoOperation)
        return;
    FileSystem* fs = gPlat->getFileSystem();
    auto [ok, fh] = fs->openFile(kPath, fs->exists(kPath) ? FileSystem::kWriteAppend : FileSystem::kWriteCreateNew);
    if (ok && fh) {
        fs->writeFile(gReport, (size_t)gReportLen, fh);
        fs->closeFile(fh);
    }
    gReportLen = 0;
}

// ---- how the music does -------------------------------------------------------
struct Music {
    uint32_t late, lost;
};
Music music() { return Music{tidalPlayerVoice().vstats.late, tidalPlayerScheduler()->stats().dropped}; }

int playingSlots() {
    int n = 0;
    for (int s = 0; s < tc::kSlots; s++) n += tidalPlayerSlotPlaying(s);
    return n;
}

// ---- punch-ins ------------------------------------------------------------------
constexpr int kMoves = 4;
const char* const kMoveName[kMoves] = {"ply 2", "ply 4", "fast 2", "rev"};
const char* const kMoveCode =
    "d1 $ ply 2 $ s \"bd\"\nd2 $ ply 4 $ s \"bd\"\nd3 $ fast 2 $ s \"bd\"\nd4 $ rev $ s \"bd\"\n";
const uint16_t kLeadMs[] = {10, 20, 40, 80};
constexpr int kLeads = sizeof kLeadMs / sizeof kLeadMs[0];

const tc::Program* gMoves = nullptr;
int gHeld = -1;  // the move that is on
bool gOneTrack = false;
int gLeadIdx = 1;

struct Times {
    uint32_t n, sum, max;
    void add(uint32_t t) {
        n++;
        sum += t;
        if (t > max) max = t;
    }
    uint32_t avg() const { return n ? sum / n : 0; }
};
Times gOn[kMoves], gBack;  // key to every track's next notes queued, us
Times gCopy;               // of which: making the changed patterns
Times gFull;               // key to the queue full again (>= 200 ms)
uint32_t gLastUs = 0, gFullFrom = 0;
bool gFullWait = false;
int gLastTracks = 0;
uint32_t gRefused = 0;  // tracks a punch couldn't take (a switch pending, no room)
Music gPunchBase;

void resetPunch() {
    memset(gOn, 0, sizeof gOn);
    gBack = gCopy = gFull = Times{};
    gLastUs = gRefused = 0;
    gFullWait = false;
    gLastTracks = 0;
    DeviceVoice& v = tidalPlayerVoice();
    irqOff();
    v.vstats.maxSounding = v.vstats.capMin = v.vstats.loadMax = v.vstats.lateMax = 0;
    irqOn();
    gPunchBase = music();
}

// `move` on (or -1: off) on the playing tracks (`one`: the cursor's only).
void punch(int move, bool one) {
    tc::Scheduler* sched = tidalPlayerScheduler();
    if (!sched || !gMoves) return;
    const uint32_t t0 = us();
    const uint32_t lead = kLeadMs[gLeadIdx] * kSampleHz / 1000;
    const int cursor = tidalEditorModel() ? tidalEditorModel()->slot() : 0;
    uint32_t mask = 0;
    const int64_t switchAt = (int64_t)sched->block() * tc::kBlockSamples + lead;
    for (int s = 0; s < tc::kSlots; s++) {
        if (!sched->playing(s)) continue;
        if (move >= 0 ? one && s != cursor : !sched->punched(s)) continue;
        uint16_t from = 0, to = 0;
        const uint16_t app = move >= 0 ? gMoves->at(gMoves->block[move]).first : 0;
        if (!sched->punch(s, *gMoves, app, lead, &from, &to)) {
            gRefused += move >= 0;
            continue;
        }
        tidalEditorRelinkPunch(s, from, to);
        mask |= 1u << s;
    }
    if (!mask) return;
    const uint32_t copied = us() - t0;
    // query until every track has 50 ms queued from the switch on (ready:
    // the time shown), then on to 150 ms: a main-loop pass can take 100 ms,
    // and with less queued the music runs dry before the next query
    const int64_t want = switchAt + 50 * (int64_t)kSampleHz / 1000;
    const int64_t enough = switchAt + 150 * (int64_t)kSampleHz / 1000;
    uint32_t t = 0;
    for (;;) {
        bool ready = true, full = true;
        for (int s = 0; s < tc::kSlots; s++) {
            if (!(mask >> s & 1) || !sched->playing(s)) continue;
            const int64_t to = sched->sampleAt(sched->horizon(s));
            if (to < want) ready = false;
            if (to < enough) full = false;
        }
        const uint32_t took = us() - t0;
        if (!t && (ready || took > 150000)) t = took;
        if (full || took > 150000) break;
        sched->update(us, 100);  // a query takes longer: one or a few cheap ones, then look again
        engine.updateSdStream();
    }
    gCopy.add(copied);
    (move >= 0 ? gOn[move] : gBack).add(t);
    gLastUs = t;
    gLastTracks = __builtin_popcount(mask);
    gFullFrom = t0;
    gFullWait = true;
}

bool anyPunched() {
    tc::Scheduler* sched = tidalPlayerScheduler();
    for (int s = 0; sched && s < tc::kSlots; s++)
        if (sched->punched(s)) return true;
    return false;
}

void setHeld(int move) {
    gHeld = move;
    punch(move, gOneTrack);
}

uint32_t punchWorst() {
    uint32_t w = gBack.max;
    for (const Times& t : gOn)
        if (t.max > w) w = t.max;
    return w;
}

void reportPunch(const char* title) {
    if (!gBack.n && !gLastUs) return;
    const Music m = music();
    const DeviceVoice::Stats& v = tidalPlayerVoice().vstats;
    report("=== %s, %lu s after boot: %d tracks playing, move on %s, %u ms ahead\n", title,
           (unsigned long)(ms() / 1000), playingSlots(), gOneTrack ? "one" : "all", kLeadMs[gLeadIdx]);
    report("key to notes ready (us)   times     avg   worst\n");
    for (int i = 0; i < kMoves; i++)
        report("%-24s %6lu %7lu %7lu\n", kMoveName[i], (unsigned long)gOn[i].n, (unsigned long)gOn[i].avg(),
               (unsigned long)gOn[i].max);
    report("%-24s %6lu %7lu %7lu\n", "let go", (unsigned long)gBack.n, (unsigned long)gBack.avg(),
           (unsigned long)gBack.max);
    report("%-24s %6lu %7lu %7lu\n", "(copying the patterns)", (unsigned long)gCopy.n, (unsigned long)gCopy.avg(),
           (unsigned long)gCopy.max);
    report("%-24s %6lu %7lu %7lu\n", "(queue full again)", (unsigned long)gFull.n, (unsigned long)gFull.avg(),
           (unsigned long)gFull.max);
    report("notes late %lu (worst %lu ms), lost %lu; tracks refused %lu; most voices %lu, lowest limit %lu, "
           "audio load max %lu %%\n\n",
           (unsigned long)(m.late - gPunchBase.late), (unsigned long)(v.lateMax * kBlockUs / 1000),
           (unsigned long)(m.lost - gPunchBase.lost), (unsigned long)gRefused, (unsigned long)v.maxSounding,
           (unsigned long)v.capMin, (unsigned long)v.loadMax);
}

// Auto: every move 8 times, 0.45 s on and 0.45 s off
constexpr int kAutoRounds = 32;
constexpr uint32_t kAutoStepMs = 450;
int gAuto = -1;  // step, or -1
uint32_t gAutoAt = 0;

void updateAuto() {
    if (gAuto < 0 || ms() - gAutoAt < kAutoStepMs) return;
    gAutoAt = ms();
    if (gAuto >= kAutoRounds * 2) {
        gAuto = -1;
        reportPunch("punch-ins, auto");
        return;
    }
    setHeld(gAuto & 1 ? -1 : gAuto / 2 % kMoves);
    gAuto++;
}

// ---- samples in the background -----------------------------------------------------
// One instrument at a time: read its file from the card into free memory,
// copy the sample there, let new notes use the copy, wait until the last
// note on the old place has ended, overwrite the old place with noise (so a
// mistake is heard), move the copy up by 4 KB in a gap between its notes
// (what tidying needs when there is no free room), then go back the same way.
constexpr uint32_t kStep = 4096;           // copied at a time
constexpr uint32_t kRead = 16 * 1024;      // read from the card at a time
constexpr uint32_t kSliceUs = 2000;        // of memory work per main-loop pass
constexpr float kAhead = 0.15f;            // music queued before any work is done
constexpr uint32_t kBaseMs = 5000, kQuietMs = 15000, kGapMs = 5000;

enum class Mem : uint8_t { Off, Base, Next, Load, Hash, Out, Quiet, Noise, Gap, Shift, Back, Quiet2, Check };
enum Phase { kPlain, kLoading, kMoving, kShifting, kPhases };
const char* const kPhaseName[kPhases] = {"just playing", "loading", "moving", "moving in a gap"};

Mem gMem = Mem::Off;
int gIns = 0;            // the instrument at work
uint8_t* gHome = nullptr;  // where it belongs
uint8_t* gFree = nullptr;  // the free memory
uint8_t* gAt = nullptr;    // where its address points now
uint32_t gSize = 0, gPos = 0;
uint32_t gHash = 0, gHash2 = 0;
bool gNoisy = false;       // gHome no longer holds the sample
bool gLoaded = false;      // the file's copy is in gFree
uint32_t gSince = 0;
FileSystem::FileHandle gFile = nullptr;

struct PhaseStat {
    uint32_t late, lost, passMaxUs, loadMax;
    float aheadMin;
};
PhaseStat gPh[kPhases];
Phase gPhase = kPlain;
Music gPhaseFrom;
uint32_t gPassAt = 0;

struct MemStat {
    int total, done, streamed, tooBig, noFile, differs, broken, endless;
    int gaps, noGap, gapMissed;
    uint32_t readBytes, readUs, readMaxUs, moveBytes, moveUs, moveMaxUs, quietMaxMs, gapMaxMs, startMs, loadMs;
} gM;

uint32_t bytesOf(int i) {
    const strSampleMemory& m = mtProject.sampleMemory[i];
    return (m.ramFrames ? m.ramFrames : mtProject.instrument[i].sample.length) * 2;
}
uint8_t* addressOf(int i) { return reinterpret_cast<uint8_t*>(mtProject.instrument[i].sample.address); }

uint8_t* usedEnd() {
    uint8_t* end = reinterpret_cast<uint8_t*>(externalRamSampleMemory);
    for (int i = 0; i < kSampleInstrumentsCount; i++)
        if (mtProject.instrument[i].isActive == 1 && addressOf(i) && addressOf(i) + bytesOf(i) > end)
            end = addressOf(i) + bytesOf(i);
    return reinterpret_cast<uint8_t*>(((uintptr_t)end + 3) & ~(uintptr_t)3);
}
uint8_t* memoryEnd() { return reinterpret_cast<uint8_t*>(externalRamSampleMemory) + SAMPLE_MEMORY_SIZE; }

// new notes read the sample at `p` from now on
void pointTo(uint8_t* p) {
    int16_t* const a = reinterpret_cast<int16_t*>(p);
    irqOff();
    mtProject.instrument[gIns].sample.address = a;
    mtProject.sampleMemory[gIns].address[0] = a;
    mtProject.sampleMemory[gIns].address[1] = a;
    irqOn();
    gAt = p;
}

// no note is sounding from [lo, hi)
bool quiet(const uint8_t* lo, const uint8_t* hi) {
    for (int t = 0; t < DeviceVoice::kTracks; t++)
        for (int k = 0; k < DeviceVoice::kPlayers; k++) {
            const uint8_t* a = reinterpret_cast<const uint8_t*>(instrumentPlayer[t].tidalSampleAddress((uint8_t)k));
            if (a && a >= lo && a < hi) return false;
        }
    return true;
}

// us until the instrument's next note (as far as is queued)
uint32_t dueUs() {
    tc::Scheduler* sched = tidalPlayerScheduler();
    uint32_t block = 0;
    if (sched->nextStart((uint8_t)gIns, block)) {
        const int32_t d = (int32_t)(block - sched->block());
        return d > 0 ? (uint32_t)d * kBlockUs : 0;
    }
    const float a = tidalPlayerAheadSeconds();
    return a > 1.0f ? 1000000u : a > 0 ? (uint32_t)(a * 1e6f) : 0;
}

void setPhase(Phase p) {
    if (p == gPhase) return;
    const Music m = music();
    gPh[gPhase].late += m.late - gPhaseFrom.late;
    gPh[gPhase].lost += m.lost - gPhaseFrom.lost;
    gPhaseFrom = m;
    gPhase = p;
}

void go(Mem s) {
    gMem = s;
    gPos = 0;
    gSince = ms();
    switch (s) {
        case Mem::Load: setPhase(kLoading); break;
        case Mem::Hash:
        case Mem::Out: setPhase(kMoving); break;
        case Mem::Gap: setPhase(kShifting); break;
        case Mem::Back: setPhase(kMoving); break;
        default: break;
    }
}

void closeFile() {
    if (gFile) gPlat->getFileSystem()->closeFile(gFile);
    gFile = nullptr;
}

// The .pti file with the instrument's sample: the working copy, or the project's.
bool openSample() {
    FileSystem* fs = gPlat->getFileSystem();
    char path[PATCH_SIZE];
    for (int k = 0; k < 2; k++) {
        uint32_t offset = 0;
        if (k == 0) snprintf(path, sizeof path, cWorkspaceInstrumentFileFormatNew, gIns + 1);
        else if (!newFileManager.resolveProjectInstrumentPtiPath(gIns, path, sizeof path)) return false;
        if (!newFileManager.getPtiFileDataOffset(path, offset) || fs->getFileSize(path) < offset + gSize) continue;
        auto [ok, fh] = fs->openFile(path, FileSystem::kRead);
        if (!ok || !fh) continue;
        gFile = fh;
        if (fs->seekFile(offset, fh)) return true;
        closeFile();
    }
    return false;
}

uint32_t hashStep(uint32_t h, const uint8_t* p, uint32_t n) {
    const uint32_t* w = reinterpret_cast<const uint32_t*>(p);
    for (uint32_t i = 0; i < n / 4; i++) h = (h << 5 | h >> 27) + w[i];
    if (n & 2) h = (h << 5 | h >> 27) + *reinterpret_cast<const uint16_t*>(p + (n & ~3u));
    return h;
}

// Memory work in kStep pieces, kSliceUs per pass; true when done.
template <class F>
bool slices(F step) {
    const uint32_t t0 = us();
    while (gPos < gSize) {
        const uint32_t n = gSize - gPos < kStep ? gSize - gPos : kStep;
        step(gPos, n);
        gPos += n;
        if (us() - t0 >= kSliceUs) break;
    }
    return gPos >= gSize;
}
bool copyPart(uint8_t* to, const uint8_t* from) {
    const uint32_t t0 = us(), p0 = gPos;
    const bool done = slices([&](uint32_t at, uint32_t n) { memcpy(to + at, from + at, n); });
    const uint32_t t = us() - t0;
    gM.moveUs += t;
    gM.moveBytes += gPos - p0;
    if (t > gM.moveMaxUs) gM.moveMaxUs = t;
    return done;
}
void shiftStep(uint32_t at, uint32_t n) {  // up by kStep over itself, from the top down
    uint8_t* p = gFree + (gSize - at - n);
    memcpy(p + kStep, p, n);
}
uint32_t moveTime(uint32_t bytes) {  // us, from what was measured so far
    return gM.moveBytes > 65536 ? (uint32_t)((uint64_t)bytes * gM.moveUs / gM.moveBytes) : bytes / 6;
}

uint32_t per100(uint32_t bytes, uint32_t t) {  // MB/s x 100
    return t ? (uint32_t)((uint64_t)bytes * 100 / t) : 0;
}

void finish(const char* why) {
    closeFile();
    if (gMem > Mem::Next) {
        engine.clearBlockedNoteOnFromInstrument((int8_t)gIns);
        if (gMem == Mem::Shift && addressOf(gIns) == gAt) {  // half moved: the rest first
            for (; gPos < gSize; gPos += kStep) shiftStep(gPos, gSize - gPos < kStep ? gSize - gPos : kStep);
            pointTo(gFree + kStep);
        }
        if (gAt != gHome && addressOf(gIns) == gAt) {  // else a project was loaded over it: not ours any more
            if (gNoisy) memcpy(gHome, gAt, gSize);
            pointTo(gHome);
        }
    }
    gNoisy = false;
    const bool base = gMem == Mem::Base;
    gMem = Mem::Off;
    const Phase last = gPhase;
    setPhase(last == kPlain ? kLoading : kPlain);  // closes the last phase's counts
    if (base) {
        snprintf(gLine[1], sizeof gLine[1], "Memory: %s", why);
        return;
    }
    const uint32_t rd = per100(gM.readBytes, gM.readUs), mv = per100(gM.moveBytes, gM.moveUs);
    const uint32_t eff = per100(gM.readBytes, gM.loadMs * 1000);
    uint32_t late = 0, lost = 0;
    for (int i = kLoading; i < kPhases; i++) late += gPh[i].late, lost += gPh[i].lost;
    snprintf(gLine[1], sizeof gLine[1], "Memory %s: %d of %d, load %lu.%lu MB/s, gap %d of %d, late %lu, lost %lu, bad %d",
             why, gM.done, gM.total, (unsigned long)(eff / 100), (unsigned long)(eff / 10 % 10), gM.gaps,
             gM.gaps + gM.noGap, (unsigned long)late, (unsigned long)lost, gM.broken);
    report("=== memory, %lu s after boot, %s: %d tracks playing, %lu s\n", (unsigned long)(ms() / 1000), why,
           playingSlots(), (unsigned long)((ms() - gM.startMs) / 1000));
    report("instruments: %d of %d done; %d stream from the card (skipped), %d too big for the free memory\n", gM.done,
           gM.total, gM.streamed, gM.tooBig);
    report("card: %lu KB, %lu.%02lu MB/s while reading, %lu.%02lu MB/s with the waits, longest read %lu us; no file %d, "
           "differs from memory %d\n",
           (unsigned long)(gM.readBytes / 1024), (unsigned long)(rd / 100), (unsigned long)(rd % 100),
           (unsigned long)(eff / 100), (unsigned long)(eff % 100), (unsigned long)gM.readMaxUs, gM.noFile, gM.differs);
    report("moves: %lu KB, %lu.%02lu MB/s, longest slice %lu us; longest wait for the last note %lu ms, never ended %d; "
           "samples damaged %d\n",
           (unsigned long)(gM.moveBytes / 1024), (unsigned long)(mv / 100), (unsigned long)(mv % 100),
           (unsigned long)gM.moveMaxUs, (unsigned long)gM.quietMaxMs, gM.endless, gM.broken);
    report("in a gap between notes: %d found one (longest wait %lu ms), %d didn't in %lu s, %d finished too late\n",
           gM.gaps, (unsigned long)gM.gapMaxMs, gM.noGap, (unsigned long)(kGapMs / 1000), gM.gapMissed);
    report("%-16s %5s %5s %10s %13s %7s\n", "music while", "late", "lost", "least ahead", "longest pass", "load");
    for (int i = 0; i < kPhases; i++)
        report("%-16s %5lu %5lu %8d ms %10lu us %5lu %%\n", kPhaseName[i], (unsigned long)gPh[i].late,
               (unsigned long)gPh[i].lost, gPh[i].aheadMin > 10.0f ? -1 : (int)(gPh[i].aheadMin * 1000.0f),
               (unsigned long)gPh[i].passMaxUs, (unsigned long)gPh[i].loadMax);
    report("\n");
}

void startMemory() {
    if (newFileManager.getCurrentOperation() != fmNoOperation || tidalPlayerCardSuspended()) {
        snprintf(gLine[1], sizeof gLine[1], "Memory: the card is busy, try again");
        return;
    }
    memset(&gM, 0, sizeof gM);
    memset(gPh, 0, sizeof gPh);
    for (PhaseStat& p : gPh) p.aheadMin = 1e9f;
    for (int i = 0; i < kSampleInstrumentsCount; i++)
        if (mtProject.instrument[i].isActive == 1) {
            if (mtProject.sampleMemory[i].isStreamed) gM.streamed++;
            else gM.total++;
        }
    gM.startMs = ms();
    gPhase = kPlain;
    gPhaseFrom = music();
    gPassAt = 0;
    gIns = -1;
    gNoisy = false;
    go(Mem::Base);
}

void updateMemory() {
    if (gMem == Mem::Off) return;
    const uint32_t now = us();
    const float ahead = tidalPlayerAheadSeconds();
    {
        PhaseStat& p = gPh[gPhase];
        if (gPassAt && now - gPassAt > p.passMaxUs) p.passMaxUs = now - gPassAt;
        gPassAt = now;
        if (ahead < p.aheadMin) p.aheadMin = ahead;
        const uint32_t load = (uint32_t)tidalPlayerAudioLoad();
        if (load > p.loadMax) p.loadMax = load;
    }
    if (!tidalEditorShown()) return finish("stopped (left the editor)");
    if (newFileManager.getCurrentOperation() != fmNoOperation || tidalPlayerCardSuspended())
        return finish("stopped (the card is busy)");
    if (gMem > Mem::Next && addressOf(gIns) != gAt) return finish("stopped (the samples changed)");
    if (ahead < kAhead) return;  // the music first

    switch (gMem) {
        case Mem::Base:
            if (ms() - gSince >= kBaseMs) go(Mem::Next);
            break;
        case Mem::Next: {
            gFree = usedEnd();
            if (!quiet(gFree, memoryEnd())) break;  // notes of the last one still ring there
            gIns++;
            if (gIns >= kSampleInstrumentsCount) return finish("done");
            if (mtProject.instrument[gIns].isActive != 1 || mtProject.sampleMemory[gIns].isStreamed) break;
            gSize = bytesOf(gIns);
            gHome = gAt = addressOf(gIns);
            if (!gHome || !gSize) break;
            if (gFree + gSize + kStep > memoryEnd()) {
                gM.tooBig++;
                break;
            }
            const bool file = openSample();
            if (!file) gM.noFile++;
            go(file ? Mem::Load : Mem::Hash);
            gHash = gHash2 = 0;
            gNoisy = gLoaded = false;
            break;
        }
        case Mem::Load: {  // one read per pass
            const uint32_t n = gSize - gPos < kRead ? gSize - gPos : kRead;
            const uint32_t t0 = us();
            const int32_t got = gPlat->getFileSystem()->readFile(gFree + gPos, n, gFile);
            const uint32_t t = us() - t0;
            gM.readUs += t;
            if (t > gM.readMaxUs) gM.readMaxUs = t;
            if (got > 0) gM.readBytes += (uint32_t)got, gPos += (uint32_t)got;
            if (got != (int32_t)n || gPos >= gSize) {
                closeFile();
                gM.loadMs += ms() - gSince;
                const bool all = gPos >= gSize;
                gLoaded = all;
                go(Mem::Hash);
                if (!all) gM.noFile++;
            }
            break;
        }
        case Mem::Hash:  // the sample's checksum, and is the file the same?
            if (slices([&](uint32_t at, uint32_t n) {
                    gHash = hashStep(gHash, gHome + at, n);
                    gHash2 = hashStep(gHash2, gFree + at, n);
                })) {
                if (gLoaded && gHash != gHash2) gM.differs++;
                go(Mem::Out);
            }
            break;
        case Mem::Out:
            if (copyPart(gFree, gHome)) {
                pointTo(gFree);
                go(Mem::Quiet);
            }
            break;
        case Mem::Quiet:
        case Mem::Quiet2: {
            const uint8_t* old = gMem == Mem::Quiet ? gHome : gFree;
            const uint32_t waited = ms() - gSince;
            if (quiet(old, old + gSize + (gMem == Mem::Quiet ? 0 : kStep))) {
                if (waited > gM.quietMaxMs) gM.quietMaxMs = waited;
                go(gMem == Mem::Quiet ? Mem::Noise : Mem::Check);
            } else if (gMem == Mem::Quiet && waited > kQuietMs) {  // a drone: leave it where it is
                gM.endless++;
                pointTo(gHome);
                go(Mem::Next);
            }
            break;
        }
        case Mem::Noise:  // quiet noise: heard at once if anything still reads the old place
            gNoisy = true;
            if (slices([&](uint32_t at, uint32_t n) {
                    static uint32_t r = 1;
                    int16_t* w = reinterpret_cast<int16_t*>(gHome + at);
                    for (uint32_t i = 0; i < n / 2; i++) {
                        r = r * 1664525u + 1013904223u;
                        w[i] = (int16_t)((int32_t)r >> 18);
                    }
                }))
                go(Mem::Gap);
            break;
        case Mem::Gap: {  // silent, and long enough until its next note?
            const uint32_t waited = ms() - gSince;
            if (dueUs() > moveTime(gSize) * 2 + 20000 && quiet(gFree, gFree + gSize)) {
                if (waited > gM.gapMaxMs) gM.gapMaxMs = waited;
                gM.gaps++;
                engine.setBlockedNoteOnFromInstrument((int8_t)gIns);
                go(Mem::Shift);
            } else if (waited > kGapMs) {
                gM.noGap++;
                go(Mem::Back);
            }
            break;
        }
        case Mem::Shift: {
            const uint32_t t0 = us(), p0 = gPos;
            bool done = slices(shiftStep);
            // its next note is close: the rest at once
            while (!done && dueUs() < moveTime(gSize - gPos) + 25000) done = slices(shiftStep);
            const uint32_t t = us() - t0;
            gM.moveUs += t;
            gM.moveBytes += gPos - p0;
            if (t > gM.moveMaxUs) gM.moveMaxUs = t;
            if (done) {
                if (dueUs() == 0) gM.gapMissed++;
                pointTo(gFree + kStep);
                engine.clearBlockedNoteOnFromInstrument((int8_t)gIns);
                go(Mem::Back);
            }
            break;
        }
        case Mem::Back:
            if (copyPart(gHome, gAt)) {
                pointTo(gHome);
                gNoisy = false;
                gHash2 = 0;
                go(Mem::Quiet2);
            }
            break;
        case Mem::Check:
            if (slices([&](uint32_t at, uint32_t n) { gHash2 = hashStep(gHash2, gHome + at, n); })) {
                if (gHash2 != gHash) gM.broken++;
                gM.done++;
                go(Mem::Next);
            }
            break;
        default: break;
    }
}

// ---- the two lines ------------------------------------------------------------------
void updateLines() {
    static uint32_t last = 0;
    if (ms() - last < 250) return;
    last = ms();
    char was[2][sizeof gLine[0]];
    memcpy(was, gLine, sizeof was);
    const Music m = music();
    const DeviceVoice::Stats& v = tidalPlayerVoice().vstats;
    const uint32_t worst = punchWorst();
    if (!gLastUs)
        snprintf(gLine[0], sizeof gLine[0], "Punch-in test: hold screen button 1-4 while patterns play. Perform closes");
    else
        snprintf(gLine[0], sizeof gLine[0],
                 "%d tracks ready in %lu.%lu ms (worst %lu.%lu), late %lu, lost %lu, voices %lu of %lu, load %lu %%%s",
                 gLastTracks, (unsigned long)(gLastUs / 1000), (unsigned long)(gLastUs / 100 % 10),
                 (unsigned long)(worst / 1000), (unsigned long)(worst / 100 % 10),
                 (unsigned long)(m.late - gPunchBase.late), (unsigned long)(m.lost - gPunchBase.lost),
                 (unsigned long)v.maxSounding, (unsigned long)v.capMin, (unsigned long)v.loadMax,
                 gAuto >= 0 ? ", auto ..." : "");
    if (gMem == Mem::Base) snprintf(gLine[1], sizeof gLine[1], "Memory: measuring the music on its own first (5 s)");
    else if (gMem != Mem::Off) {
        static const char* const what[] = {"",        "",      "next",          "loading",     "checking",
                                           "copying", "waiting for its last note", "clearing", "waiting for a gap",
                                           "moving in a gap", "copying back", "waiting for its last note", "checking"};
        snprintf(gLine[1], sizeof gLine[1], "Memory: instrument %d, %s (%d of %d done)", gIns < 0 ? 1 : gIns + 1,
                 what[(int)gMem], gM.done, gM.total);
    }
    if (memcmp(was, gLine, sizeof was)) tidalEditorSetDirty();
}

void closeMode() {
    if (!gOpen) return;
    gOpen = false;
    gAuto = -1;
    gHeld = -1;
    if (gMem != Mem::Off) finish("stopped");
    reportPunch("punch-ins");
    tidalEditorSetDirty();
}

}  // namespace

bool punchTestOpen() { return gOpen; }
const char* punchTestLine(int line) { return gLine[line & 1]; }

void punchTestToggle() {
    if (gOpen) return closeMode();
    if (!tidalPlayerScheduler()) return;
    gMoves = tidalPlayerParse(kMoveCode);
    snprintf(gLine[1], sizeof gLine[1], "%s", gMoves ? "Memory test: button 8" : "the test's code doesn't parse");
    gOpen = true;
    resetPunch();
    tidalEditorSetDirty();
}

const char* punchTestLabel(int key) {
    static char lead[12];
    switch (key) {
        case 4: return gOneTrack ? "1 track" : "All";
        case 5: snprintf(lead, sizeof lead, "%u ms", kLeadMs[gLeadIdx]); return lead;
        case 6: return gAuto >= 0 ? "Stop" : "Auto";
        case 7: return gMem != Mem::Off ? "Stop" : "Memory";
        default: return key >= 0 && key < kMoves ? kMoveName[key] : "";
    }
}

void punchTestKey(int key, bool pressed) {
    if (!gOpen) return;
    if (key < kMoves) {
        if (gAuto >= 0) return;
        if (pressed) setHeld(key);
        else if (gHeld == key) setHeld(-1);
    } else if (pressed && key == 7) {
        if (gMem != Mem::Off) finish("stopped");
        else startMemory();
    } else if (pressed) {  // another setting or run: its own numbers
        const bool wasAuto = gAuto >= 0;
        gAuto = -1;
        setHeld(-1);
        if (key == 6 && wasAuto) reportPunch("punch-ins, auto (stopped)");
        else reportPunch("punch-ins");
        resetPunch();
        if (key == 4) gOneTrack = !gOneTrack;
        else if (key == 5) gLeadIdx = (gLeadIdx + 1) % kLeads;
        else if (key == 6 && !wasAuto) {
            gAuto = 0;
            gAutoAt = ms() - kAutoStepMs;
        }
    }
    tidalEditorSetDirty();
}

void punchTestUpdate(Platform* platform) {
    gPlat = platform;
    if (!tidalPlayerScheduler()) return;
    if (gOpen && !tidalEditorShown()) closeMode();
    if (gHeld < 0 && anyPunched()) punch(-1, false);  // let go while a switch was pending
    if (gFullWait && tidalPlayerAheadSeconds() >= 0.2f) {
        gFullWait = false;
        gFull.add(us() - gFullFrom);
    }
    if (gOpen) {
        updateAuto();
        updateMemory();
        updateLines();
    }
    writeReport();
}
#endif
