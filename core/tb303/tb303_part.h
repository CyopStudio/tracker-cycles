#pragma once

// The TB303 as an instrument: its parameters, the notes and controllers it gets, and its patches.
// Nothing of the firmware in here, so that core/tb303/tests runs it on a PC. The parameters, their
// ranges, controller numbers and the patch files are those of the TB303 engine for the Tracker Mini
// and Tracker+ (synth-plugin-sdk/engines/tb303.cpp).

#include "tb303_dsp.h"

#include <cstddef>
#include <cstdint>

namespace tb303
{

// In the order of the patch files.
enum ParamId : uint8_t
{
    kWave,
    kTune,
    kSawCurve,
    kSquareBias,
    kSquareSlope,
    kFilterType,
    kCutoff,
    kResonance,
    kFilterDrive,
    kResonanceMax,
    kEnvMod,
    kDecay,
    kAttack,
    kAccent,
    kAccentBuild,
    kAccentFrom,
    kSlideTime,
    kDrive,
    kAsymmetry,
    kDrift,
    kQuirk,
    kUnit,
    kVolume,
    kStepSlide,
    kStepAccent,
    kStepOctave,

    kParamCount,
    kOldParamCount = kStepSlide, // patches from before the three for steps
};

struct ParamInfo
{
    enum Unit : uint8_t
    {
        kPercent,
        kWaveName,
        kFilterName,
        kSemitones,
        kHertz,
        kTimes,
        kPlain,
        kSeconds,
        kVelocity,
        kNumber,
        kOnOff,
        kOctaves,
    };

    const char* name;
    float min;
    float max;
    float init;
    uint8_t cc;
    Unit unit;

    bool whole() const
    {
        return unit == kWaveName || unit == kFilterName || unit == kSemitones || unit == kVelocity ||
               unit == kNumber || unit == kOnOff || unit == kOctaves;
    }
};

const ParamInfo& paramInfo(int id);
// Between 0 and 1, as a knob turns; the cutoff goes exponentially.
float toKnob(int id, float value);
float fromKnob(int id, float knob);
void formatParam(int id, float value, char* text, size_t size);
float dbToAmplitude(float db);

struct Preset
{
    const char* name;
    float values[kParamCount];
};
extern const Preset kPresets[];
extern const int kPresetCount;

constexpr int kMacroCount = 6;
constexpr int kMacroCc = 102;

// Whether the slide effect of a step (macro 4) ties its note to what follows, past the gate length:
// around 32, or around 96 together with a slide, which starts at 64.
constexpr bool stepTies(int value)
{
    return (value >= 16 && value < 64) || (value >= 80 && value < 112);
}
constexpr size_t kPatchMaxSize = 1024;

struct Patch
{
    float values[kParamCount];
    int typeId = 0; // which engine wrote it, on a Tracker with several; kept as it is
};
// False if it isn't a patch of the TB303. `patch` is only changed when it is.
bool readPatch(const uint8_t* data, size_t size, Patch& patch);
size_t writePatch(const Patch& patch, uint8_t* data, size_t size); // 0 if it doesn't fit

class Part
{
  public:
    explicit Part(float sampleRate);

    float param(int id) const { return patch.values[id]; }
    void setParam(int id, float value); // brought into its range
    const Patch& getPatch() const { return patch; }
    void setPatch(const Patch& patch);

    void noteOn(uint8_t note, uint8_t velocity);
    void noteOff(uint8_t note);
    void allNotesOff();
    void controlChange(uint8_t cc, uint8_t value);
    void pitchBend(int value); // -8192..8191, two semitones each way

    bool active() const { return voice.active(); }
    void render(float* out, size_t length) { voice.render(out, length); }

  private:
    struct Held
    {
        uint8_t note;
        bool accent;
    };
    static constexpr int kMaxHeld = 8;

    void apply(int id);

    Voice voice;
    Patch patch;
    float macro[kMacroCount] = {};
    float accentFrom = 101.0f;
    Held held[kMaxHeld] = {};
    int heldCount = 0;
};

} // namespace tb303
