#include "polix_ctrl.h"

#include "polix_preset.h"

namespace polix
{

namespace
{

struct CtrlInfo
{
    const char* name;
    CtrlKind kind;
    Dest dest;     // bipolar: destination offset
    int16_t min, max; // unipolar: range written into the preset
};

constexpr int kOrders = static_cast<int>(Order::Count) - 1;

const CtrlInfo kCtrl[static_cast<int>(CtrlParam::Count)] = {
    { "None", CtrlKind::None, Dest::None, 0, 0 },
    { "Accum Dir", CtrlKind::TriState, Dest::None, 0, 0 },
    { "Accum Mode", CtrlKind::Unipolar, Dest::None, 0, 1 },
    { "Accum Polar", CtrlKind::TriState, Dest::None, 0, 0 },
    { "BPM (INT)", CtrlKind::Unipolar, Dest::None, 0, 0 },
    { "Clock Div In", CtrlKind::Unipolar, Dest::None, 1, 64 },
    { "Direction +-", CtrlKind::Bipolar, Dest::Direction, 0, 0 },
    { "Gate Length", CtrlKind::Unipolar, Dest::None, 1, 100 },
    { "Gate Scale", CtrlKind::Unipolar, Dest::None, 0, 100 },
    { "Octave +-", CtrlKind::Bipolar, Dest::Octave, 0, 0 },
    { "Pitch Offset +-", CtrlKind::Bipolar, Dest::PitchOffset, 0, 0 },
    { "Pitch Post +-", CtrlKind::Bipolar, Dest::PitchPost, 0, 0 },
    { "Pitch Pre +-", CtrlKind::Bipolar, Dest::PitchPre, 0, 0 },
    { "Play Order", CtrlKind::Unipolar, Dest::None, 0, kOrders },
    { "Prob +-", CtrlKind::Bipolar, Dest::Probability, 0, 0 },
    { "Pulse Count +-", CtrlKind::Bipolar, Dest::PulseCount, 0, 0 },
    { "Pulse Div", CtrlKind::Unipolar, Dest::None, 1, 8 },
    { "Pulses Len", CtrlKind::Unipolar, Dest::None, 0, 64 },
    { "Ratchet +-", CtrlKind::Bipolar, Dest::Ratchet, 0, 0 },
    { "Root +-", CtrlKind::Bipolar, Dest::Root, 0, 0 },
    { "Scale (User) +-", CtrlKind::Bipolar, Dest::ScaleUser, 0, 0 },
    { "Skip Invert +-", CtrlKind::Bipolar, Dest::SkipInvert, 0, 0 },
    { "Slide Amount", CtrlKind::Unipolar, Dest::None, 0, 100 },
    { "Slider Invert +-", CtrlKind::Bipolar, Dest::SliderInvert, 0, 0 },
    { "Slider Range", CtrlKind::Unipolar, Dest::None, 1, 4 },
    { "Stages Len", CtrlKind::Unipolar, Dest::None, 1, 8 },
    { "Stages Offset", CtrlKind::Unipolar, Dest::None, 0, 7 },
    { "Swing", CtrlKind::Unipolar, Dest::None, 50, 78 },
    { "Trk Out Swap +-", CtrlKind::Bipolar, Dest::TrkOutSwap, 0, 0 },
    { "Velocity +-", CtrlKind::Bipolar, Dest::Velocity, 0, 0 },
};

const CtrlInfo& info(CtrlParam c)
{
    const int i = static_cast<int>(c);
    return kCtrl[(i >= 0 && i < static_cast<int>(CtrlParam::Count)) ? i : 0];
}

struct OutInfo
{
    const char* name;
    OutSource source;
    uint8_t flags; // 1 = trigger, 2 = gate
};

const OutInfo kOut[static_cast<int>(OutType::Count)] = {
    { "Ctrl 1 +-", OutSource::Global, 0 },
    { "Ctrl 1 +", OutSource::Global, 0 },
    { "Ctrl 2 +-", OutSource::Global, 0 },
    { "Ctrl 2 +", OutSource::Global, 0 },
    { "CV", OutSource::Track, 0 },
    { "First Pulse", OutSource::Track, 1 },
    { "Last Pulse", OutSource::Track, 1 },
    { "MOD Clock", OutSource::Lane, 1 },
    { "Mod", OutSource::Lane, 0 },
    { "New Stage", OutSource::Track, 1 },
    { "Reset", OutSource::Global, 1 },
    { "Root", OutSource::Track, 0 },
    { "Run", OutSource::Global, 2 },
    { "Slider 0-5V", OutSource::Track, 0 },
    { "Slider (Range)", OutSource::Track, 0 },
    { "Velocity", OutSource::Track, 0 },
    { "Mod Trigs", OutSource::Track, 1 },
};

const OutInfo& outInfo(OutType t)
{
    const int i = static_cast<int>(t);
    return kOut[(i >= 0 && i < static_cast<int>(OutType::Count)) ? i : 0];
}

int scaleKnob(uint8_t value, int lo, int hi)
{
    const int v = value > 127 ? 127 : value;
    return lo + (v * (hi - lo) + 63) / 127;
}

} // namespace

const char* ctrlName(CtrlParam c)
{
    return info(c).name;
}

CtrlKind ctrlKind(CtrlParam c)
{
    return info(c).kind;
}

Dest ctrlDest(CtrlParam c)
{
    return info(c).dest;
}

float ctrlVolts(uint8_t value)
{
    const int v = value > 127 ? 127 : value;
    const float x = (v - static_cast<int>(kCtrlNoon)) / (v >= kCtrlNoon ? 63.0f : 64.0f);
    return x * 5.0f;
}

int ctrlZone(uint8_t value)
{
    if (value < 56)
        return -1;
    if (value > 71)
        return 1;
    return 0;
}

void applyCtrl(Preset& p, int knob)
{
    if (knob < 0 || knob > 1)
        return;
    const CtrlData& c = p.ctrl[knob];
    const CtrlInfo& in = info(c.param);
    if (in.kind != CtrlKind::Unipolar && c.param != CtrlParam::AccumPolar)
        return;
    const int v = scaleKnob(c.value, in.min, in.max);
    const uint8_t u = static_cast<uint8_t>(v);
    for (int t = 0; t < kNoteTracks; t++)
    {
        if (!((c.assign >> t) & 1u))
            continue;
        TrackData& td = p.track[t];
        switch (c.param)
        {
            case CtrlParam::AccumMode: td.accumMode = c.value >= kCtrlNoon ? AccumMode::Track : AccumMode::Stage; break;
            case CtrlParam::AccumPolar:
                td.accum.polarity = ctrlZone(c.value) == 0 ? AccumPolarity::Bipolar : AccumPolarity::Unipolar;
                break;
            case CtrlParam::ClockDivIn: td.clockDiv = u; break;
            case CtrlParam::GateLength: td.gateLength = u; break;
            case CtrlParam::GateScale: td.gateScale = u; break;
            case CtrlParam::PlayOrder: td.order = static_cast<Order>(v); break;
            case CtrlParam::PulseDiv: td.pulseDiv = u; break;
            case CtrlParam::PulsesLen: td.pulses = u; break;
            case CtrlParam::SlideAmount: td.slideAmount = u; break;
            case CtrlParam::SliderRange: td.sliderOctaves = u; break;
            case CtrlParam::StagesLen: td.stages = u; break;
            case CtrlParam::StagesOffset: td.offset = u; break;
            case CtrlParam::Swing: td.swing = u; break;
            default: break; // BPM (INT): the host owns the tempo
        }
    }
}

const char* outTypeName(OutType t)
{
    return outInfo(t).name;
}

OutSource outSource(OutType t)
{
    return outInfo(t).source;
}

bool outIsTrigger(OutType t)
{
    return outInfo(t).flags & 1u;
}

bool outIsGate(OutType t)
{
    return outInfo(t).flags & 2u;
}

} // namespace polix
