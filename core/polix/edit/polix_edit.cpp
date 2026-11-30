#include "polix_edit.h"

#include <stdio.h>

#include "../engine/polix_engine.h"
#include "../engine/polix_pitch.h"
#include "../engine/polix_scale.h"

namespace polix
{

namespace
{

int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

const char* const kLaneNames[static_cast<int>(Lane::Count)] = {
    "Pitch slider", "Pulse count", "Gate type", "Slide", "Skip", "Pitch",
    "Gate",         "Ratchet",     "Probability", "Accum", "CV", "Velocity",
};

const char* const kOrderNames[static_cast<int>(Order::Count)] = {
    "Linear",     "Ping Pong",  "Pendulum",   "Odd/Even",  "Jump by 2", "Jump by 3", "Jump by 4",
    "Jump by 5",  "Hopscotch",  "Arp3 Sh-1",  "Arp4 Sh-2", "Arp4 Sh-1", "Converge",  "Diverge",
    "Growing",    "Shrinking",  "Pedal Pt",   "Brownian",  "Shuffle",   "Quasi Rnd", "Random",
};

const char* const kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

// Slider position <-> scale degree (the slider covers notesPerOctave * octaves steps).
int sliderSteps(const Preset& p, const GlobalSettings& g, int track)
{
    const ScaleRef s = resolveScale(p, g, 0, 0, nullptr);
    return notesPerOctave(s) * clampi(p.track[track].sliderOctaves, 1, 4);
}

} // namespace

const char* laneName(Lane lane)
{
    const int i = static_cast<int>(lane);
    return (i >= 0 && i < static_cast<int>(Lane::Count)) ? kLaneNames[i] : "";
}

const char* orderName(Order order)
{
    const int i = static_cast<int>(order);
    return (i >= 0 && i < static_cast<int>(Order::Count)) ? kOrderNames[i] : "";
}

void stepOrder(Preset& p, int track, int delta)
{
    if (track < 0 || track >= kNoteTracks)
        return;
    const int n = static_cast<int>(Order::Count);
    const int i = static_cast<int>(p.track[track].order);
    p.track[track].order = static_cast<Order>(((i + delta) % n + n) % n);
}

void toggleDirection(Preset& p, int track)
{
    if (track < 0 || track >= kNoteTracks)
        return;
    Direction& d = p.track[track].direction;
    d = d == Direction::Forward ? Direction::Reverse : Direction::Forward;
}

bool laneIsPanel(Lane lane)
{
    return lane == Lane::Slider || lane == Lane::PulseCount || lane == Lane::GateType;
}

bool laneIsToggle(Lane lane)
{
    return lane == Lane::Slide || lane == Lane::Skip;
}

void noteName(int semis, char* out, int cap)
{
    const int pc = ((semis % 12) + 12) % 12;
    const int oct = (semis - pc) / 12;
    snprintf(out, static_cast<size_t>(cap), "%s%d", kNoteNames[pc], oct);
}

void stepLane(Preset& p, const GlobalSettings& g, int track, int stage, Lane lane, int delta, bool coarse)
{
    if (delta == 0 || stage < 0 || stage >= kStages || track < 0 || track >= kNoteTracks)
        return;
    TrackData& td = p.track[track];
    StageData& sd = td.stage[stage];
    switch (lane)
    {
        case Lane::Slider:
        {
            const int steps = sliderSteps(p, g, track);
            const int degree = (p.panel.slider[stage] * steps + kSliderMax / 2) / kSliderMax;
            const int next = clampi(degree + delta * (coarse ? notesPerOctave(resolveScale(p, g, 0, 0, nullptr)) : 1),
                                    0, steps);
            p.panel.slider[stage] = static_cast<uint16_t>(next * kSliderMax / (steps > 0 ? steps : 1));
            break;
        }
        case Lane::PulseCount:
            p.panel.pulseCount[stage] = static_cast<uint8_t>(clampi(p.panel.pulseCount[stage] + delta, 1, kMaxPulseCount));
            break;
        case Lane::GateType:
            p.panel.gateType[stage] =
              static_cast<GateType>(clampi(static_cast<int>(p.panel.gateType[stage]) + delta, 0, 3));
            break;
        case Lane::Slide:
            sd.slide = delta > 0;
            break;
        case Lane::Skip:
            sd.skip = delta > 0;
            break;
        case Lane::Pitch:
        {
            const ScaleRef s = resolveScale(p, g, 0, 0, nullptr);
            int pitch = sd.pitchOverride;
            if (pitch < 0)
            {
                if (delta < 0)
                    break;
                // start from the pitch the stage plays now (without transpose)
                pitch = displayPitch(p, g, track, stage) - td.transpose;
                delta--;
            }
            pitch = quantizeUp(s, clampi(pitch, 0, 60));
            const int steps = delta * (coarse ? notesPerOctave(s) : 1);
            const int moved = stepDegrees(s, pitch, steps);
            sd.pitchOverride = moved < 0 ? kNoPitchOverride : static_cast<int8_t>(clampi(moved, 0, 60));
            break;
        }
        case Lane::Gate:
            sd.gateOverride = static_cast<int8_t>(clampi(sd.gateOverride + delta * (coarse ? 10 : 1), -1, 100));
            break;
        case Lane::Ratchet:
            sd.ratchets = static_cast<uint8_t>(clampi(sd.ratchets + delta, 1, kMaxRatchets));
            break;
        case Lane::Prob:
            sd.probability = static_cast<uint8_t>(clampi(sd.probability + delta * (coarse ? 10 : 1), 0, 100));
            break;
        case Lane::Accum:
            sd.accumAmount = static_cast<int8_t>(clampi(sd.accumAmount + delta, -28, 28));
            break;
        case Lane::Cv:
            if (td.cvType == CvType::GateToggle)
                sd.cvMillivolts = delta > 0 ? 5000 : 0;
            else
                sd.cvMillivolts = static_cast<int16_t>(clampi(sd.cvMillivolts + delta * (coarse ? 1000 : 100),
                                                              td.cvType == CvType::Unipolar ? 0 : -5000, 5000));
            break;
        case Lane::Velocity:
        {
            // From "--" the first detent (either way) lands on 100, the rest move from there.
            // Jog never goes below 1; Delete gives "--" back.
            int v = sd.velocity;
            if (v == 0)
            {
                v = 100;
                delta += delta > 0 ? -1 : 1;
            }
            sd.velocity = static_cast<uint8_t>(clampi(v + delta * (coarse ? 10 : 1), 1, 127));
            break;
        }
        default:
            break;
    }
}

void tapLane(Preset& p, int track, int stage, Lane lane)
{
    if (stage < 0 || stage >= kStages || track < 0 || track >= kNoteTracks)
        return;
    StageData& sd = p.track[track].stage[stage];
    switch (lane)
    {
        case Lane::PulseCount:
            p.panel.pulseCount[stage] = static_cast<uint8_t>(p.panel.pulseCount[stage] % kMaxPulseCount + 1);
            break;
        case Lane::GateType: // Hold -> Multi -> Single -> Rest -> Hold
            p.panel.gateType[stage] = static_cast<GateType>((static_cast<int>(p.panel.gateType[stage]) + 1) % 4);
            break;
        case Lane::Slide:
            sd.slide = !sd.slide;
            break;
        case Lane::Skip:
            sd.skip = !sd.skip;
            break;
        case Lane::Cv:
            if (p.track[track].cvType == CvType::GateToggle)
                sd.cvMillivolts = sd.cvMillivolts > 0 ? 0 : 5000;
            break;
        default:
            break;
    }
}

void clearLane(Preset& p, int track, int stage, Lane lane)
{
    if (stage < 0 || stage >= kStages || track < 0 || track >= kNoteTracks)
        return;
    const StageData def;
    StageData& sd = p.track[track].stage[stage];
    switch (lane)
    {
        case Lane::Slider:
            p.panel.slider[stage] = 0;
            break;
        case Lane::PulseCount:
            p.panel.pulseCount[stage] = 1;
            break;
        case Lane::GateType:
            p.panel.gateType[stage] = GateType::Multi;
            break;
        case Lane::Slide:
            sd.slide = def.slide;
            break;
        case Lane::Skip:
            sd.skip = def.skip;
            break;
        case Lane::Pitch:
            sd.pitchOverride = def.pitchOverride;
            break;
        case Lane::Gate:
            sd.gateOverride = def.gateOverride;
            break;
        case Lane::Ratchet:
            sd.ratchets = def.ratchets;
            break;
        case Lane::Prob:
            sd.probability = def.probability;
            sd.probTarget = def.probTarget;
            break;
        case Lane::Accum:
            sd.accumAmount = def.accumAmount;
            sd.accumTrigger = def.accumTrigger;
            break;
        case Lane::Cv:
            sd.cvMillivolts = def.cvMillivolts;
            sd.cvRamp = def.cvRamp;
            break;
        case Lane::Velocity:
            sd.velocity = def.velocity;
            break;
        default:
            break;
    }
}

void laneValueText(const Preset& p, const GlobalSettings& g, int track, int stage, Lane lane, char* out, int cap)
{
    const size_t n = static_cast<size_t>(cap);
    if (stage < 0 || stage >= kStages || track < 0 || track >= kNoteTracks || cap <= 0)
        return;
    const TrackData& td = p.track[track];
    const StageData& sd = td.stage[stage];
    switch (lane)
    {
        case Lane::Slider:
            noteName(displayPitch(p, g, track, stage), out, cap);
            break;
        case Lane::PulseCount:
            snprintf(out, n, "%d", p.panel.pulseCount[stage]);
            break;
        case Lane::GateType:
        {
            static const char* const kTypes[4] = { "Hold", "Multi", "Single", "Rest" };
            snprintf(out, n, "%s", kTypes[clampi(static_cast<int>(p.panel.gateType[stage]), 0, 3)]);
            break;
        }
        case Lane::Slide:
        case Lane::Skip:
            snprintf(out, n, "%s", (lane == Lane::Slide ? sd.slide : sd.skip) ? "On" : "-");
            break;
        case Lane::Pitch:
            if (sd.pitchOverride < 0)
                snprintf(out, n, "--");
            else
                noteName(sd.pitchOverride, out, cap);
            break;
        case Lane::Gate:
            if (sd.gateOverride < 0)
                snprintf(out, n, "--");
            else if (sd.gateOverride == 0)
                snprintf(out, n, "Rest");
            else
                snprintf(out, n, "%d%%", sd.gateOverride);
            break;
        case Lane::Ratchet:
            snprintf(out, n, "%d", sd.ratchets);
            break;
        case Lane::Prob:
            snprintf(out, n, "%d%%", sd.probability);
            break;
        case Lane::Accum:
            snprintf(out, n, "%+d", sd.accumAmount);
            break;
        case Lane::Cv:
            if (td.cvType == CvType::GateToggle)
                snprintf(out, n, "%s", sd.cvMillivolts > 0 ? "High" : "Low");
            else
                snprintf(out, n, "%s%d.%dV", sd.cvMillivolts < 0 ? "-" : "", (sd.cvMillivolts < 0 ? -sd.cvMillivolts : sd.cvMillivolts) / 1000,
                         ((sd.cvMillivolts < 0 ? -sd.cvMillivolts : sd.cvMillivolts) % 1000) / 100);
            break;
        case Lane::Velocity:
            if (sd.velocity == 0)
                snprintf(out, n, "--");
            else
                snprintf(out, n, "%d", sd.velocity);
            break;
        default:
            out[0] = 0;
            break;
    }
}

int laneLevel(const Preset& p, int track, int stage, Lane lane)
{
    if (stage < 0 || stage >= kStages || track < 0 || track >= kNoteTracks)
        return 0;
    const StageData& sd = p.track[track].stage[stage];
    switch (lane)
    {
        case Lane::Slider:
            return 1 + p.panel.slider[stage] * 2 / kSliderMax; // 1..3
        case Lane::PulseCount:
            return clampi((p.panel.pulseCount[stage] + 2) / 3, 1, 3); // 1-2:1, 3-5:2...
        case Lane::GateType:
        {
            static const int kLevels[4] = { 3, 2, 1, 0 }; // Hold, Multi, Single, Rest
            return kLevels[clampi(static_cast<int>(p.panel.gateType[stage]), 0, 3)];
        }
        case Lane::Slide:
            return sd.slide ? 3 : 0;
        case Lane::Skip:
            return sd.skip ? 3 : 0;
        case Lane::Pitch:
            return sd.pitchOverride >= 0 ? 3 : 0;
        case Lane::Gate:
            return sd.gateOverride < 0 ? 0 : (sd.gateOverride == 0 ? 1 : 3);
        case Lane::Ratchet:
            return sd.ratchets <= 1 ? 0 : clampi((sd.ratchets + 1) / 3, 1, 3);
        case Lane::Prob:
            return sd.probability >= 100 ? 0 : 3 - sd.probability / 34;
        case Lane::Accum:
            return sd.accumAmount != 0 ? 3 : 0;
        case Lane::Cv:
            return sd.cvMillivolts != 0 ? 3 : 0;
        case Lane::Velocity:
            return sd.velocity == 0 ? 0 : 1 + (sd.velocity - 1) * 3 / 127; // 1..3
        default:
            return 0;
    }
}

} // namespace polix
