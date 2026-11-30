// tracker-polix engine: modulation destinations (AUX X/Y/Z and MOD lanes, manual p.143,
// 154-163) and how a voltage turns into a parameter change.
//
// AUX inputs and MOD lanes *offset* the programmed value: +-5 V spans the destination's whole
// range. Gate destinations switch above 1.5 V; trigger destinations act on the rising edge.
// CTRL knobs are not handled here: unipolar CTRL destinations set the stored parameter directly
// (the host writes the preset), and bipolar ones are fed in as an offset like AUX.
#pragma once
#include "polix_types.h"

namespace polix
{

enum class Dest : uint8_t
{
    None,
    Accumulate,   // gate: accumulation only while high (if assigned)
    AccumReverse, // gate: the accumulated offset plays negated (+ becomes -) while high
    AccumInvert,  // gate: amounts change sign
    AccumMode,    // gate: toggles Stage/Track
    AccumPolar,   // gate: toggles Unipolar/Bipolar
    AccumReset,   // trigger
    BpmInt,       // host
    ClockInDiv,
    Direction,    // gate: reverse
    GateLength,
    GateScale,
    Loopy,        // gate (phase 6)
    LoopyPulses,  // (phase 6)
    LoopyOffset,  // (phase 6)
    Mute,         // gate: toggles mute while high
    Octave,       // 1 octave per volt (steps)
    PitchOffset,  // 1V/oct, unquantized
    PitchPost,    // 1V/oct, whole semitones after the quantizer
    PitchPre,     // 1V/oct before the quantizer
    PlayOrder,
    Probability,
    PulseCount,
    PulseDiv,
    PulsesLen,
    Ratchet,
    Reset,        // trigger
    Root,         // 1V/oct
    ScaleUser,    // 1 scale per volt within the locked user bank
    SkipInvert,   // gate (resets the track when it changes)
    Slide,        // gate: every stage slides
    SlideAmount,
    SliderInvert, // gate
    SliderRange,
    StagesLen,
    StageOffset,
    Swing,
    TrkOutSwap,   // gate (output layer)
    Velocity,
    Count
};

enum class DestKind : uint8_t
{
    Continuous, // linear: +-5 V = +-(max - min)
    Gate,
    Trigger,
    Special, // pitch / octave / root / scale / BPM: own conversion
};

struct DestInfo
{
    DestKind kind;
    int16_t min;
    int16_t max;
    const char* name;
};

const DestInfo& destInfo(Dest d);

// Integer offset for a continuous destination: round(volts / 5 * (max - min)).
int continuousOffset(Dest d, float volts);
// Gate threshold (manual: at least 1.5 V).
inline bool gateHigh(float volts)
{
    return volts >= 1.5f;
}
// Octave: one step per whole volt (interim voltages don't change octaves).
int octaveSteps(float volts);
// Root: 1V/oct in semitones; beyond an octave only the pitch name counts (1 V and 3 V both
// give +12).
int rootShift(float volts);
// Scale (User): one scale per whole volt.
int scaleSteps(float volts);

// Per-track sum of all modulation routed to that track.
struct ModBus
{
    float volts[static_cast<int>(Dest::Count)] = {};
    uint64_t assigned = 0; // bit per Dest: at least one source routed

    void clear()
    {
        for (float& v : volts)
            v = 0.0f;
        assigned = 0;
    }
    void add(Dest d, float v)
    {
        volts[static_cast<int>(d)] += v;
        assigned |= (1ull << static_cast<int>(d));
    }
    float get(Dest d) const { return volts[static_cast<int>(d)]; }
    bool isAssigned(Dest d) const { return (assigned >> static_cast<int>(d)) & 1ull; }
    bool gate(Dest d) const { return gateHigh(get(d)); }
    int offset(Dest d) const { return continuousOffset(d, get(d)); }
};

} // namespace polix
