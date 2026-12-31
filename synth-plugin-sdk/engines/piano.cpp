/**
 * CPiano: the piano of SuperDirt's `superpiano`, which is mda Piano. The sound is in piano_dsp.h.
 *
 * Its samples are in the plugin (piano_samples.bin), so there is nothing else to copy to the card.
 *
 * Build: make -C synth-plugin-sdk, then copy build/CPiano.psyn to /System/Synths/ on the SD card.
 */

#include "psyn/psyn_cpp_bridge.h"
#include "PolySynth/sdk/SynthVoiceSDK.h"

#include "piano_dsp.h"

#include <algorithm>
#include <array>
#include <cmath>

asm(R"(
    .section .rodata.pianoSamples, "a"
    .balign 4
    .global pianoSamples
    .type pianoSamples, %object
pianoSamples:
    .incbin "piano_samples.bin"
    .size pianoSamples, . - pianoSamples
    .balign 4
    .previous
)");
extern "C" const uint8_t pianoSamples[];

namespace polysynth
{

namespace
{

enum class PianoParamId : int
{
    kTune = 0,
    kDynamics,
    kVolume,
    kHardness,
    kHardnessVelocity,
    kTone,
    kToneVelocity,
    kDecay,
    kRelease,
    kPedal,
    kWidth,
    kFine,
    kRandom,
    kStretch,
};

constexpr float kLevel = 0.6f; // at a volume of 100 %

} // namespace

class PianoVoice : public sdk::CustomSynthVoice<PianoVoice, PianoParamId>
{
  public:
    bool isActive() final { return piano.active(); }

    void onNoteOn(const InstrumentVoiceContext& /*ctx*/,
                  note_t note,
                  float velocity,
                  bool /*isLegatoStep*/) final
    {
        // A key that is let go must not strike the one before it again.
        clearPreviousNotes();
        piano.noteOn(note, velocity * 127.0f);
    }

    void onNoteOff(const InstrumentVoiceContext& /*ctx*/, note_t /*note*/) final { piano.noteOff(); }

    void renderVoiceAudio(const InstrumentVoiceContext& /*ctx*/,
                          AudioBufferStereoRef outputBuffer) final
    {
        auto left = outputBuffer[0];
        auto right = outputBuffer[1];
        piano.pitchBend = pitchBendSemitones;
        piano.render(left.data(), right.data(), left.size());
        for (size_t i = 0; i < graph.size(); ++i)
        {
            const size_t at = i * left.size() / graph.size();
            graph[i] = left[at] + right[at];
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
        auto set = [&](PianoParamId id, float val)
        { patch.setParamValue(*id, val, Patch::ParamChangeSource::kPatchAssign); };

        // Tune, Fine, Volume and Pedal stay as they are.
        set(PianoParamId::kDynamics, rng.range(0.1f, 0.9f));
        set(PianoParamId::kHardness, rng.range(0.0f, 1.0f));
        set(PianoParamId::kHardnessVelocity, rng.range(0.0f, 1.0f));
        set(PianoParamId::kTone, rng.range(0.2f, 1.0f));
        set(PianoParamId::kToneVelocity, rng.range(0.0f, 0.8f));
        set(PianoParamId::kDecay, rng.range(0.0f, 1.0f));
        set(PianoParamId::kRelease, rng.range(0.0f, 1.0f));
        set(PianoParamId::kWidth, rng.range(0.0f, 1.0f));
        set(PianoParamId::kRandom, rng.chance(0.7f) ? rng.range(0.0f, 0.4f) : rng.range(0.4f, 1.0f));
        set(PianoParamId::kStretch, rng.range(0.2f, 0.8f));
    }

    static void createMetadata(const Patch& /*patch*/, Patch::Metadata& metadata)
    {
        using namespace polysynth::sdk;
        using Id = PianoParamId;

        metadata.params.resize(enumutil::EnumMax<Id>::value + 1);
        metadata.params.shrink_to_fit();
        if (paramHandlers.empty())
        {
            paramHandlers.resize(enumutil::EnumMax<Id>::value + 1);
        }
        ParamHelper<PianoVoice> helper(metadata, paramHandlers);

        const piano::Params init;

        helper.addParam(*Id::kTune,
                        {
                          .displayName = "Tune",
                          .defaultValue = 0,
                          .minValue = -24,
                          .maxValue = 24,
                          .midiCC = 24,
                          .valueFormatter = createSemitoneFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.tune = std::round(*val); });
        helper.addParam(*Id::kDynamics,
                        {
                          .displayName = "Dynamics",
                          .defaultValue = init.dynamics,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = 20,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.dynamics = *val; });
        helper.addParam(*Id::kVolume,
                        {
                          .displayName = "Volume",
                          .defaultValue = 1.0f,
                          .minValue = 0,
                          .maxValue = 2,
                          .midiCC = *MidiCCs::kVelocityVolume,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.volume = *val * kLevel; });
        helper.addParam(*Id::kHardness,
                        {
                          .displayName = "Hardness",
                          .defaultValue = init.hardness,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = 21,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.hardness = *val; });
        helper.addParam(*Id::kHardnessVelocity,
                        {
                          .displayName = "Vel Hardness",
                          .defaultValue = init.hardnessVelocity,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = 22,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.hardnessVelocity = *val; });
        helper.addParam(*Id::kTone,
                        {
                          .displayName = "Tone",
                          .defaultValue = init.tone,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = *MidiCCs::kFilterCutoff,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.tone = *val; });
        helper.addParam(*Id::kToneVelocity,
                        {
                          .displayName = "Vel Tone",
                          .defaultValue = init.toneVelocity,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = *MidiCCs::kFilterEnvAmount,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.toneVelocity = *val; });
        helper.addParam(*Id::kDecay,
                        {
                          .displayName = "Decay",
                          .defaultValue = init.decay,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = *MidiCCs::kAmpEnvDecay,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.decay = *val; });
        helper.addParam(*Id::kRelease,
                        {
                          .displayName = "Release",
                          .defaultValue = init.release,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = *MidiCCs::kAmpEnvRelease,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.release = *val; });
        helper.addParam(*Id::kPedal,
                        {
                          .displayName = "Pedal",
                          .defaultValue = 0,
                          .minValue = 0,
                          .maxValue = 1,
                          .isEnum = true,
                          .midiCC = 64,
                          .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                          { return std::string(v > 0.5f ? "On" : "Off"); },
                        },
                        [](auto& voice, auto val) { voice.piano.params.pedal = *val > 0.5f; });
        helper.addParam(*Id::kWidth,
                        {
                          .displayName = "Width",
                          .defaultValue = init.width,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = 23,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.width = *val; });
        helper.addParam(*Id::kFine,
                        {
                          .displayName = "Fine",
                          .defaultValue = 0,
                          .minValue = -0.5f,
                          .maxValue = 0.5f,
                          .midiCC = 25,
                          .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                          { return fmt::format("{:+.0f} ct", v * 100.0f); },
                        },
                        [](auto& voice, auto val) { voice.piano.params.fine = *val; });
        helper.addParam(*Id::kRandom,
                        {
                          .displayName = "Random",
                          .defaultValue = init.random,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = 26,
                          .valueFormatter = createPercentFormatter(),
                        },
                        [](auto& voice, auto val) { voice.piano.params.random = *val; });
        helper.addParam(*Id::kStretch,
                        {
                          .displayName = "Stretch",
                          .defaultValue = init.stretch,
                          .minValue = 0,
                          .maxValue = 1,
                          .midiCC = 27,
                          .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                          { return fmt::format("{:+.0f}%", (v - 0.5f) * 200.0f); },
                        },
                        [](auto& voice, auto val) { voice.piano.params.stretch = *val; });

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
            { .name = "Piano",
              .shortName = "Piano",
              .elements = params({ Id::kTune, Id::kVolume }) },
            { .name = "Hammer",
              .shortName = "Hammer",
              .elements = params({ Id::kHardness, Id::kHardnessVelocity, Id::kDynamics }) },
            { .name = "Tone",
              .shortName = "Tone",
              .elements = params({ Id::kTone, Id::kToneVelocity }) },
            { .name = "Strings",
              .shortName = "Strings",
              .elements = params({ Id::kDecay, Id::kRelease, Id::kPedal }) },
            { .name = "Stereo", .shortName = "Stereo", .elements = params({ Id::kWidth }) },
            { .name = "Tuning",
              .shortName = "Tuning",
              .elements = params({ Id::kFine, Id::kRandom, Id::kStretch }) },
        };
        metadata.layout23 = metadata.layoutFlat;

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
            knob(0, "Tone", Id::kTone, true);
            knob(1, "Hardness", Id::kHardness, true);
            knob(2, "Decay", Id::kDecay, true);
            knob(3, "Release", Id::kRelease, true);
            knob(4, "Width", Id::kWidth, true);
            knob(5, "Pedal", Id::kPedal, false); // on from 64
        };

        metadata.outputChannels = Patch::Metadata::OutputChannels::kStereo;
        metadata.maxVoices = 8;
    }

  private:
    piano::Voice piano{ sdk::kSampleRate, pianoSamples };
    std::array<float, 64> graph{};
};

} // namespace polysynth

PSYN_REGISTER_CPP_VOICE(polysynth::PianoVoice)
