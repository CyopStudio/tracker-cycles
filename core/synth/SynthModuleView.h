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
    static constexpr int kNoParam = -1;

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
        char name[14] = {};
        FilterType type = FilterType::kLowPass;
        bool steep = true; // 24 dB per octave
        float hz = 0;
        float amount = 0; // of resonance, 0..1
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

    Filter filter;
    std::array<Envelope, kEnvelopes> envelopes;
    std::array<Lfo, kLfos> lfos;
    std::array<Drum, kDrums> drums;
    int drumCount = 0;
    uint32_t signature = 0; // the same as before = nothing to draw again

    // The patch stays as it is, but its parameters may change at any time.
    void read(const SynthModule& module, int slot);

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
#endif
