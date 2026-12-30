#pragma once
// What the synth module's screen shows of a slot's patch: its filter, envelopes and LFOs, or its
// drums. Engines don't say which parameter is which, so this goes by their CC numbers (cutoff is on
// 74 in all of them) and by the names in the patch editor's layout. SYNTH_MODULE images only.
#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "SynthModule.h"

#include <array>

struct SynthModuleView
{
    static constexpr int kEnvelopes = 3;
    static constexpr int kLfos = 2;
    static constexpr int kDrums = 6;
    static constexpr int kWaves = 5;
    static constexpr int kNoParam = -1;

    // A 303 has no envelopes with a sustain and no LFO. It shows these, in four panels.
    static constexpr int kAttack = 0;
    static constexpr int kDecay = 1;
    static constexpr int kAccent = 2;
    static constexpr int kAccentBuild = 3;
    static constexpr int kAccentFrom = 4;
    static constexpr int kSlideTime = 5;
    static constexpr int kDrive = 6;
    static constexpr int kAsymmetry = 7;
    static constexpr int kDiodeDrive = 8;
    static constexpr int kDiodeLimit = 9;
    static constexpr int kUnit = 10;
    static constexpr int kQuirk = 11;
    static constexpr int kDrift = 12;
    // Nor has the piano, which shows these.
    static constexpr int kStringDecay = 0;
    static constexpr int kStringRelease = 1;
    static constexpr int kPedal = 2;
    static constexpr int kHardness = 3;
    static constexpr int kHardnessVelocity = 4;
    static constexpr int kDynamics = 5;
    static constexpr int kWidth = 6;
    static constexpr int kFine = 7;
    static constexpr int kRandomTune = 8;
    static constexpr int kStretch = 9;
    static constexpr int kPanelValues = 13; // the most of them

    // The places on the screen that the cursor can go to, some of which an engine may not have.
    enum Spot
    {
        kNoSpot = -1,
        kWaveSpots = 0, // the first parameters of its oscillators
        kTypeSpot = kWaveSpots + kWaves,
        kCutoffSpot,
        kResonanceSpot,
        kFilterEnvSpot,
        kReverbSpot, // these three are the synth's, not the patch's
        kDelaySpot,
        kLevelSpot,
        kEnvelopeSpots,                                  // attack, decay, sustain, release
        kLfoSpots = kEnvelopeSpots + 4 * kEnvelopes,     // wave, rate
        kDrumSpots = kLfoSpots + 2 * kLfos,              // level, reverb, delay
        kPanelSpots = kDrumSpots + 3 * kDrums,
        kSpots = kPanelSpots + kPanelValues
    };

    struct Value
    {
        int param = kNoParam;
        float position = 0; // 0..1, as the patch editor's bar
        char text[14] = {};
    };
    enum class FilterType : uint8_t
    {
        kLowPass,
        kHighPass,
        kBandPass,
        kNotch,
        kGentle, // a low-pass of 6 dB per octave
    };
    struct Filter
    {
        Value cutoff;
        Value resonance;
        Value envelope; // how much of it
        char name[14] = {};
        FilterType type = FilterType::kLowPass;
        bool steep = true; // 24 dB per octave
        float hz = 0;
        float amount = 0; // of resonance, 0..1
    };
    struct Oscillator
    {
        char name[14] = {};
        Value value;
    };
    struct Envelope
    {
        bool shown = false;
        char name[14] = {};
        float attack = 0; // seconds
        float decay = 0;
        float sustain = 0; // 0..1
        float release = 0;
    };
    enum class Wave : uint8_t
    {
        kTriangle,
        kSine,
        kRampUp,
        kRampDown,
        kSquare,
        kRandom,
    };
    struct Lfo
    {
        bool shown = false;
        char name[14] = {};
        char rate[14] = {};
        char shape[14] = {}; // the wave's name
        Wave wave = Wave::kSine;
        float hz = 0; // 0 = not known
        float depth = 1;
    };
    struct Drum
    {
        char name[8] = {};
        float level = 0; // 0..1
        float delay = 0;
        float reverb = 0;
    };

    std::array<Oscillator, kWaves> waves; // without a param from the first that isn't there
    Filter filter;
    std::array<Envelope, kEnvelopes> envelopes;
    std::array<Lfo, kLfos> lfos;
    std::array<Drum, kDrums> drums;
    int drumCount = 0;
    enum class Own : uint8_t
    {
        kNone,
        kAcid, // a 303
        kPiano,
    };
    Own own = Own::kNone; // whose panels it shows in place of envelopes and LFOs
    std::array<Value, kPanelValues> panelValues;
    std::array<float, kPanelValues> panelNumbers{};
    uint32_t signature = 0; // the same as before = nothing to draw again

    // The patch stays as it is, but its parameters may change at any time.
    void read(const SynthModule& module, int slot);

    // The parameter there, or kNoParam.
    [[nodiscard]] int paramAt(int spot) const;

    // The first place in the last of its own panels, which is where the LFOs are.
    [[nodiscard]] int lastPanel() const { return kPanelSpots + (own == Own::kPiano ? kFine : kUnit); }

  private:
    struct EnvelopeParams
    {
        std::array<int, 4> ids = { kNoParam, kNoParam, kNoParam, kNoParam };
    };
    struct LfoParams
    {
        int rate = kNoParam;
        int wave = kNoParam;
        int depth = kNoParam;
    };
    struct DrumParams
    {
        int level = kNoParam;
        int delay = kNoParam;
        int reverb = kNoParam;
    };
    void find(const polysynth::Patch& patch);

    int foundSlot = -1;
    uint32_t foundGeneration = 0;
    int filterType = kNoParam;
    int filterMorph = kNoParam;
    std::array<EnvelopeParams, kEnvelopes> envelopeParams;
    std::array<LfoParams, kLfos> lfoParams;
    std::array<DrumParams, kDrums> drumParams;
};

// Here, so that the pictures can be drawn without the module.
inline int SynthModuleView::paramAt(int spot) const
{
    if (spot < kWaveSpots || spot >= kSpots)
    {
        return kNoParam;
    }
    if (spot < kTypeSpot)
    {
        return waves[spot - kWaveSpots].value.param;
    }
    if (spot >= kPanelSpots)
    {
        return panelValues[spot - kPanelSpots].param;
    }
    if (spot >= kDrumSpots)
    {
        const int drum = (spot - kDrumSpots) / 3;
        const auto& params = drumParams[drum];
        const int which = (spot - kDrumSpots) % 3;
        return drum >= drumCount ? kNoParam
               : which == 0      ? params.level
               : which == 1      ? params.reverb
                                 : params.delay;
    }
    if (spot >= kLfoSpots)
    {
        const auto& params = lfoParams[(spot - kLfoSpots) / 2];
        return (spot - kLfoSpots) % 2 == 1 ? params.rate
               : params.wave >= 0          ? params.wave
                                           : params.depth;
    }
    if (spot >= kEnvelopeSpots)
    {
        const int envelope = (spot - kEnvelopeSpots) / 4;
        return envelopes[envelope].shown ? envelopeParams[envelope].ids[(spot - kEnvelopeSpots) % 4]
                                         : kNoParam;
    }
    switch (spot)
    {
        case kTypeSpot: return filterType >= 0 ? filterType : filterMorph;
        case kCutoffSpot: return filter.cutoff.param;
        case kResonanceSpot: return filter.resonance.param;
        case kFilterEnvSpot: return filter.envelope.param;
        default: return kNoParam;
    }
}
#endif
