// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See tidal_player.h.
#include "tidal_player.h"

#ifdef TC_TIDAL_PLAYER
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <new>

#include "Platform.h"
#include "Profiler.h"
#include "fileManager.h"
#include "cr_section_macros.h"
#include "mtAudioEngine.h"
#include "mtMidi.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#include "tidal_config.h"
#include "../../tidal/core/check.h"
#include "../../tidal/core/parse.h"
#include "../../tidal/core/clock_follow.h"
#include "../../tidal/core/scheduler.h"
#include "../../tidal/core/sample_pool.h"
#include "../../tidal/editor/usb_mirror.h"
#include "tidal_banks.h"
#include "tidal_device.h"

#ifndef PLATFORM_IMX
extern "C" char* __brkval;  // the heap's end (teensy core)
#else
extern "C" char _vStackBase[];  // the stack region's low end (linkerScript.ld)
#endif

namespace {

// ---- memory (as the tick test: SDRAM isn't up for static constructors) --------
constexpr int kQueryCap = 256;
unsigned char schedRaw[sizeof(tc::Scheduler)] __attribute__((aligned(8)));  // the interrupt reads it
__NOINIT(EXTERNAL_RAM) unsigned char storageRaw[sizeof(tc::Entry) * tc::Scheduler::kStorageEntries]
    __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) unsigned char liveRaw[sizeof(tc::Program)] __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) unsigned char editRaw[sizeof(tc::Program)] __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) unsigned char bufRaw[sizeof(tc::Event) * kQueryCap] __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) char fileText[16384];
// the engine's query working set in internal RAM (bench v6: up to 2x faster)
constexpr int kFastEvents = 256, kFastCtls = 1024, kFastParams = 128;
// 25,616 B with 52-B events; 27,664 B with TC_EVENT_SRC (60-B events, 4 steps);
// 28,688 B with 6 steps per event (64-B events: every pattern of an acid line
// lights); 29,200 B with 2 steps per patterned-argument value (36-B params:
// fast "<1 2>" lights its 1 / 2); 31,248 B with function marks (every,
// sometimes ...: 72-B events). Too small and the engine quietly uses its
// SDRAM arena (slower)
#ifndef PLATFORM_IMX
unsigned char fastMem[31 * 1024] __attribute__((aligned(8)));
#else
// IMX: SRAM_DTC is full; its SDRAM sits behind the M7's D-cache (unlike the
// MK66's uncached bus), so the working set lives there
__NOINIT(EXTERNAL_RAM) unsigned char fastMem[31 * 1024] __attribute__((aligned(8)));
#endif
#if TC_EVENT_SRC
// lit steps (the editor's highlighting): source steps of queued entries, and
// the records of played ones
__NOINIT(EXTERNAL_RAM) uint16_t litSrc[tc::Scheduler::kLitSrcWords];
__NOINIT(EXTERNAL_RAM) unsigned char litRingRaw[sizeof(tc::LitRecord) * tc::kLitRing] __attribute__((aligned(8)));
#endif

constexpr uint32_t kUpdateBudgetUs = 4000;  // per main-loop pass
constexpr uint32_t kStartMs = 3000, kStartLatestMs = 60000;
constexpr int kPulsesPerCycle = 96;  // MIDI clock: 24 ppqn x 4 beats per cycle
constexpr float kSampleRate = (float)kTidalSampleRate;

tc::Scheduler* sched = nullptr;
tc::Program* live = nullptr;
tc::Program* edit = nullptr;
Platform* gPlatform = nullptr;
DeviceHost host;
DeviceVoice voice;
tc::TrackerMapper mapper;

bool gStarted = false;
char gMessage[96] = "";
// Tracker-mode problems found at evaluate (the scheduler keeps its own errors)
char gSlotError[tc::kSlots][96];
uint32_t gInstrumentSig = 0;
uint32_t gLastSigCheckMs = 0;
uint32_t gLastSnapMs = 0;

uint32_t clockUs() { return gPlatform->getTimer()->micros(); }
void irqOff() { __asm volatile("cpsid i" ::: "memory"); }
void irqOn() { __asm volatile("cpsie i" ::: "memory"); }

// ---- MIDI clock out --------------------------------------------------------------
// The main loop publishes where Tidal's cycle clock is (snapshot: a sample, the
// clock pulse position there, pulses per sample); the interrupt extrapolates
// and sends a pulse whenever it crosses one, with its offset inside the block.
struct ClockSnap {
    int64_t s0;
    int32_t base;  // whole pulses (hours of music: too many for a float)
    float pulse0;  // the rest, and pulseAt(): from there
    float pulsesPerSample;
};
ClockSnap gSnap[2];
volatile uint8_t gSnapIdx = 0;     // the one the interrupt reads
volatile bool gClockArmed = false;  // send Start at gStartPulse
volatile bool gClockRunning = false;
volatile int32_t gStartPulse = 0;
int32_t gLastPulse = 0;             // interrupt only
tc::ClockFollow gFollow;            // the outside clock (docs/tidal_midi_clock.md)
constexpr float kBlocksPerSecond = kSampleRate / tc::kBlockSamples;

void publishSnap() {
    const int64_t s0 = (int64_t)(sched->block() + 1) * tc::kBlockSamples;
    const tc::Q c = sched->cycleAt(s0);
    const tc::Q cps = sched->cpsAt(c);
    ClockSnap& n = gSnap[gSnapIdx ^ 1];
    n.s0 = s0;
    const int64_t p = (int64_t)c.n * kPulsesPerCycle;
    n.base = (int32_t)(p / c.d);
    n.pulse0 = (float)(p % c.d) / (float)c.d;
    n.pulsesPerSample = (float)cps.n / (float)cps.d * kPulsesPerCycle / kSampleRate;
    gSnapIdx = (uint8_t)(gSnapIdx ^ 1);
}

float pulseAt(const ClockSnap& s, int64_t sample) { return s.pulse0 + (float)(sample - s.s0) * s.pulsesPerSample; }

// ---- project / evaluate -------------------------------------------------------------
uint32_t instrumentSignature() {  // of what is in the engine's slots
    uint32_t h = 2166136261u;
    for (int i = 0; i < kSampleInstrumentsCount; i++) {
        const strInstrument& ins = mtProject.instrument[i];
        h = (h ^ (uint32_t)ins.isActive) * 16777619u;
        if (!ins.isActive) continue;
        for (const char* c = ins.sample.file_name; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
        h = (h ^ ins.playMode) * 16777619u;
    }
    return h;
}

void transportPlay() {}  // the editor evaluates (Pattern); Play on other screens does nothing
void transportStop() { tidalPlayerHush(); }
bool transportPlaying() { return tidalPlayerAnyPlaying(); }

void start() {
    sched = new (schedRaw) tc::Scheduler();
    live = new (liveRaw) tc::Program();
    edit = new (editRaw) tc::Program();
    tc::Event* buf = reinterpret_cast<tc::Event*>(bufRaw);
    for (int i = 0; i < kQueryCap; i++) new (&buf[i]) tc::Event();
    if (tc::engineMemoryBytes(kFastEvents, kFastCtls, kFastParams) <= (int)sizeof fastMem)
        tc::engineUseMemory(fastMem, kFastEvents, kFastCtls, kFastParams);
    mapper.init(&host, kSampleRate);
    sched->init(live, buf, kQueryCap, &mapper, reinterpret_cast<tc::Entry*>(storageRaw),
                tc::Scheduler::Hooks{irqOff, irqOn});
#ifndef PLATFORM_IMX
    sched->setSampleRate(750000, 17);  // 180 MHz * 16 / 255 / 256
#else
    sched->setSampleRate(44100, 1);  // SAI1: 11.2896 MHz / 256
#endif
    sched->setSlotPlayers(DeviceVoice::kPlayers);
#if TC_EVENT_SRC
    sched->setLitStorage(litSrc, reinterpret_cast<tc::LitRecord*>(litRingRaw));
#endif
    memset(gSlotError, 0, sizeof gSlotError);
    gInstrumentSig = instrumentSignature();
    publishSnap();
    sequencer.setTransport(transportPlay, transportStop, transportPlaying);
    gStarted = true;
}

void setTempoFromCps() {
    const tc::Q cps = sched->cps();
    sequencer.setTempo((float)cps.n / (float)cps.d * 240.0f);  // one cycle = one 4-beat bar
}

}  // namespace

// ---- API ----------------------------------------------------------------------------

static volatile bool gCardSuspended = false;
void tidalPlayerSetCardSuspended(bool on) { gCardSuspended = on; }
bool tidalPlayerCardSuspended() { return gCardSuspended; }

bool tidalPlayerReadText(const char* path, const char*& text, int& len, char* msg, int msgLen) {
    msg[0] = 0;
    if (!gPlatform) return snprintf(msg, msgLen, "the player isn't running yet"), false;
    if (gCardSuspended) return snprintf(msg, msgLen, "the card is in USB storage mode"), false;
    FileSystem* fs = gPlatform->getFileSystem();
    if (!fs->exists(path)) return snprintf(msg, msgLen, "no %s on the card", path), false;
    auto [ok, fh] = fs->openFile(path, FileSystem::kRead);
    int32_t n = (ok && fh) ? fs->readFile(fileText, sizeof fileText - 1, fh) : -1;
    if (ok && fh) fs->closeFile(fh);
    if (n < 0) return snprintf(msg, msgLen, "can't read %s", path), false;
    if (n >= (int32_t)sizeof fileText - 1)
        return snprintf(msg, msgLen, "%s is over %u bytes", path, (unsigned)sizeof fileText - 1), false;
    fileText[n] = 0;
    text = fileText;
    len = (int)n;
    return true;
}

bool tidalPlayerReadFile(const char*& text, int& len, char* msg, int msgLen) {
    if (!gStarted) return snprintf(msg, msgLen, "the player isn't running yet"), false;
    return tidalPlayerReadText(kTidalPlayerFile, text, len, msg, msgLen);
}

bool tidalPlayerWriteText(const char* path, const char* text, int len, char* msg, int msgLen) {
    if (!gPlatform) return snprintf(msg, msgLen, "the player isn't running yet"), false;
    if (gCardSuspended) return snprintf(msg, msgLen, "the card is in USB storage mode"), false;
    FileSystem* fs = gPlatform->getFileSystem();
    auto [ok, fh] = fs->openFile(path, FileSystem::kWriteCreateNew);
    if (!ok || !fh) return snprintf(msg, msgLen, "can't write %s", path), false;
    fs->writeFile(text, (size_t)len, fh);
    fs->closeFile(fh);
    snprintf(msg, msgLen, "saved %s", path);
    return true;
}

bool tidalPlayerWriteFile(const char* text, int len, char* msg, int msgLen) {
    return tidalPlayerWriteText(kTidalPlayerFile, text, len, msg, msgLen);
}

namespace {
// MIDI Start on the next cycle boundary (where `dN $` switches), when
// something starts from silence
void armClockIfStarting(bool wasPlaying) {
    if (wasPlaying || gClockRunning) return;
    publishSnap();
    gStartPulse = gFollow.held() ? gSnap[gSnapIdx].base : (gSnap[gSnapIdx].base / kPulsesPerCycle + 1) * kPulsesPerCycle;
    gClockArmed = true;
}
}  // namespace

void tidalPlayerSetCps(const tc::Program& p) {
    if (!gStarted || !p.cpsExpr || gFollow.following()) return;
    tc::Event* buf = reinterpret_cast<tc::Event*>(bufRaw);
    tc::Error qe;
    int q = tc::queryPattern(p, p.cpsExpr, tc::Arc{tc::Q{0, 1}, tc::Q{1, 1}}, buf, kQueryCap, qe);
    if (q > 0 && buf[0].v.t == tc::VT::Num) {
        const tc::Val& v = buf[0].v;
        sched->setCps(v.exact ? v.q : tc::qmake(llroundf(v.fl * 100000.0f), 100000));
        setTempoFromCps();
    }
}

bool tidalPlayerEvaluate(const tc::Program& p, int slot, char* msg, int msgLen, uint16_t* liveRoot) {
    if (!gStarted) return snprintf(msg, msgLen, "the player isn't running yet"), false;
    const bool wasPlaying = tidalPlayerAnyPlaying();
    tc::Error err;
    if (!sched->evaluate(p, slot, err, liveRoot)) return snprintf(msg, msgLen, "%s", err.msg), false;
    if (gFollow.held()) sched->switchNow(slot, 0);  // from the first beat after Start on
    gSlotError[slot][0] = 0;
    armClockIfStarting(wasPlaying);
    return true;
}

#ifdef TIDAL_PUNCH_TEST
tc::Scheduler* tidalPlayerScheduler() { return gStarted ? sched : nullptr; }
DeviceVoice& tidalPlayerVoice() { return voice; }
const tc::Program* tidalPlayerParse(const char* code) {
    tc::Error e, ce;
    edit->clear();
    return tc::parseFile(*edit, code, (int)strlen(code), e) && tc::checkProgram(*edit, ce) ? edit : nullptr;
}
#endif

// Perform mode's moves (EditorOutput::punch). The numbers are the punch-in
// test's (core/tidal/README.md): the change is 40 ms after the key, and 150 ms
// from there are queued before anything else runs.
static void fillAhead(uint32_t slots, uint32_t t0) {
    const int64_t enough = (int64_t)sched->block() * tc::kBlockSamples + (uint32_t)kTidalSampleRate * 190 / 1000;
    for (bool full = !slots; !full && clockUs() - t0 < 150000;) {
        sched->update(clockUs, 100);  // a query takes longer: one or a few cheap ones, then look again
        engine.updateSdStream();
        full = true;
        for (int s = 0; s < tc::kSlots; s++)
            if ((slots >> s & 1) && sched->playing(s) && sched->sampleAt(sched->horizon(s)) < enough) full = false;
    }
}

uint32_t tidalPlayerRequeue(uint32_t slots, bool now) {
    const uint32_t t0 = clockUs();
    for (int s = 0; s < tc::kSlots; s++)
        if ((slots >> s & 1) && !(now ? sched->switchNow(s, (uint32_t)kTidalSampleRate * 40 / 1000) : sched->cancelSwitch(s)))
            slots &= ~(1u << s);
    if (now) fillAhead(slots, t0);
    return slots;
}

void tidalPlayerEncoders(uint32_t encoders) {
    if (!gStarted) return;
    const uint32_t t0 = clockUs();
    uint32_t slots = sched->encoderSlots(encoders);
    for (int s = 0; s < tc::kSlots; s++)
        if ((slots >> s & 1) && !sched->requery(s, (uint32_t)kTidalSampleRate * 40 / 1000)) slots &= ~(1u << s);
    fillAhead(slots, t0);
}

void tidalPlayerEncoderControls(uint32_t encoders, const tc::EncoderState* was) {
    if (!gStarted || gFollow.held()) return;
    const uint32_t slots = sched->encoderSlots(encoders);
    for (int s = tc::kSampleSlots; s < tc::kSlots; s++) {
        if (!(slots >> s & 1)) continue;
        const uint32_t t0 = clockUs();
        while (!sched->sendControls(s, was) && clockUs() - t0 < 6000) {}  // the last slot's go out with the next block
        engine.updateSdStream();
    }
}

void tidalPlayerEncoderFreeze(int i) {
    if (gStarted) sched->encoderFreeze(i);
}
bool tidalPlayerEncoderPlays(int i, tc::EncoderUse& u) { return gStarted && sched->encoderPlays(i, u); }

uint16_t tidalPlayerPlainRoot(int slot) { return sched->plainRoot(slot); }

uint32_t tidalPlayerPunch(uint32_t slots, const char* code, int32_t fromCycle, void (*moved)(int, uint16_t, uint16_t)) {
    if (!gStarted) return slots;
    constexpr uint32_t kHz = (uint32_t)kTidalSampleRate;
    uint16_t root = 0;
    if (code[0]) {
        tc::Error e;
        edit->clear();
        root = tc::parseExpr(*edit, code, (int)strlen(code), e);
        if (!root) return slots;  // (the moves are ours: only a full pool)
    }
    const uint32_t t0 = clockUs();
    uint32_t done = 0;
    for (int s = 0; s < tc::kSlots; s++) {
        uint16_t from = 0, to = 0;
        if (!(slots >> s & 1)) continue;
        if (!sched->punch(s, *edit, root, kHz * 40 / 1000, &from, &to, tc::qint(fromCycle))) continue;
        moved(s, from, to);
        done |= 1u << s;
    }
    fillAhead(done, t0);
    return done;
}

tc::Program& tidalPlayerScratch() { return *edit; }

void tidalPlayerMidiIn(TidalMidiIn what, int beats) {
    switch (what) {
        case TidalMidiIn::Clock: return gFollow.clock();
        case TidalMidiIn::Start: return gFollow.start();
        case TidalMidiIn::Stop: return gFollow.stop();
        case TidalMidiIn::Continue: return gFollow.resume();
        case TidalMidiIn::Position: return gFollow.songPosition(beats);
    }
}
bool tidalPlayerFollows() { return gFollow.following(); }
bool tidalPlayerWaits() { return gFollow.held(); }

// Main loop: the music from where the outside transport wants it, and its tempo
static void followClock() {
    uint32_t id;
    int32_t at;
    if (gFollow.wanted(id, at)) {
        const uint32_t t0 = clockUs();
        sched->restart(tc::qmake(at, kPulsesPerCycle));
        fillAhead(0xFFFF, t0);
        publishSnap();
        if (tidalPlayerAnyPlaying()) {  // clock out: Start on this bar, or the next
            gStartPulse = (at + kPulsesPerCycle - 1) / kPulsesPerCycle * kPulsesPerCycle;
            gClockArmed = true;
        }
        gFollow.ready(id);
    }
    if (!gFollow.settled()) return;
    // setcps goes along, in steps of 0.1 BPM: what is queued from now on is
    // made for the right tempo, and step() has little to do
    const int bpm10 = (int)(gFollow.perBlock() * kBlocksPerSecond * 25.0f + 0.5f);
    const tc::Q cps = sched->cps();
    if (fabsf((float)cps.n / (float)cps.d * 2400.0f - (float)bpm10) < 2.5f) return;
    sched->setCps(tc::qmake(bpm10, 2400));
    setTempoFromCps();
}

uint32_t tidalPlayerNotes(int slot, uint32_t hold) {
    sched->holdNotes(hold);
    return sched->notes(slot);
}

uint32_t tidalPlayerPunchFailed() { return sched->takePunchFailed(); }

uint16_t tidalPlayerPunchRoot(int slot) { return sched->punchRoot(slot); }

bool tidalPlayerClock(int32_t& cycle, float& part, float& cps) {
    if (!gStarted) return false;
    const tc::Q c = sched->cycleAt((int64_t)sched->block() * tc::kBlockSamples), r = sched->cps();
    cycle = (int32_t)tc::qfloor(c);
    part = (float)(c.n - (int64_t)cycle * c.d) / (float)c.d;
    cps = (float)r.n / (float)r.d;
    return true;
}

const tc::Program* tidalPlayerLive() { return gStarted ? live : nullptr; }

int tidalPlayerTakeLit(tc::LitRecord* out, int cap, int64_t& nowSample) {
    if (!gStarted) return 0;
    nowSample = (int64_t)sched->block() * tc::kBlockSamples;
    return sched->takeLit(out, cap);
}

void tidalPlayerSilence(int slot) {
    if (!gStarted) return;
    sched->silence(slot);
    if (gFollow.held()) sched->switchNow(slot, 0);
}
void tidalPlayerMute(int slot, bool on) {
    if (gStarted) sched->setMuted(slot, on);
}
void tidalPlayerUnmuteAll() {
    if (gStarted) sched->unmuteAll();
}

bool tidalPlayerReload() {
    if (!gStarted) return false;
    const char* text = nullptr;
    int len = 0;
    if (!tidalPlayerReadFile(text, len, gMessage, sizeof gMessage)) return false;

    tc::Error e, ce;
    edit->clear();
    if (!tc::parseFile(*edit, fileText, len, e)) {
        int line, col;
        tc::errorLineCol(fileText, e.pos, line, col);
        snprintf(gMessage, sizeof gMessage, "line %d: %s", line, e.msg);
        return false;
    }
    if (!tc::checkProgram(*edit, ce)) {
        snprintf(gMessage, sizeof gMessage, "%s", ce.msg);
        return false;
    }
    if (edit->cpsExpr) {
        tc::Event* buf = reinterpret_cast<tc::Event*>(bufRaw);
        tc::Error qe;
        int q = tc::queryPattern(*edit, edit->cpsExpr, tc::Arc{tc::Q{0, 1}, tc::Q{1, 1}}, buf, kQueryCap, qe);
        if (q > 0 && buf[0].v.t == tc::VT::Num) {
            const tc::Val& v = buf[0].v;
            sched->setCps(v.exact ? v.q : tc::qmake(llroundf(v.fl * 100000.0f), 100000));
        }
    }
    const bool wasPlaying = tidalPlayerAnyPlaying();
    for (int i = 0; i < tc::kSlots; i++) {
        gSlotError[i][0] = 0;
        if (edit->block[i]) {
            tc::Error te;
            if (!tc::trackerCheck(*edit, i, te)) {  // Tracker mode: keeps what played before
                snprintf(gSlotError[i], sizeof gSlotError[i], "%s", te.msg);
                continue;
            }
            tc::Error err;
            if (!sched->evaluate(*edit, i, err)) snprintf(gSlotError[i], sizeof gSlotError[i], "%s", err.msg);
        } else if (sched->playing(i)) {
            sched->silence(i);
        }
    }
    setTempoFromCps();
    armClockIfStarting(wasPlaying);
    return true;
}

void tidalPlayerHush() {
    if (!gStarted) return;
    sched->hush();
    gFollow.release();
    gClockArmed = false;
    if (gClockRunning) {
        gClockRunning = false;
        sendMidiStop();
    }
}

bool tidalPlayerStarted() { return gStarted; }
bool tidalPlayerAnyPlaying() {
    if (!gStarted) return false;
    for (int i = 0; i < tc::kSlots; i++)
        if (sched->playing(i)) return true;
    return false;
}
const char* tidalPlayerMessage() { return gMessage; }
void tidalPlayerSetIdentities(const tc::IdentitySet* ids) { mapper.setIdentities(ids); }

bool tidalPlayerSlotPlaying(int slot) { return gStarted && sched->playing(slot); }
const char* tidalPlayerSlotError(int slot) {
    if (!gStarted) return nullptr;
    if (gSlotError[slot][0]) return gSlotError[slot];
    const tc::Error* e = sched->error(slot);
    return e ? e->msg : nullptr;
}
const char* tidalPlayerSlotWarning(int slot, char* buf, int len) {
    if (!gStarted) return nullptr;
    const tc::MapWarnings& w = mapper.warnings(slot);
    if (w.noSecondChannel && !w.unknownName)
        snprintf(buf, len, "n2 needs a two-channel device (channel A B in its file)");
    else if (w.unknownDrum && !w.unknownName)
        snprintf(buf, len, "no drum sound '%s' on this block's device (s)", w.lastUnknown);
    else if (w.unknownName)
        snprintf(buf, len, slot >= tc::kSampleSlots ? "no MIDI identity named '%s'" : "no instrument named '%s'",
                 w.lastUnknown);
    else if (w.noSound) snprintf(buf, len, "events without s / sound");
    else if (w.droppedMods) snprintf(buf, len, "too many controls on one note");
    else if (w.filterClash) snprintf(buf, len, "more than one filter on a note");
    else return nullptr;
    return buf;
}
float tidalPlayerCps() {
    if (!gStarted) return 0;
    const tc::Q c = sched->cps();
    return (float)c.n / (float)c.d;
}
int tidalPlayerAudioLoad() { return voice.loadPercent(); }

// Seconds of music the scheduler has queued beyond now (the least over the
// playing slots; large when nothing plays): background work (sample
// folders) backs off while it is short, so the scheduler keeps the main loop.
float tidalPlayerAheadSeconds() {
    if (!gStarted || !sched) return 1e9f;
    const int64_t now = (int64_t)sched->block() * tc::kBlockSamples;
    float best = 1e9f;
    for (int s = 0; s < tc::kSlots; s++) {
        if (!sched->playing(s)) continue;
        const float sec = (float)(sched->sampleAt(sched->horizon(s)) - now) / kSampleRate;
        if (sec < best) best = sec;
    }
    return best;
}
int tidalPlayerSounding() {
    int n = 0;
    for (int t = 0; t < DeviceVoice::kTracks; t++)
        for (int k = 0; k < DeviceVoice::kPlayers; k++) n += instrumentPlayer[t].tidalPlaying((uint8_t)k);
    return n;
}
int tidalPlayerCap() { return voice.effectiveCap(); }

void tidalPlayerMirror(tc::Mirror& m, const uint16_t* toEd, bool start, bool clock) {
    if (!gStarted) return;
    if (start) sched->feedFrom();
    m.feed(*sched, toEd);
    if (!clock) return;
    tc::MirrorClock c{};
    c.block = sched->block();
    tidalPlayerClock(c.cycle, c.part, c.cps);
    c.load = (uint8_t)tidalPlayerAudioLoad();
    c.voices = (uint8_t)tidalPlayerSounding();
    c.cap = (uint8_t)tidalPlayerCap();
    m.clock(c);
}

void tidalPlayerSounds(void (*fn)(void* ctx, const tc::Program& p, uint16_t node), void* ctx) {
    if (!gStarted) return;
    for (int s = 0; s < tc::kSampleSlots; s++) {
        uint16_t now, next;
        sched->playingRoots(s, now, next);
        if (now) tc::forEachSound(*live, now, fn, ctx);
        if (next) tc::forEachSound(*live, next, fn, ctx);
    }
}
void tidalPlayerRenameSound(const char* from, const char* to) {
    if (!gStarted) return;
    struct Names {
        const char* from;
        int to;
    } n{from, live->intern(to, (int)strlen(to))};
    if (n.to < 0) return;  // no room for the name: the block goes quiet until it is evaluated again
    tidalPlayerSounds([](void* ctx, const tc::Program& p, uint16_t node) {
        const Names& n = *static_cast<Names*>(ctx);
        if (!strcasecmp(p.str((int)p.at(node).a), n.from)) live->at(node).a = (uint32_t)n.to;
    }, &n);
}
tc::Program* tidalPlayerSpare() { return edit; }
bool tidalPlayerNextStart(int slot, uint32_t& inUs) {
    uint32_t block = 0;
    if (!gStarted || !sched->nextStart((uint8_t)slot, block)) return false;
    const int32_t d = (int32_t)(block - sched->block());
    inUs = d > 0 ? (uint32_t)d * 2902u : 0;
    return true;
}
static void refill() {
    // an instrument was loaded or unloaded: `s` names find their slots again
    static uint32_t seen = 0;
    if (banks::version() != seen) {
        seen = banks::version();
        mapper.instrumentsChanged();
    }
    // (the clock is read between the queries: the streams go on there)
    sched->update([] { return engine.updateSdStream(), clockUs(); }, kUpdateBudgetUs);
}
void tidalPlayerRefill() {
    if (gStarted) refill();
}

void tidalPlayerUpdate(Platform* platform) {
    gPlatform = platform;
    const uint32_t ms = platform->getTimer()->millis();
    if (!gStarted) {
        // wait for the project's instruments (loading takes a while): some
        // loaded and the file manager done, or the latest start time
        const bool loaded = banks::activeCount(-1) && newFileManager.getCurrentOperation() == fmNoOperation;
        if (ms < kStartMs || (ms < kStartLatestMs && !loaded)) return;
        start();
        return;
    }
    // the heap's end (it can still grow; on the Mini the stack's own region)
    // + room for the interrupts and for what the evaluator puts on top
    // between two checks
#ifndef PLATFORM_IMX
    tc::engineSetStackFloor((uintptr_t)__brkval + 4096);
#else
    tc::engineSetStackFloor((uintptr_t)_vStackBase + 4096);
#endif
    followClock();
    refill();
    if (ms - gLastSnapMs >= 20) {  // the MIDI clock's view of the cycle clock (soft double: not every pass)
        gLastSnapMs = ms;
        publishSnap();
    }
    if (ms - gLastSigCheckMs > 1000) {  // another project / instrument loaded: drop the name cache
        gLastSigCheckMs = ms;
        const uint32_t sig = instrumentSignature();
        if (sig != gInstrumentSig) {
            gInstrumentSig = sig;
            banks::changed();
        }
    }
}

void tidalPlayerTick() {
    if (!gStarted) return;
    voice.blockLoad(Profiler::getInstance()->lastAudioUs());
    const ClockSnap& s = gSnap[gSnapIdx];
    int n = gFollow.step(s.base, pulseAt(s, (int64_t)sched->block() * tc::kBlockSamples),
                         s.pulsesPerSample * tc::kBlockSamples,
                         (float)(mtConfig.midi.slaveClockComp - kExternalClockCompDefaultVal),
                         mtConfig.midi.clkIn != clockIn_Internal, mtConfig.midi.transportIn != clockIn_Internal);
    if (gFollow.takeCut()) {
        sched->quiet(voice);
        gClockArmed = false;
        if (gClockRunning) gClockRunning = false, sendMidiStop();
    }
    if (!n) return;
    while (n--) sched->tick(voice);

    // MIDI clock out
    if (!gClockArmed && !gClockRunning) return;
    const int64_t b0 = (int64_t)(sched->block() - 1) * tc::kBlockSamples;  // the block tick() just played
    const float p1 = pulseAt(s, b0 + tc::kBlockSamples);
    if (gClockArmed) {
        if (p1 < (float)(gStartPulse - s.base)) return;
        gClockArmed = false;
        gClockRunning = true;
        gLastPulse = gStartPulse - 1;
        sendMidiStart();
    }
    const int32_t last = s.base + (int32_t)floorf(p1);
    if (last - gLastPulse > 8) gLastPulse = last - 1;  // a jump (cps change, stall): don't burst
    while (gLastPulse < last) {
        gLastPulse++;
        const float atSample = (float)(s.s0 - b0) + ((float)(gLastPulse - s.base) - s.pulse0) / s.pulsesPerSample;
        const float us = atSample < 0 ? 0 : atSample / kSampleRate * 1e6f;
        midiSetClockSubBlockOffsetUs((uint32_t)us);
        sendMidiClock();
    }
}
#endif
