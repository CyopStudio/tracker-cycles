// tracker-polix engine: CTRL 1/2 knobs (manual p.146-153) and the OUT A/B assignments
// (p.115-118).
//
// A knob position is 0..127 (64 = noon). Three kinds of CTRL parameter:
//  * Unipolar: the knob *sets* the stored parameter directly (min fully CCW, max fully CW),
//    as if the parameter had its own knob. applyCtrl() writes the preset when the knob moves.
//  * Bipolar (±): noon = the programmed value; the knob offsets it like an AUX input
//    (fully CW = +5 V). Fed into the modulation bus by the engine every pulse.
//  * Tri-state (Accum Dir, Accum Polar): CCW / noon / CW positions.
#pragma once
#include "polix_mod.h"
#include "polix_types.h"

namespace polix
{

struct Preset;

enum class CtrlParam : uint8_t
{
    None,
    AccumDir,    // tri-state: CW accumulate, noon freeze, CCW reverse (accumulated values mirrored)
    AccumMode,   // CCW Stage, CW Track
    AccumPolar,  // tri-state: CW Unipolar, noon Bipolar, CCW Unipolar + inverted amounts
    BpmInt,      // host (not wired yet: the tracker owns the tempo)
    ClockDivIn,
    DirectionPm,
    GateLength,
    GateScale,
    OctavePm,
    PitchOffsetPm,
    PitchPostPm,
    PitchPrePm,
    PlayOrder,
    ProbPm,
    PulseCountPm,
    PulseDiv,
    PulsesLen,
    RatchetPm,
    RootPm,
    ScaleUserPm,
    SkipInvertPm,
    SlideAmount,
    SliderInvertPm,
    SliderRange,
    StagesLen,
    StagesOffset,
    Swing,
    TrkOutSwapPm,
    VelocityPm,
    Count
};

enum class CtrlKind : uint8_t
{
    None,
    Unipolar,
    Bipolar,
    TriState,
};

static constexpr uint8_t kCtrlNoon = 64;

struct CtrlData
{
    CtrlParam param = CtrlParam::None;
    uint8_t assign = 0x1; // bit 0 = TRK 1, bit 1 = TRK 2
    uint8_t value = kCtrlNoon; // knob position 0..127
};

const char* ctrlName(CtrlParam c);
CtrlKind ctrlKind(CtrlParam c);
// Bipolar parameters: the modulation destination they offset.
Dest ctrlDest(CtrlParam c);
// Knob position as volts: -5 V fully CCW, 0 V at noon, +5 V fully CW.
float ctrlVolts(uint8_t value);
// Tri-state position: -1 CCW, 0 noon (56..71), +1 CW.
int ctrlZone(uint8_t value);
// Unipolar / tri-state parameters: write the knob position into the preset on the
// assigned tracks (call when the knob moves).
void applyCtrl(Preset& p, int knob);

// OUT A / OUT B signal types (manual p.115-117).
enum class OutType : uint8_t
{
    Ctrl1Bi,
    Ctrl1Uni,
    Ctrl2Bi,
    Ctrl2Uni,
    Cv,
    FirstPulse,
    LastPulse,
    ModClock,
    Mod,
    NewStage,
    Reset,
    Root,
    Run,
    Slider05,
    SliderRange,
    Velocity,
    ModTrigs,
    Count
};

enum class OutSource : uint8_t
{
    Global, // Ctrl, Run, Reset
    Track,  // source 0..1
    Lane,   // source 0..7
};

struct OutData
{
    OutType type = OutType::Cv;
    uint8_t source = 0; // track 0..1 or lane 0..7 (see outSource)
};

const char* outTypeName(OutType t);
OutSource outSource(OutType t);
bool outIsTrigger(OutType t); // a 5 ms trigger (sent as CC 127/0 or a short note)
bool outIsGate(OutType t);    // a gate (Run)

// AUX X/Y/Z routing (saved with the preset, manual p.154): destination, tracks and the
// attenuverter (-100..+100 %).
struct AuxData
{
    Dest dest = Dest::None;
    uint8_t assign = 0x1;
    int8_t amount = 100;
};

} // namespace polix
