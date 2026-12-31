#ifdef FEATURE_SYNTH
#include "SynthPatchView.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

using polysynth::Patch;

namespace
{
constexpr uint8_t kCutoffCC = 74;
constexpr uint8_t kResonanceCC = 71;
constexpr uint8_t kFilterEnvCC = 77;
constexpr uint8_t kLfoRateCC = 54;
// Attack, decay, sustain, release
constexpr uint8_t kEnvelopeCCs[SynthPatchView::kEnvelopes][4] = { { 75, 72, 76, 73 },
                                                                    { 80, 81, 82, 83 },
                                                                    { 46, 47, 48, 49 } };
constexpr const char* kEnvelopeNames[] = { "Amp env", "Filter env", "Aux env" };

using Section = Patch::Metadata::EditorLayout::EditorSection;
using Element = Patch::Metadata::EditorLayout::EditorElement;

int paramOnCC(const Patch::Metadata& metadata, uint8_t cc)
{
    for (int i = 0; i < static_cast<int>(metadata.params.size()); i++)
    {
        const auto number = metadata.params[i].midiCC;
        if (number && *number == cc)
        {
            return i;
        }
    }
    return SynthPatchView::kNoParam;
}

bool has(const Section& section, int param)
{
    return std::ranges::any_of(section.elements,
                               [param](const auto& e)
                               { return e.type == Element::Type::kParam && e.id == param; });
}

// The parameter of the section whose name is `name`, or ends with it.
int paramNamed(const Patch::Metadata& metadata, const Section& section, std::string_view name)
{
    for (const auto& element : section.elements)
    {
        if (element.type == Element::Type::kParam && element.id >= 0 &&
            element.id < static_cast<int>(metadata.params.size()) &&
            std::string_view(metadata.params[element.id].displayName).ends_with(name))
        {
            return element.id;
        }
    }
    return SynthPatchView::kNoParam;
}

float valueOf(const Patch& patch, int param)
{
    return param >= 0 ? static_cast<float>(patch.getParamValue(param).value_or(0)) : 0.0f;
}

template<size_t size>
void textOf(char (&text)[size], const Patch& patch, int param)
{
    text[0] = '\0';
    if (param < 0)
    {
        return;
    }
    const auto& formatter = patch.getMetadata().params[param].valueFormatter;
    if (formatter)
    {
        snprintf(text, size, "%s", formatter(patch, valueOf(patch, param)).c_str());
    }
}

void readValue(SynthPatchView::Value& value, const Patch& patch)
{
    if (value.param >= 0)
    {
        value.position = patch.getParamValueEditMapped(value.param).value_or(0);
    }
    textOf(value.text, patch, value.param);
}

// 0..1 between the parameter's limits.
float fraction(const Patch& patch, int param)
{
    if (param < 0)
    {
        return 0;
    }
    const auto& info = patch.getMetadata().params[param];
    const float min = info.minValue;
    const float max = info.maxValue;
    return max > min ? std::clamp((valueOf(patch, param) - min) / (max - min), 0.0f, 1.0f) : 0;
}
}

void SynthPatchView::find(const Patch& patch)
{
    const auto& metadata = patch.getMetadata();
    const auto& sections = metadata.layoutFlat.sections;

    waves = {};
    filter = {};
    filterType = kNoParam;
    filterMorph = kNoParam;
    envelopeParams = {};
    lfoParams = {};
    drumParams = {};
    drumCount = 0;
    signature = 0;
    foundType = static_cast<int>(metadata.instrumentTypeId);
    foundParams = static_cast<int>(metadata.params.size());

    if (metadata.rendersAuxSends)
    {
        // "Kick Level", "Kick Delay", "Kick Reverb", ...
        for (const auto& section : sections)
        {
            for (const auto& element : section.elements)
            {
                if (element.type != Element::Type::kParam || drumCount == kDrums)
                {
                    continue;
                }
                const std::string_view name = metadata.params[element.id].displayName;
                const std::string_view drum = name.substr(0, name.find(' '));
                const std::string prefix = std::string(drum) + " ";
                const int reverb = paramNamed(metadata, section, prefix + "Reverb");
                if (!name.ends_with(" Level") || reverb < 0)
                {
                    continue;
                }
                snprintf(drums[drumCount].name,
                         sizeof(drums[drumCount].name),
                         "%.*s",
                         static_cast<int>(drum.size()),
                         drum.data());
                drumParams[drumCount++] = { .level = element.id,
                                            .delay = paramNamed(metadata, section, prefix + "Delay"),
                                            .reverb = reverb };
            }
        }
        return;
    }

    if (!sections.empty())
    {
        int wave = 0;
        for (const auto& element : sections[0].elements)
        {
            if (element.type == Element::Type::kParam && wave < kWaves)
            {
                snprintf(waves[wave].name,
                         sizeof(waves[wave].name),
                         "%s",
                         metadata.params[element.id].displayName.c_str());
                waves[wave++].value.param = element.id;
            }
        }
    }
    filter.cutoff.param = paramOnCC(metadata, kCutoffCC);
    filter.resonance.param = paramOnCC(metadata, kResonanceCC);
    filter.envelope.param = paramOnCC(metadata, kFilterEnvCC);
    for (const auto& section : sections)
    {
        if (filter.cutoff.param >= 0 && has(section, filter.cutoff.param))
        {
            filterType = paramNamed(metadata, section, "Type");
            filterMorph = paramNamed(metadata, section, "Morph");
        }
    }
    for (int e = 0; e < kEnvelopes; e++)
    {
        for (int i = 0; i < 4; i++)
        {
            envelopeParams[e].ids[i] = paramOnCC(metadata, kEnvelopeCCs[e][i]);
        }
    }
    int lfo = 0;
    for (const auto& section : sections)
    {
        const int wave = paramNamed(metadata, section, "Waveform");
        const int rate = paramNamed(metadata, section, "Frequency");
        if (wave >= 0 && rate >= 0 && lfo < kLfos)
        {
            lfoParams[lfo++] = { .rate = rate, .wave = wave };
        }
    }
    const int rate = paramOnCC(metadata, kLfoRateCC);
    if (lfo == 0 && rate >= 0)
    {
        lfoParams[0].rate = rate;
        for (const auto& section : sections)
        {
            if (has(section, rate))
            {
                lfoParams[0].depth = paramNamed(metadata, section, "Vibrato Depth");
            }
        }
    }
}

void SynthPatchView::read(const Patch& patch)
{
    if (foundType != static_cast<int>(patch.getMetadata().instrumentTypeId) ||
        foundParams != static_cast<int>(patch.getMetadata().params.size()))
    {
        find(patch);
    }

    // Formatting text for the same values again and again would be a waste.
    const auto& metadata = patch.getMetadata();
    uint32_t hash = 2166136261u;
    for (int i = 0; i < static_cast<int>(metadata.params.size()); i++)
    {
        const float value = valueOf(patch, i);
        uint32_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        hash = (hash ^ bits) * 16777619u;
    }
    hash |= 1; // 0 = nothing read yet
    if (hash == signature)
    {
        return;
    }
    signature = hash;

    for (int d = 0; d < drumCount; d++)
    {
        drums[d].level = fraction(patch, drumParams[d].level);
        drums[d].delay = fraction(patch, drumParams[d].delay);
        drums[d].reverb = fraction(patch, drumParams[d].reverb);
    }

    for (auto& wave : waves)
    {
        readValue(wave.value, patch);
    }
    readValue(filter.cutoff, patch);
    readValue(filter.resonance, patch);
    readValue(filter.envelope, patch);
    filter.hz = valueOf(patch, filter.cutoff.param);
    filter.amount = fraction(patch, filter.resonance.param);
    filter.type = FilterType::kLowPass;
    filter.steep = true;
    textOf(filter.name, patch, filterType >= 0 ? filterType : filterMorph);
    if (filterType >= 0)
    {
        const std::string_view name = filter.name;
        filter.type = name.starts_with("HP")      ? FilterType::kHighPass
                      : name.starts_with("BP")    ? FilterType::kBandPass
                      : name.starts_with("Notch") ? FilterType::kNotch
                                                  : FilterType::kLowPass;
        filter.steep = !name.ends_with("12");
    }
    else if (filterMorph >= 0 && fraction(patch, filterMorph) > 0.5f)
    {
        filter.type = FilterType::kBandPass;
    }

    for (int e = 0; e < kEnvelopes; e++)
    {
        auto& envelope = envelopes[e];
        const auto& ids = envelopeParams[e].ids;
        envelope.shown = std::ranges::all_of(ids, [](int id) { return id >= 0; });
        snprintf(envelope.name, sizeof(envelope.name), "%s", kEnvelopeNames[e]);
        envelope.attack = valueOf(patch, ids[0]);
        envelope.decay = valueOf(patch, ids[1]);
        envelope.sustain = std::clamp(valueOf(patch, ids[2]), 0.0f, 1.0f);
        envelope.release = valueOf(patch, ids[3]);
    }

    for (int l = 0; l < kLfos; l++)
    {
        auto& lfo = lfos[l];
        const auto& params = lfoParams[l];
        lfo.shown = params.rate >= 0;
        if (!lfo.shown)
        {
            continue;
        }
        textOf(lfo.rate, patch, params.rate);
        textOf(lfo.shape, patch, params.wave);
        lfo.wave = static_cast<Wave>(
          std::clamp(static_cast<int>(valueOf(patch, params.wave) + 0.5f), 0, 5));
        lfo.hz = valueOf(patch, params.rate);
        lfo.depth = 1;
        const bool only = l == 0 && lfoParams[1].rate < 0;
        if (params.wave >= 0)
        {
            snprintf(lfo.name, sizeof(lfo.name), only ? "LFO" : "LFO %d", l + 1);
            continue;
        }
        // CHIP's vibrato and OXIDE's drift: sines, the second with only a depth.
        lfo.wave = Wave::kSine;
        snprintf(lfo.name, sizeof(lfo.name), "%s", params.depth >= 0 ? "Vibrato" : "Drift");
        lfo.depth = fraction(patch, params.depth >= 0 ? params.depth : params.rate);
        if (params.depth < 0)
        {
            lfo.hz = 0;
        }
    }
}

void SynthPatchView::change(Patch& patch, int param, int steps)
{
    const auto& params = patch.getMetadata().params;
    if (param < 0 || param >= static_cast<int>(params.size()))
    {
        return;
    }
    const float min = params[param].minValue;
    const float range = static_cast<float>(params[param].maxValue) - min;
    constexpr float kLongList = 20;
    constexpr float kTuning = 48; // the smallest one, two octaves up and down
    float stepsInRange = 100;
    if (params[param].isEnum && range > 0)
    {
        stepsInRange = range;
        steps = range > kLongList ? steps : std::clamp(steps, -1, 1);
    }
    else if (min < 0 && range >= kTuning)
    {
        stepsInRange = range;
    }
    const float position = patch.getParamValueEditMapped(param).value_or(0) +
                           static_cast<float>(steps) / stepsInRange;
    patch.setParamValueEditMapped(
      param, std::clamp(position, 0.0f, 1.0f), Patch::ParamChangeSource::kKnob);
}
#endif
