/**
 * CP303: a 303-style bass, after CyopStudio's SuperCollider synth for TidalCycles (`tb303`).
 *
 * One voice. Overlapping notes slide, and notes with a velocity from "Accent From" on are
 * accented, as on hardware that is played over MIDI. The sound itself is in tb303_dsp.h.
 *
 * Build: make -C synth-plugin-sdk, then copy build/CP303.psyn to /System/Synths/ on the SD card.
 */

#include "psyn/psyn_cpp_bridge.h"
#include "PolySynth/sdk/SynthVoiceSDK.h"

#include "tb303_dsp.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace polysynth
{

namespace
{

enum class Tb303ParamId : int
{
    kWave = 0,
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

    // For single steps, by macro. At the end, so that older patches still fit.
    kSlide,
    kAccentStep,
    kOctave,

    kGate,
};

constexpr float kGateMin = 5.0f; // percent of a sixteenth note
constexpr float kGateFull = 101.0f; // as long as the key is held
constexpr std::array<const char*, 2> kWaveNames = { "Saw", "Square" };
constexpr std::array<const char*, 2> kFilterNames = { "Ladder", "Diode" };
constexpr int kUnits = 8;

int whole(float value, int max)
{
    return std::clamp(static_cast<int>(std::lround(value)), 0, max);
}

} // namespace

class Tb303Voice : public sdk::CustomSynthVoice<Tb303Voice, Tb303ParamId>
{
  public:
    Tb303Voice() { playMode = PlayMode::kLegato; } // so that onNoteOn hears of overlaps

    bool isActive() final { return synth.active(); }

    void setPatch(std::shared_ptr<Patch> patch) override
    {
        ownPatch = patch.get();
        InstrumentVoice::setPatch(std::move(patch));
    }

    void onNoteOn(const InstrumentVoiceContext& /*ctx*/,
                  note_t note,
                  float velocity,
                  bool isLegatoStep) final
    {
        synth.noteOn(static_cast<float>(note), velocity * 127.0f > accentFrom - 0.5f, isLegatoStep);
    }

    void onNoteOff(const InstrumentVoiceContext& /*ctx*/, note_t /*note*/) final { synth.noteOff(); }

    void renderVoiceAudio(const InstrumentVoiceContext& ctx,
                          AudioBufferStereoRef outputBuffer) final
    {
        auto out = outputBuffer[0];
        synth.params.gateTime = gate < kGateFull ? gate * 0.01f * 15.0f / std::max(ctx.tempo, 20.0f) : 0.0f;
        synth.pitchBend = pitchBendSemitones;
        synth.render(out.data(), out.size());
        for (size_t i = 0; i < graph.size(); ++i)
        {
            graph[i] = out[i * out.size() / graph.size()];
        }
    }

    void renderVoiceAudio(const InstrumentVoiceContext& ctx,
                          [[maybe_unused]] std::optional<AudioBufferStereoRef> inputBuffer,
                          AudioBufferStereoRef outputBuffer,
                          std::span<AudioBufferRef> /*auxOutBuffer*/) final
    {
        renderVoiceAudio(ctx, outputBuffer);
    }

    void renderGraph(std::span<float> points) override
    {
        for (size_t i = 0; i < points.size(); ++i)
        {
            points[i] = std::clamp(graph[i * graph.size() / points.size()], -1.0f, 1.0f);
        }
    }

    static void randomizePatch(Patch& patch, uint32_t seed)
    {
        psyn::Rng rng(seed);
        auto set = [&](Tb303ParamId id, float val)
        { patch.setParamValue(*id, val, Patch::ParamChangeSource::kPatchAssign); };

        // Tune, Accent From, Gate Len, Unit and Volume stay as they are.
        set(Tb303ParamId::kWave, rng.chance(0.4f) ? 1.0f : 0.0f);
        set(Tb303ParamId::kSawCurve, rng.range(0.0f, 0.5f));
        set(Tb303ParamId::kSquareBias, rng.range(-0.5f, 0.5f));
        set(Tb303ParamId::kSquareSlope, rng.range(0.0f, 0.5f));
        set(Tb303ParamId::kFilterType, rng.chance(0.5f) ? 1.0f : 0.0f);
        set(Tb303ParamId::kCutoff, rng.expRange(80.0f, 2400.0f));
        set(Tb303ParamId::kResonance, rng.range(0.2f, 0.95f));
        set(Tb303ParamId::kFilterDrive, rng.expRange(0.7f, 7.0f));
        set(Tb303ParamId::kResonanceMax, rng.range(0.06f, 0.3f));
        set(Tb303ParamId::kEnvMod, rng.range(0.1f, 0.9f));
        set(Tb303ParamId::kDecay, rng.expRange(0.1f, 1.5f));
        set(Tb303ParamId::kAttack, rng.chance(0.8f) ? 0.004f : rng.range(0.0f, 0.05f));
        set(Tb303ParamId::kAccent, rng.range(0.3f, 1.0f));
        set(Tb303ParamId::kAccentBuild, rng.range(0.2f, 1.0f));
        set(Tb303ParamId::kSlideTime, rng.range(0.04f, 0.15f));
        set(Tb303ParamId::kDrive, rng.expRange(1.0f, 8.0f));
        set(Tb303ParamId::kAsymmetry, rng.range(0.0f, 0.6f));
        set(Tb303ParamId::kDrift, rng.range(0.1f, 0.8f));
        set(Tb303ParamId::kQuirk, rng.range(0.0f, 1.0f));
    }

    static void createMetadata(const Patch& /*patch*/, Patch::Metadata& metadata)
    {
        using namespace polysynth::sdk;
        using Id = Tb303ParamId;
        using Curve = Patch::Metadata::Param::Curve;

        metadata.params.resize(enumutil::EnumMax<Id>::value + 1);
        metadata.params.shrink_to_fit();
        if (paramHandlers.empty())
        {
            paramHandlers.resize(enumutil::EnumMax<Id>::value + 1);
        }
        ParamHelper<Tb303Voice> helper(metadata, paramHandlers);

        const auto seconds = [](const Patch&, Patch::paramvalue_t v)
        { return v < 0.1f ? fmt::format("{:.1f} ms", v * 1000.0f) : fmt::format("{:.2f} s", v); };
        const auto times = [](const Patch&, Patch::paramvalue_t v) { return fmt::format("{:.2f} x", v); };

        // The defaults are those of the SynthDef.
        const tb303::Params init;

        helper.addParam(*Id::kWave,
                        {
                          .displayName = "Wave",
                          .defaultValue = 0,
                          .minValue = 0,
                          .maxValue = 1,
                          .isEnum = true,
                          .midiCC = 20,
                          .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                          { return std::string(kWaveNames[whole(v, 1)]); },
                        },
                        [](auto& voice, auto val) { voice.synth.params.square = *val > 0.5f; });
        helper.addParam(*Id::kSawCurve,
                        {
                          .displayName = "Saw Curve",
                          .defaultValue = init.sawCurve,
                          .minValue = 0,
                          .maxValue = 0.5f,
                          .midiCC = 21,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.sawCurve = *val; });
        helper.addParam(*Id::kSquareBias,
                        {
                          .displayName = "Square Bias",
                          .defaultValue = init.sqBias,
                          .minValue = -0.5f,
                          .maxValue = 0.5f,
                          .midiCC = 22,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.sqBias = *val; });
        helper.addParam(*Id::kSquareSlope,
                        {
                          .displayName = "Square Slope",
                          .defaultValue = init.sqSlope,
                          .minValue = 0,
                          .maxValue = 0.5f,
                          .midiCC = 23,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.sqSlope = *val; });
        helper.addParam(*Id::kTune,
                        {
                          .displayName = "Tune",
                          .defaultValue = 0,
                          .minValue = -24,
                          .maxValue = 24,
                          .midiCC = 24,
                          .valueFormatter = createSemitoneFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.tune = std::round(*val); });

        helper.addParam(*Id::kFilterType,
                        {
                          .displayName = "Type",
                          .defaultValue = 0,
                          .minValue = 0,
                          .maxValue = 1,
                          .isEnum = true,
                          .midiCC = *MidiCCs::kFilterType,
                          .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                          { return std::string(kFilterNames[whole(v, 1)]); },
                        },
                        [](auto& voice, auto val) { voice.synth.params.diode = *val > 0.5f; });
        helper.addParam(*Id::kCutoff,
                        {
                          .displayName = "Cutoff",
                          .defaultValue = init.cutoff,
                          .minValue = 20.0f,
                          .maxValue = 10000.0f,
                          .editCurve = Curve::kExponentialSteep,
                          .midiCC = *MidiCCs::kFilterCutoff,
                          .valueFormatter = createFrequencyFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.cutoff = *val; });
        helper.addParam(*Id::kResonance,
                        {
                          .displayName = "Resonance",
                          .defaultValue = init.res,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = *MidiCCs::kFilterResonance,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.res = *val; });
        helper.addParam(*Id::kFilterDrive,
                        {
                          .displayName = "Diode Drive",
                          .defaultValue = init.filterDrive,
                          .minValue = 0.1f,
                          .maxValue = 10.0f,
                          .midiCC = 30,
                          .valueFormatter = times,
                        },
                        [](auto& voice, auto val) { voice.synth.params.filterDrive = *val; });
        helper.addParam(*Id::kResonanceMax,
                        {
                          .displayName = "Diode Res Limit",
                          .defaultValue = init.resMax,
                          .minValue = 0.03f,
                          .maxValue = 0.4f,
                          .midiCC = 31,
                          .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                          { return fmt::format("{:.2f}", v); },
                        },
                        [](auto& voice, auto val) { voice.synth.params.resMax = *val; });

        helper.addParam(*Id::kEnvMod,
                        {
                          .displayName = "Env Mod",
                          .defaultValue = init.envMod,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = *MidiCCs::kFilterEnvAmount,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.envMod = *val; });
        helper.addParam(*Id::kDecay,
                        {
                          .displayName = "Decay",
                          .defaultValue = init.decay,
                          .minValue = 0.02f,
                          .maxValue = 2.0f,
                          .midiCC = *MidiCCs::kFilterEnvDecay,
                          .valueFormatter = seconds,
                        },
                        [](auto& voice, auto val) { voice.synth.params.decay = *val; });
        helper.addParam(*Id::kAttack,
                        {
                          .displayName = "Attack",
                          .defaultValue = init.attack,
                          .minValue = 0,
                          .maxValue = 0.05f,
                          .midiCC = *MidiCCs::kFilterEnvAttack,
                          .valueFormatter = seconds,
                        },
                        [](auto& voice, auto val) { voice.synth.params.attack = *val; });

        helper.addParam(*Id::kAccent,
                        {
                          .displayName = "Accent",
                          .defaultValue = init.accent,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = 25,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.accent = *val; });
        helper.addParam(*Id::kAccentBuild,
                        {
                          .displayName = "Accent Build",
                          .defaultValue = init.accentBuild,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = 26,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.accentBuild = *val; });
        helper.addParam(*Id::kAccentFrom,
                        {
                          .displayName = "Accent From",
                          .defaultValue = 101,
                          .minValue = 1,
                          .maxValue = 128,
                          .midiCC = 87,
                          .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                          {
                              const int velocity = whole(v, 128);
                              return velocity > 127 ? std::string("Off")
                                                    : fmt::format("vel {}", velocity);
                          },
                        },
                        [](auto& voice, auto val) { voice.accentFrom = std::round(*val); });
        helper.addParam(*Id::kSlideTime,
                        {
                          .displayName = "Slide Time",
                          .defaultValue = init.slideTime,
                          .minValue = 0.001f,
                          .maxValue = 0.5f,
                          .midiCC = 27,
                          .valueFormatter = seconds,
                        },
                        [](auto& voice, auto val) { voice.synth.params.slideTime = *val; });

        helper.addParam(*Id::kDrive,
                        {
                          .displayName = "Drive",
                          .defaultValue = init.drive,
                          .minValue = 0.1f,
                          .maxValue = 10.0f,
                          .midiCC = 28,
                          .valueFormatter = times,
                        },
                        [](auto& voice, auto val) { voice.synth.params.drive = *val; });
        helper.addParam(*Id::kAsymmetry,
                        {
                          .displayName = "Asymmetry",
                          .defaultValue = init.asym,
                          .minValue = 0,
                          .maxValue = 0.6f,
                          .midiCC = 29,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.asym = *val; });

        helper.addParam(*Id::kDrift,
                        {
                          .displayName = "Drift",
                          .defaultValue = init.drift,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = *MidiCCs::kLfo1Frequency, // drawn as the drift of the screen
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.drift = *val; });
        helper.addParam(*Id::kQuirk,
                        {
                          .displayName = "Quirk",
                          .defaultValue = init.quirk,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = 85,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.quirk = *val; });
        helper.addParam(*Id::kUnit,
                        {
                          .displayName = "Unit",
                          .defaultValue = 0,
                          .minValue = 0,
                          .maxValue = kUnits - 1,
                          .isEnum = true,
                          .midiCC = 86,
                          .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                          { return fmt::format("No. {}", whole(v, kUnits - 1) + 1); },
                        },
                        [](auto& voice, auto val)
                        { voice.synth.params.unit = whole(*val, kUnits - 1); });
        helper.addParam(*Id::kVolume,
                        {
                          .displayName = "Volume",
                          .defaultValue = 1.0f,
                          .minValue = 0,
                          .maxValue = 2,
                          .midiCC = *MidiCCs::kVelocityVolume,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.synth.params.volume = *val; });

        const auto offOn = [](const Patch&, Patch::paramvalue_t v)
        { return std::string(v > 0.5f ? "On" : "Off"); };
        helper.addParam(*Id::kSlide,
                        {
                          .displayName = "Step Slide",
                          .defaultValue = 0,
                          .minValue = 0,
                          .maxValue = 1,
                          .isEnum = true,
                          .midiCC = 88,
                          .valueFormatter = offOn,
                        },
                        // The macro of a step has four equal ranges: nothing, tie, slide, and both. A
                        // patch that has it on slides, and doesn't tie every note.
                        [](auto& voice, auto val)
                        {
                            const bool always = voice.ownPatch != nullptr &&
                                                voice.ownPatch->getParamValue(*Id::kSlide).value_or(0.0f) > 0.5f;
                            const int range = always ? 2 : std::clamp(static_cast<int>(*val * 4.0f), 0, 3);
                            voice.synth.params.slide = range >= 2;
                            voice.synth.params.tie = range % 2 == 1;
                        });
        helper.addParam(*Id::kAccentStep,
                        {
                          .displayName = "Step Accent",
                          .defaultValue = 0,
                          .minValue = 0,
                          .maxValue = 1,
                          .isEnum = true,
                          .midiCC = 89,
                          .valueFormatter = offOn,
                        },
                        [](auto& voice, auto val) { voice.synth.params.accentStep = *val > 0.5f; });
        helper.addParam(*Id::kOctave,
                        {
                          .displayName = "Step Octave",
                          .defaultValue = 0,
                          .minValue = -2,
                          .maxValue = 2,
                          .isEnum = true,
                          .midiCC = 90,
                          .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                          { return fmt::format("{:+d} oct", static_cast<int>(std::lround(v))); },
                        },
                        [](auto& voice, auto val)
                        { voice.synth.params.octave = static_cast<int>(std::lround(*val)); });

        helper.addParam(*Id::kGate,
                        {
                          .displayName = "Gate Len",
                          .defaultValue = kGateFull,
                          .minValue = kGateMin,
                          .maxValue = kGateFull,
                          .midiCC = 91,
                          .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                          {
                              const float percent = std::round(v);
                              return percent < kGateFull ? fmt::format("{:.0f} %", percent) : std::string("Full");
                          },
                        },
                        [](auto& voice, auto val) { voice.gate = std::round(*val); });

        const auto params = [](std::initializer_list<Id> ids)
        {
            std::vector<EditorElement> elements;
            for (const Id id : ids)
            {
                elements.push_back({ .type = EditorElement::Type::kParam, .id = *id });
            }
            return elements;
        };
        metadata.layoutFlat.sections = {
            { .name = "Oscillator",
              .shortName = "Osc",
              .elements =
                params({ Id::kWave, Id::kTune, Id::kSawCurve, Id::kSquareBias, Id::kSquareSlope }) },
            { .name = "Filter",
              .shortName = "Filter",
              .elements = params({ Id::kFilterType,
                                   Id::kCutoff,
                                   Id::kResonance,
                                   Id::kFilterDrive,
                                   Id::kResonanceMax }) },
            { .name = "Filter Envelope",
              .shortName = "Env",
              .elements = params({ Id::kEnvMod, Id::kDecay, Id::kAttack }) },
            { .name = "Accent Modulation",
              .shortName = "Accent",
              .elements =
                params({ Id::kAccent,
                         Id::kAccentBuild,
                         Id::kAccentFrom,
                         Id::kSlideTime,
                         Id::kSlide,
                         Id::kAccentStep,
                         Id::kOctave }) },
            { .name = "Shaper",
              .shortName = "Drive",
              .elements = params({ Id::kDrive, Id::kAsymmetry }) },
            { .name = "Voice",
              .shortName = "Voice",
              .elements = params({ Id::kGate, Id::kDrift, Id::kQuirk, Id::kUnit, Id::kVolume }) },
        };
        metadata.layout23 = metadata.layoutFlat;

        // Three knobs, and what the steps of a pattern need. The last three switch: slide and accent
        // are on from 64, the octave goes by 32 (0, 32, 64, 96, 127).
        metadata.initDefaultMacros = [](auto& macros)
        {
            const auto knob = [&](int macro, const char* name, Id id, bool bipolar)
            {
                macros[macro] = Patch::Metadata::Macro{
                    .displayName = name,
                    .modifiers = { { *id, 1.0f } },
                    .bipolar = bipolar,
                };
            };
            knob(0, "Cutoff", Id::kCutoff, true);
            knob(1, "Resonance", Id::kResonance, true);
            knob(2, "Env Mod", Id::kEnvMod, true);
            knob(3, "Slide", Id::kSlide, false);
            knob(4, "Accent", Id::kAccentStep, false);
            knob(5, "Octave", Id::kOctave, true);
        };

        metadata.outputChannels = Patch::Metadata::OutputChannels::kMono;
        metadata.maxVoices = 1; // a slide needs the note before it in the same voice
    }

  private:
    tb303::Voice synth{ sdk::kSampleRate };
    const Patch* ownPatch = nullptr; // the voice's own reference keeps it
    float accentFrom = 101.0f;
    float gate = kGateFull;
    std::array<float, 64> graph{};
};

} // namespace polysynth

PSYN_REGISTER_CPP_VOICE(polysynth::Tb303Voice)
