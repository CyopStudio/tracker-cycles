// tracker-polix: presets and live-state autosave on the SD card (Phase 7, plan D9).
//
// SD I/O runs only on the main loop (polixUpdate). A preset load is read into a pending buffer
// there; the audio tick swaps it in on a pulse boundary when its LOAD DELAY says so
// (polixStorageAudio), then resets the sequence. Handshake: the main loop fills the buffer only
// while s_pendState is idle and then sets it ready; only the audio tick sets it idle again.
//
// Files (in /System/Polix): Presets/P<bank><slot>.plx (64 slots), live0.plx / live1.plx (the
// live state, written alternately with a sequence number: the newest valid one wins at boot),
// chain.plx (the working chain), Chains/C<n>.plx (8 saved chains).
//
// Chains: the main loop prefetches the next link's preset into the pending buffer, tagged with
// its link (s_pendChain = link + 1); the audio tick counts the link's pulses and swaps it in
// when the link has played Total Pulses x repeats. Stop / Reset / enabling restart at link 1.
#include "polix_host.h"

#include <new>
#include <stdio.h>
#include <string.h>
#include <string>

#include "Platform.h"
#include "SdPaths.h"
#include "TrackerImpl.h"
#include "mtConfig.h"
#include "mtStructs.h"

#include "../engine/polix_engine.h"
#include "../store/polix_store.h"

using namespace polix;

namespace
{

// Raw zero-initialized storage (no .data on the MK66; constructed in polixStorageInit()).
alignas(Preset) uint8_t s_pendBytes[sizeof(Preset)];
alignas(LiveState) uint8_t s_liveBytes[sizeof(LiveState)];
alignas(4) uint8_t s_fileBuf[kLiveFileSize];
static_assert(kLiveFileSize >= kPresetFileSize && kLiveFileSize >= kChainFileSize, "file buffer fits every file kind");
#define s_pending (*reinterpret_cast<Preset*>(s_pendBytes))
#define s_live (*reinterpret_cast<LiveState*>(s_liveBytes))

volatile uint8_t s_pendState;   // 0 idle, 1 ready (pending preset waiting for its pulse)
volatile uint8_t s_cancel;      // main loop asks the audio tick to drop the pending load
volatile uint8_t s_manualReset; // RESET pressed since the last pulse
volatile uint8_t s_pcRequest;   // MIDI Program Change: program + 1, 0 none
alignas(Chain) uint8_t s_chainBytes[sizeof(Chain)];
#define s_chain (*reinterpret_cast<Chain*>(s_chainBytes))
volatile uint8_t s_chainOn;
volatile uint8_t s_chainRestart; // Reset pressed while chaining: back to link 1
volatile int8_t s_chainLink;     // playing link (audio), -1 none / restart
volatile uint32_t s_chainPulses; // pulses played in the link (audio)
volatile uint32_t s_chainLen;    // pulses the link plays for, 0 = holds
volatile uint8_t s_pendChain;    // pending preset is chain link (value - 1); 0 = a normal load
uint8_t s_chainUsed;
int8_t s_chainSlot;
bool s_wasRunning;
uint32_t s_chainSum;
int8_t s_pendSlot;
int8_t s_wantSlot;   // slot to read next (main loop), -1 none
int8_t s_current;    // slot of the preset in use, -1 none
uint64_t s_used;     // bit per slot: file exists
uint8_t s_scanPos;   // occupancy scan progress (0..64)
bool s_ready;        // SD scanned and live state loaded
bool s_bootDone;
uint32_t s_mountGen;
uint32_t s_liveSeq;
uint32_t s_savedSum, s_seenSum, s_changedAt, s_lastCheck;
bool s_initDone;

FileSystem* fs()
{
    return TrackerImpl::getInstance()->getPlatform()->getFileSystem();
}

uint32_t nowMs()
{
    return TrackerImpl::getInstance()->getPlatform()->getTimer()->millis();
}

std::string polixDir()
{
    return std::string(SdPaths::systemRoot(fs())) + "/Polix";
}

std::string presetPath(int slot)
{
    char n[12];
    presetFileName(slot, n, sizeof n);
    return polixDir() + "/Presets/" + n;
}

std::string chainPath(int slot)
{
    char n[12];
    chainFileName(slot, n, sizeof n);
    return polixDir() + "/Chains/" + n;
}

std::string workChainPath()
{
    return polixDir() + "/chain.plx";
}

std::string livePath(int i)
{
    return polixDir() + (i ? "/live1.plx" : "/live0.plx");
}

size_t readFile(const std::string& path, uint8_t* buf, size_t cap)
{
    FileSystem* f = fs();
    auto [ok, h] = f->openFile(path.c_str(), FileSystem::kRead);
    if (!ok)
        return 0;
    const int32_t n = f->readFile(buf, cap, h);
    f->closeFile(h);
    return n > 0 ? static_cast<size_t>(n) : 0;
}

bool writeFile(const std::string& path, const uint8_t* data, size_t len)
{
    FileSystem* f = fs();
    auto [ok, h] = f->openFile(path.c_str(), FileSystem::kWriteCreateNew);
    if (!ok)
        return false;
    const int32_t n = f->writeFile(data, len, h);
    f->closeFile(h);
    return n == static_cast<int32_t>(len);
}

// Write via a temp file so a half-written preset never replaces a good one.
bool writeSafely(const std::string& path, const uint8_t* data, size_t len)
{
    const std::string tmp = path + ".tmp";
    if (!writeFile(tmp, data, len))
        return false;
    FileSystem* f = fs();
    if (f->exists(path.c_str()))
        f->remove(path.c_str());
    return f->rename(tmp.c_str(), path.c_str());
}

uint32_t stateSum()
{
    return checksum(&polixPreset(), sizeof(Preset)) ^ (checksum(&polixSettings(), sizeof(GlobalSettings)) * 31u) ^
           (checksum(&s_chain, sizeof(Chain)) * 7u) ^ static_cast<uint32_t>(s_current + 1);
}

void bootLoad()
{
    // Newest valid live file wins (written alternately, so one survives a cut-off write).
    int best = -1;
    uint32_t bestSeq = 0;
    for (int i = 0; i < 2; i++)
    {
        const size_t n = readFile(livePath(i), s_fileBuf, sizeof s_fileBuf);
        if (n && decodeLive(s_fileBuf, n, s_live) && (best < 0 || s_live.sequence > bestSeq))
        {
            best = i;
            bestSeq = s_live.sequence;
        }
    }
    if (best >= 0)
    {
        const size_t n = readFile(livePath(best), s_fileBuf, sizeof s_fileBuf);
        if (n && decodeLive(s_fileBuf, n, s_live))
        {
            // At boot the transport is stopped: the audio tick doesn't step the engine.
            memcpy(&polixPreset(), &s_live.preset, sizeof(Preset));
            memcpy(&polixSettings(), &s_live.settings, sizeof(GlobalSettings));
            s_current = s_live.slot;
            s_liveSeq = s_live.sequence;
        }
    }
    const size_t n = readFile(workChainPath(), s_fileBuf, sizeof s_fileBuf);
    if (n)
        decodeChain(s_fileBuf, n, s_chain);
    s_chainSum = checksum(&s_chain, sizeof(Chain));
    s_savedSum = s_seenSum = stateSum();
}

void autosave()
{
    const uint32_t now = nowMs();
    if (now - s_lastCheck < 500)
        return;
    s_lastCheck = now;
    const uint32_t sum = stateSum();
    if (sum == s_savedSum)
        return;
    if (sum != s_seenSum)
    {
        s_seenSum = sum; // still changing: wait until it has been stable for 3 s
        s_changedAt = now;
        return;
    }
    if (now - s_changedAt < 3000)
        return;
    memcpy(&s_live.preset, &polixPreset(), sizeof(Preset));
    memcpy(&s_live.settings, &polixSettings(), sizeof(GlobalSettings));
    s_live.slot = s_current;
    s_live.sequence = ++s_liveSeq;
    SdPaths::ensureDir(fs(), polixDir());
    const size_t n = encodeLive(s_live, s_fileBuf);
    if (writeFile(livePath(static_cast<int>(s_liveSeq & 1u)), s_fileBuf, n))
        s_savedSum = sum;
    const uint32_t cs = checksum(&s_chain, sizeof(Chain));
    if (cs != s_chainSum && writeFile(workChainPath(), s_fileBuf, encodeChain(s_chain, s_fileBuf)))
        s_chainSum = cs;
}

// Chain: read the next link's preset ahead of time.
void prefetchChain()
{
    if (!s_chainOn || s_pendState != 0 || s_cancel || s_wantSlot >= 0 || s_chainRestart)
        return;
    int link = s_chainLink;
    for (int tries = 0; tries < s_chain.length; tries++)
    {
        link = chainNext(s_chain, link);
        if (link < 0)
            return;
        const int slot = s_chain.link[link].preset;
        const size_t n = readFile(presetPath(slot), s_fileBuf, sizeof s_fileBuf);
        if (n && decodePreset(s_fileBuf, n, s_pending))
        {
            s_pendSlot = static_cast<int8_t>(slot);
            s_pendChain = static_cast<uint8_t>(link + 1);
            s_pendState = 1;
            return;
        }
        // missing / unreadable preset: skip that link
    }
}

void applyPending()
{
    memcpy(&polixPreset(), &s_pending, sizeof(Preset));
    s_current = s_pendSlot;
    if (s_pendChain)
    {
        const ChainLink& l = s_chain.link[s_pendChain - 1];
        Preset& p = polixPreset();
        p.track[0].muted = (l.mutes & 1u) != 0;
        p.track[1].muted = (l.mutes & 2u) != 0;
        for (ModLaneData& lane : p.lane)
            lane.muted = (l.mutes & 4u) != 0;
        s_chainLink = static_cast<int8_t>(s_pendChain - 1);
        s_chainPulses = 0;
        s_chainLen = chainLinkPulses(l, p.totalPulses, polixSettings().queuePulses);
    }
    s_pendChain = 0;
    s_pendState = 0;
    s_manualReset = 0;
    polixResetForLoad(); // "the preset loads, resetting the sequence" (p.109)
}

void readWanted()
{
    if (s_wantSlot < 0 || s_pendState != 0 || s_cancel)
        return;
    const int slot = s_wantSlot;
    s_wantSlot = -1;
    const size_t n = readFile(presetPath(slot), s_fileBuf, sizeof s_fileBuf);
    if (!n || !decodePreset(s_fileBuf, n, s_pending))
        return; // unreadable: nothing happens (the slot stays lit; save over it to fix it)
    s_pendSlot = static_cast<int8_t>(slot);
    s_pendState = 1;
}

} // namespace

void polixStorageInit()
{
    if (s_initDone)
        return;
    new (s_pendBytes) Preset();
    new (s_liveBytes) LiveState();
    new (s_chainBytes) Chain();
    s_pendSlot = s_wantSlot = s_current = s_chainSlot = -1;
    s_chainLink = -1;
    s_initDone = true;
}

void polixUpdate()
{
    if (!s_initDone)
        return;
    FileSystem* f = fs();
    if (!f || !f->isSdCardInserted())
        return;
    const uint32_t gen = SdPaths::mountGeneration();
    if (gen != s_mountGen) // card (re)mounted: rescan the slots
    {
        s_mountGen = gen;
        s_scanPos = 0;
        s_used = 0;
        s_ready = false;
    }
    if (!s_bootDone)
    {
        s_bootDone = true;
        bootLoad();
    }
    if (s_scanPos < kPresetCount) // a few slots per pass keeps the main loop responsive
    {
        for (int i = 0; i < 8 && s_scanPos < kPresetCount; i++, s_scanPos++)
            if (f->exists(presetPath(s_scanPos).c_str()))
                s_used |= 1ull << s_scanPos;
        if (s_scanPos >= kPresetCount)
        {
            s_chainUsed = 0;
            for (int c = 0; c < kChainSlots; c++)
                if (f->exists(chainPath(c).c_str()))
                    s_chainUsed |= static_cast<uint8_t>(1u << c);
            s_ready = true;
        }
        return;
    }
    const uint8_t pc = s_pcRequest;
    if (pc)
    {
        s_pcRequest = 0;
        polixPresetLoad(pc - 1);
    }
    readWanted();
    prefetchChain();
    autosave();
}

// Audio tick: `boundary` = a pulse is about to play (or false once per block).
void polixStorageAudio(bool boundary)
{
    if (s_cancel)
    {
        s_pendState = 0;
        s_pendChain = 0;
        s_cancel = 0;
    }
    const Engine& e = polixEngine();
    const bool running = e.isRunning();

    // Chain restarts at link 1: on stop, on Reset, when disabled (drops a prefetched link).
    const bool stopped = s_wasRunning && !running;
    s_wasRunning = running;
    if (!s_chainOn || s_chainRestart || stopped)
    {
        if (s_pendState == 1 && s_pendChain)
        {
            s_pendState = 0;
            s_pendChain = 0;
        }
        s_chainLink = -1;
        s_chainRestart = 0;
    }
    if (s_chainOn)
    {
        if (s_pendState == 1 && s_pendChain)
        {
            // the first link loads at once (next pulse when running); the others when the
            // playing link has played its pulses
            const bool due = s_chainLink < 0 ? (!running || boundary)
                                             : (boundary && s_chainLen > 0 && s_chainPulses >= s_chainLen);
            if (due)
                applyPending();
        }
        if (boundary && running && s_chainLink >= 0)
            s_chainPulses = s_chainPulses + 1;
        if (boundary)
            s_manualReset = 0;
        return;
    }

    if (s_pendState != 1 || (running && !boundary))
    {
        if (boundary)
            s_manualReset = 0;
        return;
    }
    const GlobalSettings& g = polixSettings();
    if (!loadDue(static_cast<LoadDelay>(g.loadDelay), g.queuePulses, polixPreset().totalPulses, e.pulseCount(),
                 s_manualReset != 0, running))
    {
        if (boundary)
            s_manualReset = 0;
        return;
    }
    applyPending();
}

void polixStorageManualReset()
{
    s_manualReset = 1;
    if (s_chainOn)
        s_chainRestart = 1;
}

void polixProgramChange(uint8_t channel, uint8_t program)
{
    if (mtConfig.polix.pcChannel != 0 && channel == mtConfig.polix.pcChannel && program < kPresetCount)
        s_pcRequest = static_cast<uint8_t>(program + 1);
}

bool polixStorageReady()
{
    return s_ready;
}

uint64_t polixPresetsUsed()
{
    return s_used;
}

int polixPresetCurrent()
{
    return s_current;
}

int polixPresetQueued()
{
    if (s_cancel)
        return s_wantSlot;
    return s_pendState == 1 ? s_pendSlot : s_wantSlot;
}

void polixPresetLoad(int slot)
{
    if (slot < 0 || slot >= kPresetCount || !s_ready || s_chainOn)
        return; // presets are read-only while a chain plays (p.176)
    const bool used = (s_used >> slot) & 1u;
    if (polixPresetQueued() >= 0 && (slot == polixPresetQueued() || !used))
    {
        s_cancel = 1; // the same (or an empty) slot cancels a queued load (p.110)
        s_wantSlot = -1;
        return;
    }
    if (!used)
        return;
    if (s_pendState == 1)
        s_cancel = 1; // replace the queued one
    s_wantSlot = static_cast<int8_t>(slot);
}

bool polixPresetSave(int slot)
{
    if (slot < 0 || slot >= kPresetCount || !s_ready || polixPresetQueued() >= 0 || s_chainOn)
        return false; // not while a load is queued (p.112) or a chain plays (p.176)
    SdPaths::ensureDir(fs(), polixDir() + "/Presets");
    const size_t n = encodePreset(polixPreset(), s_fileBuf);
    if (!writeSafely(presetPath(slot), s_fileBuf, n))
        return false;
    s_used |= 1ull << slot;
    s_current = static_cast<int8_t>(slot);
    return true;
}

bool polixPresetClear(int slot)
{
    if (slot < 0 || slot >= kPresetCount || !s_ready || s_chainOn)
        return false;
    fs()->remove(presetPath(slot).c_str());
    s_used &= ~(1ull << slot);
    if (s_current == slot)
        s_current = -1;
    return true;
}

polix::Chain& polixChain()
{
    return s_chain;
}

bool polixChainEnabled()
{
    return s_chainOn != 0;
}

void polixChainEnable(bool on)
{
    if (on && (polixPresetQueued() >= 0))
    {
        s_cancel = 1; // a queued normal load gives way to the chain
        s_wantSlot = -1;
    }
    s_chainOn = on ? 1 : 0;
}

int polixChainLink()
{
    return s_chainOn ? s_chainLink : -1;
}

uint8_t polixChainsUsed()
{
    return s_chainUsed;
}

int polixChainSlot()
{
    return s_chainSlot;
}

bool polixChainSave(int slot)
{
    if (slot < 0 || slot >= kChainSlots || !s_ready)
        return false;
    SdPaths::ensureDir(fs(), polixDir() + "/Chains");
    if (!writeSafely(chainPath(slot), s_fileBuf, encodeChain(s_chain, s_fileBuf)))
        return false;
    s_chainUsed |= static_cast<uint8_t>(1u << slot);
    s_chainSlot = static_cast<int8_t>(slot);
    return true;
}

bool polixChainLoad(int slot)
{
    if (slot < 0 || slot >= kChainSlots || !s_ready || s_chainOn)
        return false; // edit / load only while disabled (p.177)
    const size_t n = readFile(chainPath(slot), s_fileBuf, sizeof s_fileBuf);
    if (!n || !decodeChain(s_fileBuf, n, s_chain))
        return false;
    s_chainSlot = static_cast<int8_t>(slot);
    return true;
}

bool polixChainClearSlot(int slot)
{
    if (slot < 0 || slot >= kChainSlots || !s_ready)
        return false;
    fs()->remove(chainPath(slot).c_str());
    s_chainUsed &= static_cast<uint8_t>(~(1u << slot));
    if (s_chainSlot == slot)
        s_chainSlot = -1;
    return true;
}
