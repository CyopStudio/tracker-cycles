#include "polix_store.h"

#include <stdio.h>
#include <string.h>

#include "../engine/polix_pitch.h"
#include "../engine/polix_scale.h"

namespace polix
{

namespace
{

template<typename E>
void clampEnum(E& e, int count)
{
    if (static_cast<int>(e) >= count)
        e = static_cast<E>(0);
}

template<typename T>
void clampNum(T& v, int lo, int hi)
{
    if (v < lo)
        v = static_cast<T>(lo);
    if (v > hi)
        v = static_cast<T>(hi);
}

size_t encode(FileKind kind, const void* payload, size_t size, uint8_t* out)
{
    FileHeader h;
    memcpy(h.magic, "PLX", 4);
    h.kind = static_cast<uint8_t>(kind);
    h.version = kFormatVersion;
    h.size = static_cast<uint16_t>(size);
    h.checksum = checksum(payload, size);
    memcpy(out, &h, sizeof h);
    memcpy(out + sizeof h, payload, size);
    return sizeof h + size;
}

// Valid header of the right kind, version and size, and the checksum matches.
const uint8_t* payloadOf(const uint8_t* in, size_t len, FileKind kind, size_t size)
{
    if (!in || len < sizeof(FileHeader) + size)
        return nullptr;
    FileHeader h;
    memcpy(&h, in, sizeof h);
    if (memcmp(h.magic, "PLX", 4) != 0 || h.kind != static_cast<uint8_t>(kind) || h.version != kFormatVersion ||
        h.size != size)
        return nullptr;
    const uint8_t* p = in + sizeof h;
    return checksum(p, size) == h.checksum ? p : nullptr;
}

void sanitizeLane(ModLaneData& l)
{
    clampEnum(l.dest, static_cast<int>(Dest::Count));
    clampEnum(l.order, static_cast<int>(Order::Count));
    clampEnum(l.direction, 2);
    clampEnum(l.cvType, 3);
    clampNum(l.stages, 1, kStages);
    clampNum(l.offset, 0, kStages - 1);
    clampNum(l.pulses, 0, 64);
    clampNum(l.clockDiv, 1, 64);
    for (int16_t& mv : l.millivolts)
        clampNum(mv, -5000, 5000);
}

void sanitizeTrack(TrackData& t)
{
    clampEnum(t.order, static_cast<int>(Order::Count));
    clampEnum(t.direction, 2);
    clampNum(t.stages, 1, kStages);
    clampNum(t.offset, 0, kStages - 1);
    clampNum(t.pulses, 0, 64);
    clampNum(t.clockDiv, 1, 64);
    clampNum(t.pulseDiv, 1, 8);
    clampNum(t.swing, 50, 78);
    clampNum(t.slideAmount, 0, 100);
    clampEnum(t.slideType, 3);
    clampNum(t.gateLength, 1, 100);
    clampNum(t.gateScale, 0, 100);
    clampNum(t.transpose, -60, 60);
    clampNum(t.sliderOctaves, 1, 4);
    clampNum(t.pulseCountOverride, 0, kMaxPulseCount);
    clampEnum(t.gateTypeSource, 7);
    clampEnum(t.ratchetMode, 3);
    clampEnum(t.velocity, 4);
    clampNum(t.accum.positive, 1, 28);
    clampNum(t.accum.negative, 1, 28);
    clampEnum(t.accum.order, 4);
    clampEnum(t.accum.polarity, 2);
    clampEnum(t.accumMode, 2);
    clampEnum(t.accumReset, 3);
    clampEnum(t.cvType, 3);
    for (StageData& s : t.stage)
    {
        clampNum(s.pitchOverride, -1, 60);
        clampNum(s.gateOverride, -1, 100);
        clampNum(s.ratchets, 1, kMaxRatchets);
        clampNum(s.probability, 0, 100);
        clampEnum(s.probTarget, 2);
        clampNum(s.accumAmount, -28, 28);
        clampEnum(s.accumTrigger, 3);
        clampNum(s.cvMillivolts, -5000, 5000);
        clampEnum(s.cvRamp, 3);
        clampNum(s.velocity, 0, 127);
    }
}

} // namespace

uint32_t checksum(const void* data, size_t len)
{
    const uint8_t* b = static_cast<const uint8_t*>(data);
    uint32_t h = 2166136261u; // FNV-1a
    for (size_t i = 0; i < len; i++)
    {
        h ^= b[i];
        h *= 16777619u;
    }
    return h;
}

void sanitize(Preset& p)
{
    for (int s = 0; s < kStages; s++)
    {
        clampNum(p.panel.slider[s], 0, kSliderMax);
        clampNum(p.panel.pulseCount[s], 1, kMaxPulseCount);
        clampEnum(p.panel.gateType[s], 4);
    }
    for (TrackData& t : p.track)
        sanitizeTrack(t);
    for (ModLaneData& l : p.lane)
        sanitizeLane(l);
    clampNum(p.scaleIndex, 0, kTotalScales - 1);
    clampNum(p.root, 0, 11);
    clampNum(p.totalPulses, 0, 1024);
    for (CtrlData& c : p.ctrl)
    {
        clampEnum(c.param, static_cast<int>(CtrlParam::Count));
        clampNum(c.value, 0, 127);
    }
    for (AuxData& a : p.aux)
    {
        clampEnum(a.dest, static_cast<int>(Dest::Count));
        clampNum(a.amount, -100, 100);
    }
    for (OutData& o : p.out)
    {
        clampEnum(o.type, static_cast<int>(OutType::Count));
        clampNum(o.source, 0, kModLanes - 1);
    }
    clampNum(p.loopy.pulses, 0, 64);
}

void sanitize(GlobalSettings& g)
{
    clampNum(g.bottomPitch, -1, 11);
    for (UserScale& u : g.userScale)
    {
        u.mask &= 0x0FFF;
        if (u.mask == 0)
            u.mask = 0x0FFF;
        clampNum(u.root, 0, 11);
    }
    clampNum(g.lockedUserScale, -1, 99);
    clampNum(g.loadDelay, 0, 2);
    clampNum(g.queuePulses, 0, 4096);
}

size_t encodePreset(const Preset& p, uint8_t* out)
{
    return encode(FileKind::Preset, &p, sizeof p, out);
}

size_t encodeLive(const LiveState& s, uint8_t* out)
{
    return encode(FileKind::Live, &s, sizeof s, out);
}

bool decodePreset(const uint8_t* in, size_t len, Preset& out)
{
    const uint8_t* p = payloadOf(in, len, FileKind::Preset, sizeof(Preset));
    if (!p)
        return false;
    memcpy(&out, p, sizeof out);
    sanitize(out);
    return true;
}

bool decodeLive(const uint8_t* in, size_t len, LiveState& out)
{
    const uint8_t* p = payloadOf(in, len, FileKind::Live, sizeof(LiveState));
    if (!p)
        return false;
    memcpy(&out, p, sizeof out);
    sanitize(out.preset);
    sanitize(out.settings);
    clampNum(out.slot, -1, kPresetCount - 1);
    return true;
}

void presetFileName(int slot, char* out, size_t cap)
{
    if (slot < 0 || slot >= kPresetCount)
        slot = 0;
    snprintf(out, cap, "P%d%d.plx", slot / kPresetSlots + 1, slot % kPresetSlots + 1);
}

size_t encodeChain(const Chain& c, uint8_t* out)
{
    return encode(FileKind::Chain, &c, sizeof c, out);
}

bool decodeChain(const uint8_t* in, size_t len, Chain& out)
{
    const uint8_t* p = payloadOf(in, len, FileKind::Chain, sizeof(Chain));
    if (!p)
        return false;
    memcpy(&out, p, sizeof out);
    sanitize(out);
    return true;
}

void sanitize(Chain& c)
{
    clampNum(c.length, 0, kChainLinks);
    for (ChainLink& l : c.link)
    {
        clampNum(l.preset, -1, kPresetCount - 1);
        clampNum(l.repeats, 1, 64);
        l.mutes &= 0x7;
    }
}

void chainFileName(int slot, char* out, size_t cap)
{
    snprintf(out, cap, "C%d.plx", (slot < 0 || slot >= kChainSlots ? 0 : slot) + 1);
}

bool chainInsert(Chain& c, int at, const ChainLink& l)
{
    if (c.length >= kChainLinks)
        return false;
    if (at < 0)
        at = 0;
    if (at > c.length)
        at = c.length;
    for (int i = c.length; i > at; i--)
        c.link[i] = c.link[i - 1];
    c.link[at] = l;
    c.length++;
    return true;
}

void chainDelete(Chain& c, int at)
{
    if (at < 0 || at >= c.length)
        return;
    for (int i = at; i + 1 < c.length; i++)
        c.link[i] = c.link[i + 1];
    c.length--;
    c.link[c.length] = ChainLink{};
}

int chainTap(Chain& c, int sel, int preset, bool again)
{
    if (preset < 0 || preset >= kPresetCount)
        return sel;
    if (sel >= 0 && sel < c.length)
    {
        c.link[sel].preset = static_cast<int8_t>(preset);
        return sel;
    }
    if (again && c.length > 0 && c.link[c.length - 1].preset == preset)
    {
        if (c.link[c.length - 1].repeats < 64)
            c.link[c.length - 1].repeats++;
        return c.length;
    }
    ChainLink l;
    l.preset = static_cast<int8_t>(preset);
    // a new link keeps the previous link's mutes (Quick Chain sets mutes before the preset)
    if (c.length > 0)
        l.mutes = c.link[c.length - 1].mutes;
    chainInsert(c, c.length, l);
    return c.length;
}

uint32_t chainLinkPulses(const ChainLink& l, uint16_t presetTotalPulses, uint16_t queuePulses)
{
    const uint32_t unit = presetTotalPulses ? presetTotalPulses : queuePulses;
    return unit * (l.repeats < 1 ? 1u : l.repeats);
}

int chainNext(const Chain& c, int i)
{
    for (int k = 1; k <= c.length; k++)
    {
        const int j = ((i < 0 ? -1 : i) + k) % c.length;
        if (c.link[j].preset >= 0)
            return j;
    }
    return -1;
}

bool loadDue(LoadDelay delay, uint16_t queuePulses, uint16_t totalPulses, uint32_t pulsesSinceReset,
             bool manualReset, bool running)
{
    if (!running || delay == LoadDelay::Instant)
        return true;
    if (delay == LoadDelay::TotalPulses && totalPulses > 0)
        return pulsesSinceReset == 0 || pulsesSinceReset >= totalPulses || manualReset;
    // Queue Pulses (also Total Pulses with "--")
    if (queuePulses == 0)
        return manualReset;
    return manualReset || pulsesSinceReset % queuePulses == 0;
}

} // namespace polix
