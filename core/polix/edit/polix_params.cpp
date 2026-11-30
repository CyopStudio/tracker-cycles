#include "polix_params.h"

#include <stdio.h>

#include "../engine/polix_scale.h"
#include "polix_edit.h"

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
    PCount
};

constexpr int kTrackFirst = TOrder, kTrackCount = GScale - TOrder;
constexpr int kGlobalFirst = GScale, kGlobalCount = PCount - GScale;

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
};

int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

int toId(Page page, int index)
{
    if (page == Page::Track)
        return (index >= 0 && index < kTrackCount) ? kTrackFirst + index : -1;
    return (index >= 0 && index < kGlobalCount) ? kGlobalFirst + index : -1;
}

int get(const Preset& p, const GlobalSettings& g, int track, int id)
{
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
        default: return 0;
    }
}

void set(Preset& p, GlobalSettings& g, int track, int id, int v)
{
    TrackData& t = p.track[track];
    v = clampi(v, kDesc[id].min, kDesc[id].max);
    const uint8_t u = static_cast<uint8_t>(v);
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
        default: break;
    }
}

bool validTrack(int track)
{
    return track >= 0 && track < kNoteTracks;
}

} // namespace

int paramCount(Page page)
{
    return page == Page::Track ? kTrackCount : kGlobalCount;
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
    if (id < 0 || !validTrack(track) || delta == 0)
        return;
    const Desc& d = kDesc[id];
    set(p, g, track, id, get(p, g, track, id) + delta * (coarse ? d.coarse : 1));
}

void paramReset(Preset& p, GlobalSettings& g, Page page, int track, int index)
{
    const int id = toId(page, index);
    if (id < 0 || !validTrack(track))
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
    if (id < 0 || !validTrack(track))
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
        case GTotalPulses:
            if (v == 0)
                snprintf(out, n, "--");
            else
                snprintf(out, n, "%d", v);
            break;
        default: snprintf(out, n, "%d", v); break;
    }
}

} // namespace polix
