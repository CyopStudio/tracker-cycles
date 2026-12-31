#pragma once
// What the synth screen shows of a patch: its oscillator, filter, envelopes and LFOs, or its drums.
// Engines don't say which parameter is which, so this goes by their CC numbers (cutoff is on 74 in
// all of them) and by the names in the patch editor's layout. An engine that has something else
// there shows less; the parameter list has everything.
#ifdef FEATURE_SYNTH
#include "PolySynth/Patch.h"

#include <array>
#include <cstdint>

struct SynthPatchView
{
    static constexpr int kEnvelopes = 3;
    static constexpr int kLfos = 2;
    static constexpr int kDrums = 6;
    static constexpr int kWaves = 5;
    static constexpr int kNoParam = -1;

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
        kSpots = kDrumSpots + 3 * kDrums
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
    uint32_t signature = 0; // the same as before = nothing to draw again

    void read(const polysynth::Patch& patch);
    // Looks for the parameters. read() does so too when the patch is another engine's, but it can't
    // tell that a plugin was replaced by a new version.
    void find(const polysynth::Patch& patch);

    // The parameter there, or kNoParam.
    [[nodiscard]] int paramAt(int spot) const;
    // Where the parameter is, or kNoSpot.
    [[nodiscard]] int spotOf(int param) const;

    // In steps of a hundredth, from one name of a list to the next, or by semitones.
    static void change(polysynth::Patch& patch, int param, int steps);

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
    int foundType = -1; // the engine, and how many parameters it has
    int foundParams = 0;
    int filterType = kNoParam;
    int filterMorph = kNoParam;
    std::array<EnvelopeParams, kEnvelopes> envelopeParams;
    std::array<LfoParams, kLfos> lfoParams;
    std::array<DrumParams, kDrums> drumParams;
};

inline int SynthPatchView::paramAt(int spot) const
{
    if (spot < kWaveSpots || spot >= kSpots)
    {
        return kNoParam;
    }
    if (spot < kTypeSpot)
    {
        return waves[spot - kWaveSpots].value.param;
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

inline int SynthPatchView::spotOf(int param) const
{
    for (int spot = 0; param >= 0 && spot < kSpots; spot++)
    {
        if (paramAt(spot) == param)
        {
            return spot;
        }
    }
    return kNoSpot;
}
#endif
