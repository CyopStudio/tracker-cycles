// tracker-polix engine: preset data model (what a Metropolix preset stores, manual p.107,
// 169-171). Plain data, fixed size, no pointers, so it can be saved to SD as-is (with a
// header and version, phase 7).
#pragma once
#include "polix_accum.h"
#include "polix_ctrl.h"
#include "polix_mod.h"
#include "polix_types.h"

namespace polix
{

static constexpr int kNoteTracks = 2;
static constexpr int kModLanes = 8;
static constexpr int kAuxInputs = 3;

// Stage GATE override (EDIT + GATE): -1 = none ("--"), 0 = Rest, 1..99 %, 100 = hold.
static constexpr int8_t kGateOverrideNone = -1;
static constexpr int8_t kGateOverrideRest = 0;

struct StageData
{
    bool slide = false;
    bool skip = false;
    int8_t pitchOverride = -1;          // semitones above C0 (0..60) or -1
    int8_t gateOverride = kGateOverrideNone;
    uint8_t ratchets = 1;               // 1..8
    uint8_t probability = 100;          // 0..100
    ProbTarget probTarget = ProbTarget::Stage;
    int8_t accumAmount = 0;             // scale degrees
    AccumTrigger accumTrigger = AccumTrigger::Stage;
    int16_t cvMillivolts = 0;           // -5000..5000 (0..5000 unipolar); Gate Toggle: > 0 = high
    Ramp cvRamp = Ramp::Step;
    uint8_t velocity = 0;               // tracker-polix extra lane: 0 = "--" (track Velocity), else 1..127
};

struct TrackData
{
    // ORDER / LEN / DIV
    Order order = Order::Linear;
    Direction direction = Direction::Forward;
    uint8_t stages = kStages;
    uint8_t offset = 0;
    uint8_t pulses = 0; // 0 = Auto
    uint8_t clockDiv = 1;
    uint8_t pulseDiv = 1;
    // SWING / SLIDE TIME / GATE
    uint8_t swing = 50; // 50..78
    uint8_t slideAmount = 0;
    SlideType slideType = SlideType::Analog;
    uint8_t gateLength = 50; // 1..99, 100 = Hold
    uint8_t gateScale = 100; // 0..100
    // Track Menu
    int8_t transpose = 0;
    uint8_t sliderOctaves = 2;
    bool sliderInverted = false;
    uint8_t pulseCountOverride = 0; // 0 = Switch, else 1..8
    GateTypeSource gateTypeSource = GateTypeSource::Switch;
    bool gateStretch = false;
    RatchetMode ratchetMode = RatchetMode::Pulse;
    bool restPitchUpdate = false; // Rest Pitch: false = Hold, true = Update
    bool globalReset = true;
    VelocitySource velocity = VelocitySource::Fixed100;
    // Accumulator options (LIM) and CV TYPE
    AccumLimits accum;
    AccumMode accumMode = AccumMode::Stage;
    AccumReset accumReset = AccumReset::Auto;
    CvType cvType = CvType::Bipolar;
    bool muted = false;
    StageData stage[kStages];
};

struct ModLaneData
{
    Dest dest = Dest::None;
    uint8_t assign = 0x1; // bit 0 = TRK 1, bit 1 = TRK 2
    Order order = Order::Linear;
    Direction direction = Direction::Forward;
    uint8_t stages = kStages;
    uint8_t offset = 0;
    uint8_t pulses = 0;
    uint8_t clockDiv = 1;
    CvType cvType = CvType::Bipolar;
    bool muted = false;
    int16_t millivolts[kStages] = {};
    uint8_t rampMask = 0; // bit s: stage s ramps from the previous value
    uint8_t gateMask = 0; // gate destinations: bit s = high during stage s
};

// LOOPY settings (manual p.40), saved with the preset.
struct LoopySettings
{
    uint8_t pulses = 0;  // LOOP PULSES: 0 = Auto, 1..64
    bool both = false;   // LOOP TARGET: false = current track, true = TRK 1+2
};

struct Panel
{
    uint16_t slider[kStages] = { 0, 0, 0, 0, 0, 0, 0, 0 }; // 0..1023
    uint8_t pulseCount[kStages] = { 1, 1, 1, 1, 1, 1, 1, 1 };
    GateType gateType[kStages] = { GateType::Multi, GateType::Multi, GateType::Multi, GateType::Multi,
                                   GateType::Multi, GateType::Multi, GateType::Multi, GateType::Multi };
};

struct Preset
{
    Panel panel;
    TrackData track[kNoteTracks];
    ModLaneData lane[kModLanes];
    uint8_t scaleIndex = 0; // 0..48 factory, 49..148 user
    uint8_t root = 0;       // pitch class (factory scales; user scales carry their own root)
    uint16_t totalPulses = 0; // 0 = "--"
    // Modulation matrix (phase 5): CTRL knobs, AUX X/Y/Z routing, OUT A/B.
    CtrlData ctrl[2] = { { CtrlParam::GateLength, 0x3, kCtrlNoon }, { CtrlParam::SlideAmount, 0x3, kCtrlNoon } };
    AuxData aux[kAuxInputs];
    OutData out[2] = { { OutType::Cv, 0 }, { OutType::FirstPulse, 0 } };
    LoopySettings loopy;
};

struct UserScale
{
    uint16_t mask = 0x0FFF;
    uint8_t root = 0;
};

// Global settings that are not part of a preset (SETUP menu, user scales).
struct GlobalSettings
{
    int8_t bottomPitch = -1; // -1 = ROOT, else pitch class 0..11
    UserScale userScale[100];
    int8_t lockedUserScale = -1; // index into userScale used as 0 V for Scale (User), -1 = none
    // Preset loading (phase 7, manual p.108 / SETUP): LoadDelay (0 Instant, 1 Queue Pulses,
    // 2 Total Pulses) and Queue Pulses (0 = "--", 1..4096).
    uint8_t loadDelay = 0;
    uint16_t queuePulses = 16;
};

} // namespace polix
