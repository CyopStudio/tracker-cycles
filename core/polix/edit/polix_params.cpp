#include "polix_params.h"

#include <stdio.h>

#include "../engine/polix_scale.h"
#include "polix_edit.h"
#include "polix_modedit.h"
#include "polix_perform.h"
#include "polix_scaleedit.h"

namespace polix
{

namespace
{

enum P : uint8_t
{
    // Track page
    TOrder,
    TDirection,
    TStages,
    TOffset,
    TPulses,
    TClockDiv,
    TPulseDiv,
    TSwing,
    TSlideAmount,
    TSlideType,
    TGateLength,
    TGateScale,
    TTranspose,
    TSliderOctaves,
    TSliderDir,
    TPulseCount,
    TGateType,
    TGateStretch,
    TRatchets,
    TRestPitch,
    TGlobalReset,
    TVelocity,
    TMute,
    TAccumPos,
    TAccumNeg,
    TAccumMode,
    TAccumOrder,
    TAccumPolarity,
    TAccumReset,
    TCvType,
    // Global page
    GScale,
    GRoot,
    GBottom,
    GTotalPulses,
    GCtrl1Param,
    GCtrl1Assign,
    GCtrl1Value,
    GCtrl2Param,
    GCtrl2Assign,
    GCtrl2Value,
    GAuxXDest,
    GAuxXAssign,
    GAuxXAmount,
    GAuxYDest,
    GAuxYAssign,
    GAuxYAmount,
    GAuxZDest,
    GAuxZAssign,
    GAuxZAmount,
    GOutAType,
    GOutASource,
    GOutBType,
    GOutBSource,
    GLoopyPulses,
    GLoopyTarget,
    // Mod page (track = lane)
    MDest,
    MAssign,
    MOrder,
    MDirection,
    MStages,
    MOffset,
    MPulses,
    MClockDiv,
    MCvType,
    MMute,
    // Presets page
    PLoadDelay,
    PQueuePulses,
    // Scale page
    SScale,
    SRoot,
    SLock,
    PCount
};

constexpr int kTrackFirst = TOrder, kTrackCount = GScale - TOrder;
constexpr int kGlobalFirst = GScale, kGlobalCount = MDest - GScale;
constexpr int kModFirst = MDest, kModCount = PLoadDelay - MDest;
constexpr int kPresetFirst = PLoadDelay, kPresetCount = SScale - PLoadDelay;
constexpr int kScaleFirst = SScale, kScaleCount = PCount - SScale;

struct Desc
{
    const char* group;
    const char* name;
    int16_t min, max;
    int16_t coarse; // detent size with Shift
    int16_t def;
    const char* const* names; // enum labels (index = value - min), or nullptr
};

const char* const kDir[] = { "Forward", "Reverse" };
const char* const kSlide[] = { "Analog", "Tempo", "Acid" };
const char* const kSliderDir[] = { "Normal", "Inverted" };
const char* const kGateSrc[] = { "Switch", "Single", "Sngl+Rst", "Multi", "Multi+Rst", "Hold", "Hold+Rst" };
const char* const kOnOff[] = { "Off", "On" };
const char* const kRatch[] = { "Multiply", "Pulse", "Gated" };
const char* const kRest[] = { "Hold", "Update" };
const char* const kVel[] = { "50", "75", "100", "Track CV" };
const char* const kAccMode[] = { "Stage", "Track" };
const char* const kAccOrder[] = { "Wrap", "Pendulum", "Random", "Hold" };
const char* const kAccPol[] = { "Unipolar", "Bipolar" };
const char* const kAccReset[] = { "Manual", "Auto", "Aux/Mod" };
const char* const kCvType[] = { "Bipolar", "Unipolar", "Gate Toggle" };
const char* const kLoadDelay[] = { "Instant", "Queue pulses", "Total pulses" };
const char* const kLoopTarget[] = { "Current", "TRK 1+2" };
const char* const kNotes[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

const Desc kDesc[PCount] = {
    { "ORDER", "Play order", 0, static_cast<int16_t>(Order::Count) - 1, 1, 0, nullptr },
    { "ORDER", "Direction", 0, 1, 1, 0, kDir },
    { "LEN", "Stages", 1, 8, 1, 8, nullptr },
    { "LEN", "Offset", 0, 7, 1, 0, nullptr },
    { "LEN", "Pulses", 0, 64, 8, 0, nullptr },
    { "DIV", "Clock div", 1, 64, 4, 1, nullptr },
    { "DIV", "Pulse count div", 1, 8, 1, 1, nullptr },
    { "SWING", "Swing", 50, 78, 4, 50, nullptr },
    { "SLIDE", "Slide amount", 0, 100, 10, 0, nullptr },
    { "SLIDE", "Slide type", 0, 2, 1, 0, kSlide },
    { "GATE", "Gate length", 1, 100, 10, 50, nullptr },
    { "GATE", "Gate scale", 0, 100, 10, 100, nullptr },
    { "TRACK", "Transpose", -60, 60, 12, 0, nullptr },
    { "TRACK", "Slider octaves", 1, 4, 1, 2, nullptr },
    { "TRACK", "Slider dir", 0, 1, 1, 0, kSliderDir },
    { "TRACK", "Pulse count", 0, 8, 1, 0, nullptr },
    { "TRACK", "Gate type", 0, 6, 1, 0, kGateSrc },
    { "TRACK", "Gate stretching", 0, 1, 1, 0, kOnOff },
    { "TRACK", "Ratchets", 0, 2, 1, 1, kRatch },
    { "TRACK", "Rest pitch", 0, 1, 1, 0, kRest },
    { "TRACK", "Global reset", 0, 1, 1, 1, kOnOff },
    { "TRACK", "Velocity", 0, 3, 1, 2, kVel },
    { "TRACK", "Mute", 0, 1, 1, 0, kOnOff },
    { "LIM", "Positive limit", 1, 28, 7, 7, nullptr },
    { "LIM", "Negative limit", 1, 28, 7, 7, nullptr },
    { "LIM", "Mode", 0, 1, 1, 0, kAccMode },
    { "LIM", "Order", 0, 3, 1, 0, kAccOrder },
    { "LIM", "Polarity", 0, 1, 1, 0, kAccPol },
    { "LIM", "Reset", 0, 2, 1, 1, kAccReset },
    { "TYPE", "CV type", 0, 2, 1, 0, kCvType },
    { "SCALE", "Scale", 0, kTotalScales - 1, 7, 0, nullptr },
    { "SCALE", "Root", 0, 11, 1, 0, kNotes },
    { "SETUP", "Bottom pitch", -1, 11, 1, -1, nullptr },
    { "SETUP", "Total pulses", 0, 1024, 16, 0, nullptr },
    { "CTRL 1", "Parameter", 0, static_cast<int16_t>(CtrlParam::Count) - 1, 5, static_cast<int16_t>(CtrlParam::GateLength), nullptr },
    { "CTRL 1", "Tracks", 1, 3, 1, 3, nullptr },
    { "CTRL 1", "Knob", 0, 127, 8, kCtrlNoon, nullptr },
    { "CTRL 2", "Parameter", 0, static_cast<int16_t>(CtrlParam::Count) - 1, 5, static_cast<int16_t>(CtrlParam::SlideAmount), nullptr },
    { "CTRL 2", "Tracks", 1, 3, 1, 3, nullptr },
    { "CTRL 2", "Knob", 0, 127, 8, kCtrlNoon, nullptr },
    { "AUX X", "Destination", 0, static_cast<int16_t>(Dest::Count) - 1, 5, 0, nullptr },
    { "AUX X", "Tracks", 1, 3, 1, 1, nullptr },
    { "AUX X", "Amount", -100, 100, 10, 100, nullptr },
    { "AUX Y", "Destination", 0, static_cast<int16_t>(Dest::Count) - 1, 5, 0, nullptr },
    { "AUX Y", "Tracks", 1, 3, 1, 1, nullptr },
    { "AUX Y", "Amount", -100, 100, 10, 100, nullptr },
    { "AUX Z", "Destination", 0, static_cast<int16_t>(Dest::Count) - 1, 5, 0, nullptr },
    { "AUX Z", "Tracks", 1, 3, 1, 1, nullptr },
    { "AUX Z", "Amount", -100, 100, 10, 100, nullptr },
    { "OUT A", "Output", 0, static_cast<int16_t>(OutType::Count) - 1, 4, static_cast<int16_t>(OutType::Cv), nullptr },
    { "OUT A", "Source", 0, 7, 1, 0, nullptr },
    { "OUT B", "Output", 0, static_cast<int16_t>(OutType::Count) - 1, 4, static_cast<int16_t>(OutType::FirstPulse), nullptr },
    { "OUT B", "Source", 0, 7, 1, 0, nullptr },
    { "LOOPY", "Loop pulses", 0, 64, 8, 0, nullptr },
    { "LOOPY", "Loop target", 0, 1, 1, 0, kLoopTarget },
    { "MOD", "Destination", 0, static_cast<int16_t>(Dest::Count) - 1, 5, 0, nullptr },
    { "MOD", "Tracks", 1, 3, 1, 1, nullptr },
    { "ORDER", "Play order", 0, static_cast<int16_t>(Order::Count) - 1, 1, 0, nullptr },
    { "ORDER", "Direction", 0, 1, 1, 0, kDir },
    { "LEN", "Stages", 1, 8, 1, 8, nullptr },
    { "LEN", "Offset", 0, 7, 1, 0, nullptr },
    { "LEN", "Pulses", 0, 64, 8, 0, nullptr },
    { "DIV", "Clock div", 1, 64, 4, 1, nullptr },
    { "TYPE", "CV type", 0, 2, 1, 0, kCvType },
    { "MOD", "Mute", 0, 1, 1, 0, kOnOff },
    { "LOAD", "Load delay", 0, 2, 1, 0, kLoadDelay },
    { "SETUP", "Queue pulses", 0, 4096, 16, 16, nullptr },
    { "SCALE", "Scale", 0, kTotalScales - 1, 7, 0, nullptr },
    { "SCALE", "Root", 0, 11, 1, 0, kNotes },
    { "SCALE", "Lock (User mod)", 0, 1, 1, 0, kOnOff },
};

// OUT A/B source range for the current output type: tracks 0..1, lanes 0..7, none.
int outSourceMax(OutType t)
{
    switch (outSource(t))
    {
        case OutSource::Track: return 1;
        case OutSource::Lane: return kModLanes - 1;
        default: return 0;
    }
}

int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

int toId(Page page, int index)
{
    if (page == Page::Track)
        return (index >= 0 && index < kTrackCount) ? kTrackFirst + index : -1;
    if (page == Page::Mod)
        return (index >= 0 && index < kModCount) ? kModFirst + index : -1;
    if (page == Page::Presets)
        return (index >= 0 && index < kPresetCount) ? kPresetFirst + index : -1;
    if (page == Page::Scale)
        return (index >= 0 && index < kScaleCount) ? kScaleFirst + index : -1;
    return (index >= 0 && index < kGlobalCount) ? kGlobalFirst + index : -1;
}

int get(const Preset& p, const GlobalSettings& g, int track, int id)
{
    if (id == SScale)
        return p.scaleIndex;
    if (id == SRoot)
        return userScaleIndex(p) >= 0 ? g.userScale[userScaleIndex(p)].root % 12 : p.root;
    if (id == SLock)
        return userScaleIndex(p) >= 0 && g.lockedUserScale == userScaleIndex(p) ? 1 : 0;
    if (id == PLoadDelay)
        return g.loadDelay;
    if (id == PQueuePulses)
        return g.queuePulses;
    if (id >= kModFirst)
    {
        const ModLaneData& l = p.lane[track];
        switch (id)
        {
            case MDest: return static_cast<int>(l.dest);
            case MAssign: return l.assign & 3;
            case MOrder: return static_cast<int>(l.order);
            case MDirection: return static_cast<int>(l.direction);
            case MStages: return l.stages;
            case MOffset: return l.offset;
            case MPulses: return l.pulses;
            case MClockDiv: return l.clockDiv;
            case MCvType: return static_cast<int>(l.cvType);
            case MMute: return l.muted ? 1 : 0;
            default: return 0;
        }
    }
    const TrackData& t = p.track[track];
    switch (id)
    {
        case TOrder: return static_cast<int>(t.order);
        case TDirection: return static_cast<int>(t.direction);
        case TStages: return t.stages;
        case TOffset: return t.offset;
        case TPulses: return t.pulses;
        case TClockDiv: return t.clockDiv;
        case TPulseDiv: return t.pulseDiv;
        case TSwing: return t.swing;
        case TSlideAmount: return t.slideAmount;
        case TSlideType: return static_cast<int>(t.slideType);
        case TGateLength: return t.gateLength;
        case TGateScale: return t.gateScale;
        case TTranspose: return t.transpose;
        case TSliderOctaves: return t.sliderOctaves;
        case TSliderDir: return t.sliderInverted ? 1 : 0;
        case TPulseCount: return t.pulseCountOverride;
        case TGateType: return static_cast<int>(t.gateTypeSource);
        case TGateStretch: return t.gateStretch ? 1 : 0;
        case TRatchets: return static_cast<int>(t.ratchetMode);
        case TRestPitch: return t.restPitchUpdate ? 1 : 0;
        case TGlobalReset: return t.globalReset ? 1 : 0;
        case TVelocity: return static_cast<int>(t.velocity);
        case TMute: return t.muted ? 1 : 0;
        case TAccumPos: return t.accum.positive;
        case TAccumNeg: return t.accum.negative;
        case TAccumMode: return static_cast<int>(t.accumMode);
        case TAccumOrder: return static_cast<int>(t.accum.order);
        case TAccumPolarity: return static_cast<int>(t.accum.polarity);
        case TAccumReset: return static_cast<int>(t.accumReset);
        case TCvType: return static_cast<int>(t.cvType);
        case GScale: return p.scaleIndex;
        case GRoot: return p.root;
        case GBottom: return g.bottomPitch;
        case GTotalPulses: return p.totalPulses;
        case GCtrl1Param: return static_cast<int>(p.ctrl[0].param);
        case GCtrl1Assign: return p.ctrl[0].assign & 3;
        case GCtrl1Value: return p.ctrl[0].value;
        case GCtrl2Param: return static_cast<int>(p.ctrl[1].param);
        case GCtrl2Assign: return p.ctrl[1].assign & 3;
        case GCtrl2Value: return p.ctrl[1].value;
        case GAuxXDest:
        case GAuxYDest:
        case GAuxZDest: return static_cast<int>(p.aux[(id - GAuxXDest) / 3].dest);
        case GAuxXAssign:
        case GAuxYAssign:
        case GAuxZAssign: return p.aux[(id - GAuxXDest) / 3].assign & 3;
        case GAuxXAmount:
        case GAuxYAmount:
        case GAuxZAmount: return p.aux[(id - GAuxXDest) / 3].amount;
        case GOutAType:
        case GOutBType: return static_cast<int>(p.out[(id - GOutAType) / 2].type);
        case GOutASource:
        case GOutBSource: return p.out[(id - GOutAType) / 2].source;
        case GLoopyPulses: return p.loopy.pulses;
        case GLoopyTarget: return p.loopy.both ? 1 : 0;
        default: return 0;
    }
}

void set(Preset& p, GlobalSettings& g, int track, int id, int v)
{
    v = clampi(v, kDesc[id].min, kDesc[id].max);
    const uint8_t u = static_cast<uint8_t>(v);
    if (id == SScale)
    {
        p.scaleIndex = u;
        return;
    }
    if (id == SRoot)
    {
        if (userScaleIndex(p) >= 0)
            g.userScale[userScaleIndex(p)].root = u;
        else
            p.root = u;
        return;
    }
    if (id == SLock)
    {
        // the locked user scale is 0 V for Scale (User) modulation (manual p.66)
        if (userScaleIndex(p) >= 0)
            g.lockedUserScale = static_cast<int8_t>(v ? userScaleIndex(p) : -1);
        return;
    }
    if (id == PLoadDelay)
    {
        g.loadDelay = u;
        return;
    }
    if (id == PQueuePulses)
    {
        g.queuePulses = static_cast<uint16_t>(v);
        return;
    }
    if (id >= kModFirst)
    {
        ModLaneData& l = p.lane[track];
        switch (id)
        {
            case MDest: l.dest = static_cast<Dest>(v); break;
            case MAssign: l.assign = u; break;
            case MOrder: l.order = static_cast<Order>(v); break;
            case MDirection: l.direction = static_cast<Direction>(v); break;
            case MStages: l.stages = u; break;
            case MOffset: l.offset = u; break;
            case MPulses: l.pulses = u; break;
            case MClockDiv: l.clockDiv = u; break;
            case MCvType: l.cvType = static_cast<CvType>(v); break;
            case MMute: l.muted = v != 0; break;
            default: break;
        }
        return;
    }
    TrackData& t = p.track[track];
    switch (id)
    {
        case TOrder: t.order = static_cast<Order>(v); break;
        case TDirection: t.direction = static_cast<Direction>(v); break;
        case TStages: t.stages = u; break;
        case TOffset: t.offset = u; break;
        case TPulses: t.pulses = u; break;
        case TClockDiv: t.clockDiv = u; break;
        case TPulseDiv: t.pulseDiv = u; break;
        case TSwing: t.swing = u; break;
        case TSlideAmount: t.slideAmount = u; break;
        case TSlideType: t.slideType = static_cast<SlideType>(v); break;
        case TGateLength: t.gateLength = u; break;
        case TGateScale: t.gateScale = u; break;
        case TTranspose: t.transpose = static_cast<int8_t>(v); break;
        case TSliderOctaves: t.sliderOctaves = u; break;
        case TSliderDir: t.sliderInverted = v != 0; break;
        case TPulseCount: t.pulseCountOverride = u; break;
        case TGateType: t.gateTypeSource = static_cast<GateTypeSource>(v); break;
        case TGateStretch: t.gateStretch = v != 0; break;
        case TRatchets: t.ratchetMode = static_cast<RatchetMode>(v); break;
        case TRestPitch: t.restPitchUpdate = v != 0; break;
        case TGlobalReset: t.globalReset = v != 0; break;
        case TVelocity: t.velocity = static_cast<VelocitySource>(v); break;
        case TMute: t.muted = v != 0; break;
        case TAccumPos: t.accum.positive = static_cast<int8_t>(v); break;
        case TAccumNeg: t.accum.negative = static_cast<int8_t>(v); break;
        case TAccumMode: t.accumMode = static_cast<AccumMode>(v); break;
        case TAccumOrder: t.accum.order = static_cast<AccumOrder>(v); break;
        case TAccumPolarity: t.accum.polarity = static_cast<AccumPolarity>(v); break;
        case TAccumReset: t.accumReset = static_cast<AccumReset>(v); break;
        case TCvType: t.cvType = static_cast<CvType>(v); break;
        case GScale: p.scaleIndex = u; break;
        case GRoot: p.root = u; break;
        case GBottom: g.bottomPitch = static_cast<int8_t>(v); break;
        case GTotalPulses: p.totalPulses = static_cast<uint16_t>(v); break;
        case GCtrl1Param:
        case GCtrl2Param: p.ctrl[(id - GCtrl1Param) / 3].param = static_cast<CtrlParam>(v); break;
        case GCtrl1Assign:
        case GCtrl2Assign: p.ctrl[(id - GCtrl1Param) / 3].assign = u; break;
        case GCtrl1Value:
        case GCtrl2Value:
            p.ctrl[(id - GCtrl1Param) / 3].value = u;
            applyCtrl(p, (id - GCtrl1Param) / 3);
            break;
        case GAuxXDest:
        case GAuxYDest:
        case GAuxZDest: p.aux[(id - GAuxXDest) / 3].dest = static_cast<Dest>(v); break;
        case GAuxXAssign:
        case GAuxYAssign:
        case GAuxZAssign: p.aux[(id - GAuxXDest) / 3].assign = u; break;
        case GAuxXAmount:
        case GAuxYAmount:
        case GAuxZAmount: p.aux[(id - GAuxXDest) / 3].amount = static_cast<int8_t>(v); break;
        case GOutAType:
        case GOutBType:
        {
            OutData& o = p.out[(id - GOutAType) / 2];
            o.type = static_cast<OutType>(v);
            o.source = static_cast<uint8_t>(clampi(o.source, 0, outSourceMax(o.type)));
            break;
        }
        case GOutASource:
        case GOutBSource:
        {
            OutData& o = p.out[(id - GOutAType) / 2];
            o.source = static_cast<uint8_t>(clampi(v, 0, outSourceMax(o.type)));
            break;
        }
        case GLoopyPulses: p.loopy.pulses = u; break;
        case GLoopyTarget: p.loopy.both = v != 0; break;
        default: break;
    }
}

bool validTrack(int track)
{
    return track >= 0 && track < kNoteTracks;
}

bool validIndex(int id, int track)
{
    if (id >= kPresetFirst)
        return true;
    if (id >= kModFirst)
        return track >= 0 && track < kModLanes;
    return validTrack(track);
}

} // namespace

int paramCount(Page page)
{
    switch (page)
    {
        case Page::Track: return kTrackCount;
        case Page::Mod: return kModCount;
        case Page::Presets: return kPresetCount;
        case Page::Scale: return kScaleCount;
        default: return kGlobalCount;
    }
}

const char* paramGroup(Page page, int index)
{
    const int id = toId(page, index);
    return id < 0 ? "" : kDesc[id].group;
}

const char* paramName(Page page, int index)
{
    const int id = toId(page, index);
    return id < 0 ? "" : kDesc[id].name;
}

void paramStep(Preset& p, GlobalSettings& g, Page page, int track, int index, int delta, bool coarse)
{
    const int id = toId(page, index);
    if (id < 0 || !validIndex(id, track) || delta == 0)
        return;
    const Desc& d = kDesc[id];
    set(p, g, track, id, get(p, g, track, id) + delta * (coarse ? d.coarse : 1));
}

void paramRandomize(Preset& p, GlobalSettings& g, Page page, int track, Rng& rng, bool morph)
{
    for (int i = 0; i < paramCount(page); i++)
    {
        const int id = toId(page, i);
        if (id < 0 || !validIndex(id, track) || id == TPulses || id == TMute)
            continue;
        const Desc& d = kDesc[id];
        set(p, g, track, id, randomValue(get(p, g, track, id), d.min, d.max, morph, rng));
    }
}

void paramReset(Preset& p, GlobalSettings& g, Page page, int track, int index)
{
    const int id = toId(page, index);
    if (id < 0 || !validIndex(id, track))
        return;
    set(p, g, track, id, kDesc[id].def);
}

void paramText(const Preset& p, const GlobalSettings& g, Page page, int track, int index, char* out, int cap)
{
    const size_t n = static_cast<size_t>(cap);
    const int id = toId(page, index);
    if (cap <= 0)
        return;
    out[0] = 0;
    if (id < 0 || !validIndex(id, track))
        return;
    const Desc& d = kDesc[id];
    const int v = get(p, g, track, id);
    if (d.names)
    {
        snprintf(out, n, "%s", d.names[clampi(v, d.min, d.max) - d.min]);
        return;
    }
    switch (id)
    {
        case TOrder: snprintf(out, n, "%s", orderName(static_cast<Order>(v))); break;
        case TPulses:
            if (v == 0)
                snprintf(out, n, "Auto");
            else
                snprintf(out, n, "%d", v);
            break;
        case TClockDiv: snprintf(out, n, "/%d", v); break;
        case TPulseDiv: snprintf(out, n, "/%d", v); break;
        case TOffset: snprintf(out, n, "%d", v); break;
        case TSwing:
        case TGateScale: snprintf(out, n, "%d%%", v); break;
        case TGateLength:
            if (v >= 100)
                snprintf(out, n, "Hold");
            else
                snprintf(out, n, "%d%%", v);
            break;
        case TTranspose: snprintf(out, n, "%+d st", v); break;
        case TPulseCount:
            if (v == 0)
                snprintf(out, n, "Switch");
            else
                snprintf(out, n, "%d", v);
            break;
        case TAccumNeg: snprintf(out, n, "-%d", v); break;
        case TAccumPos: snprintf(out, n, "+%d", v); break;
        case SScale:
        case GScale:
            if (v < kFactoryScales)
                snprintf(out, n, "%s", factoryScaleName(v));
            else
                snprintf(out, n, "User %d-%d", (v - kFactoryScales) / kUserScalesPerBank + 1,
                         (v - kFactoryScales) % kUserScalesPerBank + 1);
            break;
        case GBottom:
            if (v < 0)
                snprintf(out, n, "Root");
            else
                snprintf(out, n, "%s", kNotes[clampi(v, 0, 11)]);
            break;
        case PQueuePulses:
        case GTotalPulses:
            if (v == 0)
                snprintf(out, n, "--");
            else
                snprintf(out, n, "%d", v);
            break;
        case GCtrl1Param:
        case GCtrl2Param: snprintf(out, n, "%s", ctrlName(static_cast<CtrlParam>(v))); break;
        case GCtrl1Value:
        case GCtrl2Value:
        {
            const CtrlParam c = p.ctrl[(id - GCtrl1Param) / 3].param;
            const int z = ctrlZone(static_cast<uint8_t>(v));
            if (ctrlKind(c) == CtrlKind::Bipolar)
                snprintf(out, n, "%+d", v - kCtrlNoon);
            else if (ctrlKind(c) == CtrlKind::TriState)
                snprintf(out, n, "%d (%s)", v, z < 0 ? "CCW" : (z > 0 ? "CW" : "noon"));
            else
                snprintf(out, n, "%d", v);
            break;
        }
        case GCtrl1Assign:
        case GCtrl2Assign:
        case GAuxXAssign:
        case GAuxYAssign:
        case GAuxZAssign:
        case MAssign: snprintf(out, n, "%s", assignName(static_cast<uint8_t>(v))); break;
        case GAuxXDest:
        case GAuxYDest:
        case GAuxZDest:
        case MDest: snprintf(out, n, "%s", destInfo(static_cast<Dest>(v)).name); break;
        case GAuxXAmount:
        case GAuxYAmount:
        case GAuxZAmount: snprintf(out, n, "%+d%%", v); break;
        case GOutAType:
        case GOutBType: snprintf(out, n, "%s", outTypeName(static_cast<OutType>(v))); break;
        case GOutASource:
        case GOutBSource:
        {
            const OutType t = p.out[(id - GOutAType) / 2].type;
            switch (outSource(t))
            {
                case OutSource::Track: snprintf(out, n, "TRK %d", v + 1); break;
                case OutSource::Lane: snprintf(out, n, "Lane %d", v + 1); break;
                default: snprintf(out, n, "--"); break;
            }
            break;
        }
        case MOrder: snprintf(out, n, "%s", orderName(static_cast<Order>(v))); break;
        case GLoopyPulses:
        case MPulses:
            if (v == 0)
                snprintf(out, n, "Auto");
            else
                snprintf(out, n, "%d", v);
            break;
        case MClockDiv: snprintf(out, n, "/%d", v); break;
        default: snprintf(out, n, "%d", v); break;
    }
}

} // namespace polix
