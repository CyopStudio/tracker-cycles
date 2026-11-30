#include "polix_mod.h"

#include <math.h>

namespace polix
{

namespace
{

constexpr DestInfo C(int16_t lo, int16_t hi, const char* n)
{
    return DestInfo{ DestKind::Continuous, lo, hi, n };
}
constexpr DestInfo G(const char* n)
{
    return DestInfo{ DestKind::Gate, 0, 1, n };
}
constexpr DestInfo T(const char* n)
{
    return DestInfo{ DestKind::Trigger, 0, 1, n };
}
constexpr DestInfo S(const char* n)
{
    return DestInfo{ DestKind::Special, 0, 0, n };
}

constexpr DestInfo kDests[static_cast<int>(Dest::Count)] = {
    S("None"),
    G("Accumulate"),
    G("Accum Reverse"),
    G("Accum Invert"),
    G("Accum Mode"),
    G("Accum Polar"),
    T("Accum Reset"),
    S("BPM (INT)"),
    C(1, 64, "Clock In Div"),
    G("Direction"),
    C(0, 100, "Gate Length"),
    C(0, 100, "Gate Scale"),
    G("Loopy"),
    C(1, 64, "Loopy Pulses"),
    C(0, 7, "Loopy Offset"),
    G("Mute"),
    S("Octave"),
    S("Pitch Offset"),
    S("Pitch Post"),
    S("Pitch Pre"),
    C(0, static_cast<int16_t>(Order::Count) - 1, "Play Order"),
    C(0, 100, "Probability"),
    C(1, 8, "Pulse Count"),
    C(1, 8, "Pulse Div"),
    C(1, 64, "Pulses Len"),
    C(1, 8, "Ratchet"),
    T("Reset"),
    S("Root"),
    S("Scale (User)"),
    G("Skip Invert"),
    G("Slide"),
    C(0, 100, "Slide Amount"),
    G("Slider Invert"),
    C(1, 4, "Slider Range"),
    C(1, 8, "Stages Len"),
    C(0, 7, "Stage Offset"),
    C(50, 78, "Swing"),
    G("Trk Out Swap"),
    C(0, 100, "Velocity"),
};

int roundToInt(float v)
{
    return static_cast<int>(v >= 0.0f ? v + 0.5f : v - 0.5f);
}

} // namespace

const DestInfo& destInfo(Dest d)
{
    const int i = static_cast<int>(d);
    return kDests[(i >= 0 && i < static_cast<int>(Dest::Count)) ? i : 0];
}

int continuousOffset(Dest d, float volts)
{
    const DestInfo& info = destInfo(d);
    if (info.kind != DestKind::Continuous)
        return 0;
    return roundToInt(volts / 5.0f * static_cast<float>(info.max - info.min));
}

int octaveSteps(float volts)
{
    return static_cast<int>(volts); // truncates toward zero: 0.9 V -> 0, -1.0 V -> -1
}

int rootShift(float volts)
{
    const int semis = roundToInt(volts * 12.0f);
    const int mag = semis < 0 ? -semis : semis;
    if (mag <= 12)
        return semis;
    const int folded = 12 + (mag % 12 == 0 ? 0 : mag % 12);
    return semis < 0 ? -folded : folded;
}

int scaleSteps(float volts)
{
    return static_cast<int>(volts);
}

} // namespace polix
