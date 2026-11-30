#include "polix_perform.h"

#include "../engine/polix_engine.h"
#include "../engine/polix_pitch.h"
#include "../engine/polix_scale.h"
#include "polix_params.h"

namespace polix
{

namespace
{

int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

// A value whose "--" state (none) is kept by morph and only reachable by full randomize.
int randomOptional(int current, int none, int lo, int hi, bool morph, Rng& rng)
{
    if (morph)
        return current == none ? none : randomValue(current, lo, hi, true, rng);
    return randomValue(current, lo - 1, hi, false, rng) < lo ? none : randomValue(current, lo, hi, false, rng);
}

bool randomBool(bool current, bool morph, Rng& rng)
{
    return randomValue(current ? 1 : 0, 0, 1, morph, rng) != 0;
}

void randomizeStageLane(Preset& p, const GlobalSettings& g, int t, Lane lane, Rng& rng, bool morph)
{
    TrackData& td = p.track[t];
    const ScaleRef scale = resolveScale(p, g, 0, 0, nullptr);
    for (int s = 0; s < kStages; s++)
    {
        StageData& sd = td.stage[s];
        switch (lane)
        {
            case Lane::Slide: sd.slide = randomBool(sd.slide, morph, rng); break;
            case Lane::Skip: sd.skip = randomBool(sd.skip, morph, rng); break;
            case Lane::Pitch:
            {
                const int v = randomOptional(sd.pitchOverride, kNoPitchOverride, 0, 60, morph, rng);
                sd.pitchOverride = static_cast<int8_t>(v < 0 ? kNoPitchOverride : clampi(quantizeUp(scale, v), 0, 60));
                break;
            }
            case Lane::Gate:
                sd.gateOverride = static_cast<int8_t>(randomOptional(sd.gateOverride, kGateOverrideNone, 0, 100, morph, rng));
                break;
            case Lane::Ratchet: sd.ratchets = static_cast<uint8_t>(randomValue(sd.ratchets, 1, kMaxRatchets, morph, rng)); break;
            case Lane::Prob: sd.probability = static_cast<uint8_t>(randomValue(sd.probability, 0, 100, morph, rng)); break;
            case Lane::Accum: sd.accumAmount = static_cast<int8_t>(randomValue(sd.accumAmount, -28, 28, morph, rng)); break;
            case Lane::Cv:
                if (td.cvType == CvType::GateToggle)
                    sd.cvMillivolts = randomBool(sd.cvMillivolts > 0, morph, rng) ? 5000 : 0;
                else
                    sd.cvMillivolts = static_cast<int16_t>(
                      100 * randomValue(sd.cvMillivolts / 100, td.cvType == CvType::Unipolar ? 0 : -50, 50, morph, rng));
                break;
            case Lane::Velocity: sd.velocity = static_cast<uint8_t>(randomOptional(sd.velocity, 0, 1, 127, morph, rng)); break;
            default: break;
        }
    }
}

void randomizePanel(Preset& p, Rng& rng, bool morph)
{
    for (int s = 0; s < kStages; s++)
    {
        p.panel.slider[s] = static_cast<uint16_t>(randomValue(p.panel.slider[s], 0, kSliderMax, morph, rng));
        p.panel.pulseCount[s] = static_cast<uint8_t>(randomValue(p.panel.pulseCount[s], 1, kMaxPulseCount, morph, rng));
        p.panel.gateType[s] = static_cast<GateType>(randomValue(static_cast<int>(p.panel.gateType[s]), 0, 3, morph, rng));
    }
}

void randomizeModLane(Preset& p, int l, Rng& rng, bool morph)
{
    ModLaneData& d = p.lane[l];
    const bool gate = destInfo(d.dest).kind == DestKind::Gate || destInfo(d.dest).kind == DestKind::Trigger ||
                      d.cvType == CvType::GateToggle;
    for (int s = 0; s < kStages; s++)
    {
        const uint8_t bit = static_cast<uint8_t>(1u << s);
        if (gate)
        {
            const bool on = randomBool((d.gateMask & bit) != 0, morph, rng);
            d.gateMask = on ? (d.gateMask | bit) : (d.gateMask & ~bit);
        }
        else
        {
            d.millivolts[s] = static_cast<int16_t>(
              100 * randomValue(d.millivolts[s] / 100, d.cvType == CvType::Unipolar ? 0 : -50, 50, morph, rng));
        }
    }
}

} // namespace

int randomValue(int current, int lo, int hi, bool morph, Rng& rng)
{
    if (hi <= lo)
        return lo;
    const int n = hi - lo + 1;
    if (!morph)
        return lo + static_cast<int>(rng.below(static_cast<uint32_t>(n)));
    current = clampi(current, lo, hi);
    if (n == 2)
        return rng.chance(20) ? (current == lo ? hi : lo) : current;
    if (n < 10)
    {
        if (!rng.chance(20))
            return current;
        const int d = rng.below(2) ? 1 : -1;
        const int v = current + d;
        return (v < lo || v > hi) ? current - d : v;
    }
    const int maxStep = (hi - lo) / 10 > 1 ? (hi - lo) / 10 : 1;
    const int step = 1 + static_cast<int>(rng.below(static_cast<uint32_t>(maxStep)));
    const int d = rng.below(2) ? step : -step;
    const int v = current + d;
    return (v < lo || v > hi) ? clampi(current - d, lo, hi) : v;
}

void randomize(Preset& p, GlobalSettings& g, const RandScope& scope, Rng& rng, bool morph)
{
    switch (scope.target)
    {
        case RandTarget::StageLane:
            if (scope.index < kNoteTracks)
                randomizeStageLane(p, g, scope.index, scope.lane, rng, morph);
            break;
        case RandTarget::Panel: randomizePanel(p, rng, morph); break;
        case RandTarget::Track:
            if (scope.index < kNoteTracks)
                paramRandomize(p, g, Page::Track, scope.index, rng, morph);
            break;
        case RandTarget::ModLane:
            if (scope.index < kModLanes)
                randomizeModLane(p, scope.index, rng, morph);
            break;
    }
}

void undoSave(UndoBuf& u, const Preset& p, const RandScope& scope)
{
    u.scope = scope;
    u.panel = p.panel;
    u.track = p.track[scope.index < kNoteTracks ? scope.index : 0];
    u.lane = p.lane[scope.index < kModLanes ? scope.index : 0];
    u.valid = true;
}

void undoRestore(const UndoBuf& u, Preset& p)
{
    if (!u.valid)
        return;
    switch (u.scope.target)
    {
        case RandTarget::StageLane:
            for (int s = 0; s < kStages; s++)
                p.track[u.scope.index].stage[s] = u.track.stage[s];
            break;
        case RandTarget::Panel: p.panel = u.panel; break;
        case RandTarget::Track:
        {
            TrackData& td = p.track[u.scope.index];
            const bool muted = td.muted;
            StageData stages[kStages];
            for (int s = 0; s < kStages; s++)
                stages[s] = td.stage[s];
            td = u.track;
            td.muted = muted;
            for (int s = 0; s < kStages; s++)
                td.stage[s] = stages[s];
            break;
        }
        case RandTarget::ModLane:
        {
            ModLaneData& d = p.lane[u.scope.index];
            for (int s = 0; s < kStages; s++)
                d.millivolts[s] = u.lane.millivolts[s];
            d.rampMask = u.lane.rampMask;
            d.gateMask = u.lane.gateMask;
            break;
        }
    }
}

void copyStageLane(Preset& p, int t, int from, int to, Lane lane)
{
    if (t < 0 || t >= kNoteTracks || from < 0 || from >= kStages || to < 0 || to >= kStages || from == to)
        return;
    const StageData& a = p.track[t].stage[from];
    StageData& b = p.track[t].stage[to];
    switch (lane)
    {
        case Lane::Slider: p.panel.slider[to] = p.panel.slider[from]; break;
        case Lane::PulseCount: p.panel.pulseCount[to] = p.panel.pulseCount[from]; break;
        case Lane::GateType: p.panel.gateType[to] = p.panel.gateType[from]; break;
        case Lane::Slide: b.slide = a.slide; break;
        case Lane::Skip: b.skip = a.skip; break;
        case Lane::Pitch: b.pitchOverride = a.pitchOverride; break;
        case Lane::Gate: b.gateOverride = a.gateOverride; break;
        case Lane::Ratchet: b.ratchets = a.ratchets; break;
        case Lane::Prob:
            b.probability = a.probability;
            b.probTarget = a.probTarget;
            break;
        case Lane::Accum:
            b.accumAmount = a.accumAmount;
            b.accumTrigger = a.accumTrigger;
            break;
        case Lane::Cv:
            b.cvMillivolts = a.cvMillivolts;
            b.cvRamp = a.cvRamp;
            break;
        case Lane::Velocity: b.velocity = a.velocity; break;
        default: break;
    }
}

void copyModStage(Preset& p, int l, int from, int to)
{
    if (l < 0 || l >= kModLanes || from < 0 || from >= kStages || to < 0 || to >= kStages || from == to)
        return;
    ModLaneData& d = p.lane[l];
    d.millivolts[to] = d.millivolts[from];
    const uint8_t fb = static_cast<uint8_t>(1u << from), tb = static_cast<uint8_t>(1u << to);
    d.rampMask = (d.rampMask & fb) ? (d.rampMask | tb) : (d.rampMask & ~tb);
    d.gateMask = (d.gateMask & fb) ? (d.gateMask | tb) : (d.gateMask & ~tb);
}

void copyModLane(Preset& p, int from, int to)
{
    if (from < 0 || from >= kModLanes || to < 0 || to >= kModLanes || from == to)
        return;
    p.lane[to] = p.lane[from];
}

void copyTrackSettings(Preset& p, int from, int to)
{
    if (from < 0 || from >= kNoteTracks || to < 0 || to >= kNoteTracks || from == to)
        return;
    TrackData& dst = p.track[to];
    const bool muted = dst.muted;
    StageData stages[kStages];
    for (int s = 0; s < kStages; s++)
        stages[s] = dst.stage[s];
    dst = p.track[from];
    dst.muted = muted;
    for (int s = 0; s < kStages; s++)
        dst.stage[s] = stages[s];
}

void copyTrackStages(Preset& p, int from, int to)
{
    if (from < 0 || from >= kNoteTracks || to < 0 || to >= kNoteTracks || from == to)
        return;
    for (int s = 0; s < kStages; s++)
        p.track[to].stage[s] = p.track[from].stage[s];
}

} // namespace polix
