/**
 * DX7: six operators, with the settings of Yamaha's DX7 and its voice banks (see tools/dx7_banks.html).
 * Its algorithm 33 is free modulation: each operator modulates any other, as in SuperDirt's `superfm`.
 * The sound is in dx7_dsp.h.
 *
 * The parameters' numbers are those of a DX7's voice data, operator 6 first, and then our own.
 *
 * Build: make -C synth-plugin-sdk, then copy build/DX7.psyn to /System/Synths/ on the SD card.
 */

#include "psyn/psyn_cpp_bridge.h"
#include "PolySynth/sdk/SynthVoiceSDK.h"

#include "dx7_dsp.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace polysynth
{

// The first ones are dx7::Setting.
enum class Dx7ParamId : int
{
    kVolume = dx7::kVoiceSettings,
    kFm,
    kAttack,
    kDecay,
    kRelease,
    kModulation, // from operator 1 to 1, 2 to 1, ... 6 to 6
    kOut = kModulation + dx7::kOps * dx7::kOps,
    kCount = kOut + dx7::kOps
};

constexpr int kParams = static_cast<int>(Dx7ParamId::kCount);

} // namespace polysynth

// The SDK finds the last value of an enum by trying them, up to 128.
template<>
struct enumutil::EnumMax<polysynth::Dx7ParamId>
{
    static constexpr int value = polysynth::kParams - 1;
};

namespace polysynth
{

namespace
{

constexpr float kLevel = 1.0f; // at a volume of 100 %

// `op` is 0 for operator 1.
constexpr int opParam(int op, int setting)
{
    return (dx7::kOps - 1 - op) * dx7::kOpSettings + setting;
}

struct Info
{
    const char* name;
    uint8_t max;
};
constexpr std::array<Info, dx7::kOpSettings> kOpInfo = { {
  { "Rate 1", 99 },     { "Rate 2", 99 },     { "Rate 3", 99 },    { "Rate 4", 99 },   { "Level 1", 99 },
  { "Level 2", 99 },    { "Level 3", 99 },    { "Level 4", 99 },   { "Break Pt", 99 }, { "L Depth", 99 },
  { "R Depth", 99 },    { "L Curve", 3 },     { "R Curve", 3 },    { "Rate Scale", 7 }, { "Amp Mod", 3 },
  { "Velocity", 7 },    { "Level", 99 },      { "Mode", 1 },       { "Coarse", 31 },   { "Fine", 99 },
  { "Detune", 14 },
} };
constexpr std::array<Info, dx7::kVoiceSettings - dx7::kPitchRate1> kGlobalInfo = { {
  { "Pitch Rate 1", 99 }, { "Pitch Rate 2", 99 }, { "Pitch Rate 3", 99 }, { "Pitch Rate 4", 99 },
  { "Pitch Level 1", 99 }, { "Pitch Level 2", 99 }, { "Pitch Level 3", 99 }, { "Pitch Level 4", 99 },
  { "Algorithm", dx7::kFree }, { "Feedback", 7 }, { "Key Sync", 1 }, { "LFO Speed", 99 }, { "LFO Delay", 99 },
  { "LFO Pitch", 99 }, { "LFO Amp", 99 }, { "LFO Sync", 1 }, { "LFO Wave", 5 }, { "Pitch Sens", 7 },
  { "Transpose", 48 },
} };

constexpr std::array<const char*, 4> kCurves = { "-Lin", "-Exp", "+Exp", "+Lin" };
constexpr std::array<const char*, 6> kWaves = { "Triangle", "Saw Down", "Saw Up", "Square", "Sine", "Random" };
constexpr std::array<const char*, 12> kNotes = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

constexpr uint8_t kNoCC = 0xff;

uint8_t controlOf(int param)
{
    if (param < dx7::kPitchRate1)
    {
        const int op = dx7::kOps - 1 - param / dx7::kOpSettings;
        switch (param % dx7::kOpSettings)
        {
            case dx7::kOutputLevel: return 14 + op;
            case dx7::kCoarse: return 20 + op;
            case dx7::kFine: return 26 + op;
            case dx7::kDetune: return 46 + op;
            default: return kNoCC;
        }
    }
    switch (param)
    {
        case dx7::kAlgorithm: return 70;
        case dx7::kFeedback: return 71;
        case dx7::kTranspose: return 76;
        case dx7::kLfoSpeed: return 54;
        case dx7::kLfoWave: return 55;
        case dx7::kLfoDelay: return 77;
        case dx7::kLfoPitch: return 78;
        case dx7::kLfoAmp: return 79;
        case dx7::kPitchModSens: return 80;
        default: return kNoCC;
    }
}

template<class Table>
std::string nameIn(const Table& table, float value)
{
    return table[std::clamp(static_cast<int>(std::lround(value)), 0, static_cast<int>(table.size()) - 1)];
}

std::string signedNumber(float value, int middle)
{
    return fmt::format("{:+d}", static_cast<int>(std::lround(value)) - middle);
}

std::function<std::string(const Patch&, Patch::paramvalue_t)> formatterOf(int param)
{
    using Value = Patch::paramvalue_t;
    if (param < dx7::kPitchRate1)
    {
        switch (param % dx7::kOpSettings)
        {
            case dx7::kLeftCurve:
            case dx7::kRightCurve: return [](const Patch&, Value v) { return nameIn(kCurves, v); };
            case dx7::kFixed: return [](const Patch&, Value v) { return std::string(v > 0.5f ? "Fixed" : "Ratio"); };
            case dx7::kDetune: return [](const Patch&, Value v) { return signedNumber(v, 7); };
            case dx7::kBreakPoint:
                return [](const Patch&, Value v)
                {
                    const int note = static_cast<int>(std::lround(v)) + 9; // 0 is A-1
                    return fmt::format("{}{}", kNotes[note % 12], note / 12 - 1);
                };
            case dx7::kCoarse:
                return [](const Patch&, Value v)
                {
                    const int coarse = static_cast<int>(std::lround(v));
                    return coarse == 0 ? std::string("0.5") : fmt::format("{}", coarse);
                };
            default: break;
        }
    }
    switch (param)
    {
        case dx7::kAlgorithm:
            return [](const Patch&, Value v)
            {
                const int algorithm = static_cast<int>(std::lround(v));
                return algorithm >= dx7::kFree ? std::string("Free") : fmt::format("{}", algorithm + 1);
            };
        case dx7::kOscSync:
        case dx7::kLfoSync: return [](const Patch&, Value v) { return std::string(v > 0.5f ? "On" : "Off"); };
        case dx7::kLfoWave: return [](const Patch&, Value v) { return nameIn(kWaves, v); };
        case dx7::kTranspose:
            return [](const Patch&, Value v) { return signedNumber(v, 24) + " st"; };
        default: return [](const Patch&, Value v) { return fmt::format("{}", static_cast<int>(std::lround(v))); };
    }
}

} // namespace

class Dx7Voice : public sdk::CustomSynthVoice<Dx7Voice, Dx7ParamId>
{
  public:
    bool isActive() final { return synth.active(); }

    void onNoteOn(const InstrumentVoiceContext& /*ctx*/,
                  note_t note,
                  float velocity,
                  bool /*isLegatoStep*/) final
    {
        // A key that is let go must not strike the one before it again.
        clearPreviousNotes();
        synth.noteOn(note, velocity * 127.0f);
    }

    void onNoteOff(const InstrumentVoiceContext& /*ctx*/, note_t /*note*/) final { synth.noteOff(); }

    void renderVoiceAudio(const InstrumentVoiceContext& /*ctx*/,
                          AudioBufferStereoRef outputBuffer) final
    {
        auto out = outputBuffer[0];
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

    // One of the 32 algorithms, with ratios that mostly fit together.
    static void randomizePatch(Patch& patch, uint32_t seed)
    {
        psyn::Rng rng(seed);
        auto set = [&](int param, int val)
        { patch.setParamValue(param, static_cast<float>(val), Patch::ParamChangeSource::kPatchAssign); };

        const int algorithm = rng.rangeInt(0, 31);
        set(dx7::kAlgorithm, algorithm);
        set(dx7::kFeedback, rng.rangeInt(0, 7));
        set(dx7::kLfoSpeed, rng.rangeInt(10, 45));
        set(dx7::kLfoDelay, rng.rangeInt(0, 60));
        set(dx7::kLfoPitch, rng.chance(0.4f) ? rng.rangeInt(2, 12) : 0);
        set(dx7::kLfoAmp, 0);
        const bool plucked = rng.chance(0.6f);
        for (int op = 0; op < dx7::kOps; op++)
        {
            const auto setOp = [&](int setting, int val) { set(opParam(op, setting), val); };
            const bool carrier = dx7::detail::isCarrier(algorithm, dx7::kOps - 1 - op);
            setOp(dx7::kOutputLevel, carrier ? rng.rangeInt(88, 99) : rng.rangeInt(45, 88));
            setOp(dx7::kFixed, 0);
            setOp(dx7::kCoarse, carrier ? rng.choice({ 0, 1, 1, 1, 2 }) : rng.choice({ 0, 1, 1, 1, 2, 2, 3, 4, 5, 7, 9, 14 }));
            setOp(dx7::kFine, 0);
            setOp(dx7::kDetune, rng.rangeInt(4, 10));
            setOp(dx7::kRate1, plucked ? rng.rangeInt(90, 99) : rng.rangeInt(45, 80));
            setOp(dx7::kRate1 + 1, plucked ? rng.rangeInt(25, 70) : rng.rangeInt(20, 50));
            setOp(dx7::kRate1 + 2, rng.rangeInt(15, 45));
            setOp(dx7::kRate1 + 3, rng.rangeInt(45, 75));
            setOp(dx7::kLevel1, 99);
            setOp(dx7::kLevel1 + 1, plucked ? rng.rangeInt(60, 95) : rng.rangeInt(85, 99));
            setOp(dx7::kLevel1 + 2, plucked ? rng.rangeInt(0, 60) : rng.rangeInt(75, 99));
            setOp(dx7::kLevel1 + 3, 0);
            setOp(dx7::kVelocitySens, carrier ? rng.rangeInt(1, 3) : rng.rangeInt(1, 6));
            setOp(dx7::kRateScaling, rng.rangeInt(0, 3));
        }
    }

    static void createMetadata(const Patch& /*patch*/, Patch::Metadata& metadata)
    {
        using namespace polysynth::sdk;
        using Id = Dx7ParamId;

        metadata.params.resize(kParams);
        metadata.params.shrink_to_fit();
        if (paramHandlers.empty())
        {
            paramHandlers.resize(kParams);
        }
        ParamHelper<Dx7Voice> helper(metadata, paramHandlers);

        addSettings(helper, std::make_index_sequence<dx7::kVoiceSettings>{});
        addFree(helper, std::make_index_sequence<dx7::kOps * dx7::kOps + dx7::kOps>{});

        const auto percent = [&](Id id, const char* name, uint8_t cc, auto handler)
        {
            helper.addParam(*id,
                            {
                              .displayName = name,
                              .defaultValue = 1.0f,
                              .minValue = 0,
                              .maxValue = 2,
                              .midiCC = cc,
                              .valueFormatter = createPercentFormatter(),
                            },
                            handler);
        };
        percent(Id::kVolume, "Volume", *MidiCCs::kVelocityVolume,
                [](auto& voice, auto val) { voice.synth.params.volume = *val * kLevel; });
        percent(Id::kFm, "FM", *MidiCCs::kFilterCutoff,
                [](auto& voice, auto val)
                {
                    voice.synth.params.fm = *val;
                    voice.synth.changed = true;
                });
        // Up is longer.
        const auto time = [&](Id id, const char* name, uint8_t cc, auto handler)
        {
            helper.addParam(*id,
                            {
                              .displayName = name,
                              .defaultValue = 0.0f,
                              .minValue = -50,
                              .maxValue = 50,
                              .midiCC = cc,
                              .valueFormatter = [](const Patch&, Patch::paramvalue_t v)
                              { return signedNumber(v, 0); },
                            },
                            handler);
        };
        time(Id::kAttack, "Attack", *MidiCCs::kAmpEnvAttack,
             [](auto& voice, auto val) { voice.setTime(voice.synth.params.attack, *val); });
        time(Id::kDecay, "Decay", *MidiCCs::kAmpEnvDecay,
             [](auto& voice, auto val) { voice.setTime(voice.synth.params.decay, *val); });
        time(Id::kRelease, "Release", *MidiCCs::kAmpEnvRelease,
             [](auto& voice, auto val) { voice.setTime(voice.synth.params.release, *val); });

        auto& sections = metadata.layoutFlat.sections;
        const auto section = [&](std::string name, std::string shortName) -> std::vector<EditorElement>&
        {
            sections.push_back({ .name = std::move(name), .shortName = std::move(shortName) });
            return sections.back().elements;
        };
        const auto add = [](std::vector<EditorElement>& elements, int param)
        { elements.push_back({ .type = EditorElement::Type::kParam, .id = param }); };

        sections.reserve(12);
        auto& main = section("Main", "Main");
        for (const int param : { int(dx7::kAlgorithm), int(dx7::kFeedback), *Id::kFm, *Id::kAttack, *Id::kDecay,
                                 *Id::kRelease, *Id::kVolume, int(dx7::kTranspose), int(dx7::kOscSync) })
        {
            add(main, param);
        }
        for (int op = 0; op < dx7::kOps; op++)
        {
            auto& elements = section(fmt::format("Operator {}", op + 1), fmt::format("Op {}", op + 1));
            for (const int setting :
                 { dx7::kOutputLevel, dx7::kCoarse, dx7::kFine, dx7::kDetune, dx7::kFixed, dx7::kVelocitySens,
                   dx7::kAmpModSens })
            {
                add(elements, opParam(op, setting));
            }
            for (int i = 0; i < 4; i++)
            {
                add(elements, opParam(op, dx7::kRate1 + i));
                add(elements, opParam(op, dx7::kLevel1 + i));
            }
            for (const int setting : { dx7::kRateScaling, dx7::kBreakPoint, dx7::kLeftDepth, dx7::kLeftCurve,
                                       dx7::kRightDepth, dx7::kRightCurve })
            {
                add(elements, opParam(op, setting));
            }
        }
        auto& lfo = section("LFO", "LFO");
        for (const int param : { dx7::kLfoWave, dx7::kLfoSpeed, dx7::kLfoDelay, dx7::kLfoPitch, dx7::kPitchModSens,
                                 dx7::kLfoAmp, dx7::kLfoSync })
        {
            add(lfo, param);
        }
        auto& pitch = section("Pitch Envelope", "Pitch");
        for (int i = 0; i < 4; i++)
        {
            add(pitch, dx7::kPitchRate1 + i);
            add(pitch, dx7::kPitchLevel1 + i);
        }
        for (int half = 0; half < 2; half++)
        {
            auto& elements = section(half == 0 ? "Free FM to 1-3" : "Free FM to 4-6", half == 0 ? "FM 1-3" : "FM 4-6");
            for (int i = 0; i < 18; i++)
            {
                add(elements, *Id::kModulation + half * 18 + i);
            }
        }
        auto& outs = section("Free FM Out", "FM Out");
        for (int op = 0; op < dx7::kOps; op++)
        {
            add(outs, *Id::kOut + op);
        }
        metadata.layout23 = metadata.layoutFlat;

        metadata.initDefaultMacros = [](auto& macros)
        {
            const auto knob = [&](int macro, const char* name, int param, bool bipolar)
            {
                macros[macro] = Patch::Metadata::Macro{
                    .displayName = name,
                    .modifiers = { { param, 1.0f } },
                    .bipolar = bipolar,
                };
            };
            knob(0, "FM", *Id::kFm, true);
            knob(1, "Feedback", dx7::kFeedback, true);
            knob(2, "Attack", *Id::kAttack, true);
            knob(3, "Decay", *Id::kDecay, true);
            knob(4, "Algorithm", dx7::kAlgorithm, true);
            knob(5, "Vibrato", dx7::kLfoPitch, false);
        };

        metadata.outputChannels = Patch::Metadata::OutputChannels::kMono;
        metadata.maxVoices = 8;
    }

  private:
    void setTime(int& rate, float value)
    {
        rate = -static_cast<int>(std::lround(value));
        synth.changed = true;
    }

    // Handlers can't hold anything, so each parameter has a type.
    template<int kIndex>
    struct SetSetting
    {
        template<class Value>
        void operator()(Dx7Voice& voice, Value val) const
        {
            voice.synth.params.voice[kIndex] = static_cast<uint8_t>(std::max(std::lround(*val), 0l));
            voice.synth.changed = true;
        }
    };
    template<int kIndex>
    struct SetFree
    {
        template<class Value>
        void operator()(Dx7Voice& voice, Value val) const
        {
            auto& params = voice.synth.params;
            constexpr int kMatrix = dx7::kOps * dx7::kOps;
            if constexpr (kIndex < kMatrix)
            {
                params.modulation[kIndex / dx7::kOps][kIndex % dx7::kOps] = *val;
            }
            else
            {
                params.out[kIndex - kMatrix] = *val;
            }
            voice.synth.changed = true;
        }
    };

    static Patch::Metadata::Param settingOf(int param)
    {
        static const dx7::Params init;
        const bool ofOp = param < dx7::kPitchRate1;
        const auto& info = ofOp ? kOpInfo[param % dx7::kOpSettings] : kGlobalInfo[param - dx7::kPitchRate1];
        Patch::Metadata::Param result = {
            .displayName =
              ofOp ? fmt::format("OP{} {}", dx7::kOps - param / dx7::kOpSettings, info.name) : std::string(info.name),
            .defaultValue = static_cast<float>(init.voice[param]),
            .minValue = 0,
            .maxValue = static_cast<Patch::paramvalue_short_t>(info.max),
            .isEnum = true,
            .valueFormatter = formatterOf(param),
        };
        if (const uint8_t cc = controlOf(param); cc != kNoCC)
        {
            result.midiCC = cc;
        }
        return result;
    }

    static Patch::Metadata::Param freeOf(int index)
    {
        constexpr int kMatrix = dx7::kOps * dx7::kOps;
        if (index >= kMatrix)
        {
            return {
                .displayName = fmt::format("OP{} Out", index - kMatrix + 1),
                .defaultValue = index == kMatrix ? 1.0f : 0.0f,
                .minValue = 0,
                .maxValue = 1,
                .valueFormatter = sdk::createPercentFormatter(),
            };
        }
        const int to = index / dx7::kOps + 1;
        const int from = index % dx7::kOps + 1;
        return {
            .displayName = to == from ? fmt::format("OP{} Self", to) : fmt::format("OP{} to {}", from, to),
            .defaultValue = 0.0f,
            .minValue = 0,
            .maxValue = 10, // radians
            .valueFormatter = [](const Patch&, Patch::paramvalue_t v) { return fmt::format("{:.1f}", v); },
        };
    }

    template<class Helper, size_t... kIndex>
    static void addSettings(Helper& helper, std::index_sequence<kIndex...>)
    {
        (helper.addParam(kIndex, settingOf(kIndex), SetSetting<kIndex>{}), ...);
    }
    template<class Helper, size_t... kIndex>
    static void addFree(Helper& helper, std::index_sequence<kIndex...>)
    {
        (helper.addParam(*Dx7ParamId::kModulation + kIndex, freeOf(kIndex), SetFree<kIndex>{}), ...);
    }

    dx7::Voice synth;
    std::array<float, 64> graph{};
};

} // namespace polysynth

PSYN_REGISTER_CPP_VOICE(polysynth::Dx7Voice)
