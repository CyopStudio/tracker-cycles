#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "SynthModuleView.h"

#include <algorithm>
#include <cmath>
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
constexpr uint8_t kEnvelopeCCs[SynthModuleView::kEnvelopes][4] = { { 75, 72, 76, 73 },
                                                                    { 80, 81, 82, 83 },
                                                                    { 46, 47, 48, 49 } };
// In the order of the numbers in SynthModuleView
using PanelNames = std::array<std::string_view, SynthModuleView::kPanelValues>;
constexpr PanelNames kAcidNames = {
    "Attack",     "Decay", "Accent",    "Accent Build", "Accent From",
    "Slide Time", "Drive", "Asymmetry", "Diode Drive",  "Diode Res Limit",
    "Unit",       "Quirk", "Drift",
};
constexpr PanelNames kPianoNames = {
    "Decay", "Release", "Pedal", "Hardness", "Vel Hardness", "Dynamics", "Width", "Fine", "Random", "Stretch",
};
constexpr PanelNames kFmNames = {
    "OP1 Level",  "OP2 Level",  "OP3 Level",  "OP4 Level",  "OP5 Level",  "OP6 Level", "OP1 Coarse", "OP2 Coarse",
    "OP3 Coarse", "OP4 Coarse", "OP5 Coarse", "OP6 Coarse", "LFO Pitch", "LFO Amp",    "LFO Delay",
};
// The DX7's algorithms: for each operator, and last the output, a bit for each operator that goes
// there. An operator that goes to itself, or to one above, is the feedback.
constexpr uint8_t kAlgorithms[32][SynthModuleView::kOperators + 1] = {
    { 0x02, 0x00, 0x08, 0x10, 0x20, 0x20, 0x05 }, // 1
    { 0x02, 0x02, 0x08, 0x10, 0x20, 0x00, 0x05 },
    { 0x02, 0x04, 0x00, 0x10, 0x20, 0x20, 0x09 },
    { 0x02, 0x04, 0x00, 0x10, 0x20, 0x08, 0x09 },
    { 0x02, 0x00, 0x08, 0x00, 0x20, 0x20, 0x15 }, // 5
    { 0x02, 0x00, 0x08, 0x00, 0x20, 0x10, 0x15 },
    { 0x02, 0x00, 0x18, 0x00, 0x20, 0x20, 0x05 },
    { 0x02, 0x00, 0x18, 0x08, 0x20, 0x00, 0x05 },
    { 0x02, 0x02, 0x18, 0x00, 0x20, 0x00, 0x05 },
    { 0x02, 0x04, 0x04, 0x30, 0x00, 0x00, 0x09 }, // 10
    { 0x02, 0x04, 0x00, 0x30, 0x00, 0x20, 0x09 },
    { 0x02, 0x02, 0x38, 0x00, 0x00, 0x00, 0x05 },
    { 0x02, 0x00, 0x38, 0x00, 0x00, 0x20, 0x05 },
    { 0x02, 0x00, 0x08, 0x30, 0x00, 0x20, 0x05 },
    { 0x02, 0x02, 0x08, 0x30, 0x00, 0x00, 0x05 }, // 15
    { 0x16, 0x00, 0x08, 0x00, 0x20, 0x20, 0x01 },
    { 0x16, 0x02, 0x08, 0x00, 0x20, 0x00, 0x01 },
    { 0x0e, 0x00, 0x04, 0x10, 0x20, 0x00, 0x01 },
    { 0x02, 0x04, 0x00, 0x20, 0x20, 0x20, 0x19 },
    { 0x04, 0x04, 0x04, 0x30, 0x00, 0x00, 0x0b }, // 20
    { 0x04, 0x04, 0x04, 0x20, 0x20, 0x00, 0x1b },
    { 0x02, 0x00, 0x20, 0x20, 0x20, 0x20, 0x1d },
    { 0x00, 0x04, 0x00, 0x20, 0x20, 0x20, 0x1b },
    { 0x00, 0x00, 0x20, 0x20, 0x20, 0x20, 0x1f },
    { 0x00, 0x00, 0x00, 0x20, 0x20, 0x20, 0x1f }, // 25
    { 0x00, 0x04, 0x00, 0x30, 0x00, 0x20, 0x0b },
    { 0x00, 0x04, 0x04, 0x30, 0x00, 0x00, 0x0b },
    { 0x02, 0x00, 0x08, 0x10, 0x10, 0x00, 0x25 },
    { 0x00, 0x00, 0x08, 0x00, 0x20, 0x20, 0x17 },
    { 0x00, 0x00, 0x08, 0x10, 0x10, 0x00, 0x27 }, // 30
    { 0x00, 0x00, 0x00, 0x00, 0x20, 0x20, 0x1f },
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x3f },
};
constexpr std::array<std::string_view, SynthModuleView::kMasters> kMasterNames = {
    "Decay Scale", "Squash", "Drive", "Saturate", "Volume",
};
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
    return SynthModuleView::kNoParam;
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
    return SynthModuleView::kNoParam;
}

// The first one of the section with exactly this name.
int paramCalled(const Patch::Metadata& metadata, const Section& section, std::string_view name)
{
    for (const auto& element : section.elements)
    {
        if (element.type == Element::Type::kParam && element.id >= 0 &&
            element.id < static_cast<int>(metadata.params.size()) &&
            std::string_view(metadata.params[element.id].displayName) == name)
        {
            return element.id;
        }
    }
    return SynthModuleView::kNoParam;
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

void readValue(SynthModuleView::Value& value, const Patch& patch)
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

void SynthModuleView::choose(int spot)
{
    const bool onPad = kit && spot >= kPadSpots && spot < kKitDrumSpots;
    const int now = onPad ? spot : kNoSpot;
    if (onPad)
    {
        kitDrum = (spot - kPadSpots) / kPadParams;
    }
    if (now != padSpot || (kit && kitDrum != foundDrum))
    {
        padSpot = now;
        signature = 0;
    }
}

// Nine sections, "Slot 1" to "Slot 9", and one that starts with their nine sounds.
void SynthModuleView::findKit(const Patch::Metadata& metadata)
{
    const auto& sections = metadata.layoutFlat.sections;
    if (sections.size() != kKitDrums + 1 || sections.back().elements.size() < kKitDrums)
    {
        return;
    }
    const auto& all = sections.back();
    for (int d = 0; d < kKitDrums; d++)
    {
        const auto& sound = all.elements[d];
        const auto& section = sections[d];
        const int params[kPadParams] = {
            sound.type == Element::Type::kParam ? sound.id : kNoParam,
            paramCalled(metadata, section, "Tune"),
            paramCalled(metadata, section, "Decay"),
            paramCalled(metadata, section, "Level"),
        };
        for (int i = 0; i < kPadParams; i++)
        {
            if (params[i] < 0 || params[i] >= static_cast<int>(metadata.params.size()))
            {
                return;
            }
            padParams[d][i] = static_cast<int16_t>(params[i]);
        }
        if (!metadata.params[params[kSound]].isEnum || section.elements.size() < 3)
        {
            return;
        }
    }
    for (int m = 0; m < kMasters; m++)
    {
        masters[m].param = paramCalled(metadata, all, kMasterNames[m]);
    }
    kit = true;
}

// The parameters of the drum at the top. The first three of each are its character. Their names
// depend on its sound.
void SynthModuleView::findKitDrum(const Patch::Metadata& metadata)
{
    foundDrum = kitDrum;
    const auto& section = metadata.layoutFlat.sections[kitDrum];
    attackParam = paramCalled(metadata, section, "Attack");
    const int params[kWaves] = { section.elements[0].id,
                                 section.elements[1].id,
                                 section.elements[2].id,
                                 paramCalled(metadata, section, "Thud"),
                                 attackParam };
    waves = {};
    int wave = 0;
    for (const int param : params)
    {
        if (param >= 0)
        {
            waves[wave++].value.param = param;
        }
    }
    filter.cutoff.param = paramCalled(metadata, section, "Filter");
    drumValues[kPitchEnv].param = paramCalled(metadata, section, "Pitch Env");
    drumValues[kPitchDecay].param = paramCalled(metadata, section, "Pitch Decay");
    drumValues[kDrumPan].param = paramCalled(metadata, section, "Pan");
}

void SynthModuleView::readKit(const Patch& patch)
{
    const auto& metadata = patch.getMetadata();
    findKitDrum(metadata);
    for (auto& wave : waves)
    {
        if (wave.value.param >= 0)
        {
            snprintf(wave.name,
                     sizeof(wave.name),
                     "%s",
                     metadata.params[wave.value.param].displayName.c_str());
        }
    }
    for (int d = 0; d < kKitDrums; d++)
    {
        textOf(pads[d].sound, patch, padParams[d][kSound]);
        pads[d].tune = fraction(patch, padParams[d][kTune]);
        pads[d].decay = fraction(patch, padParams[d][kDrumDecay]);
        pads[d].level = fraction(patch, padParams[d][kDrumLevel]);
    }
    for (auto& value : drumValues)
    {
        readValue(value, patch);
    }
    for (auto& value : masters)
    {
        readValue(value, patch);
    }
    drumAttack = fraction(patch, attackParam);
    pitchEnv = fraction(patch, drumValues[kPitchEnv].param);
    pitchDecay = fraction(patch, drumValues[kPitchDecay].param);
    textOf(padText, patch, paramAt(padSpot));
}

// It has no filter: that panel is for how the operators are connected.
void SynthModuleView::findFm(const Patch::Metadata& metadata)
{
    const auto& main = metadata.layoutFlat.sections[0];
    envelopeParams = {}; // the numbers of those are for something else here
    waves = {};
    int wave = 0;
    for (const char* name : { "Attack", "Decay", "Release", "Volume" })
    {
        snprintf(waves[wave].name, sizeof(waves[wave].name), "%s", name);
        waves[wave++].value.param = paramCalled(metadata, main, name);
    }
    filterType = paramCalled(metadata, main, "Algorithm");
    filter.envelope.param = paramCalled(metadata, main, "Transpose");
    for (const auto& section : metadata.layoutFlat.sections)
    {
        if (const int speed = paramCalled(metadata, section, "LFO Speed"); speed >= 0)
        {
            lfoParams[0] = { .rate = speed, .wave = paramCalled(metadata, section, "LFO Wave") };
        }
    }
}

// The parameters of a voice are in the order of the DX7's own voices: 21 for each operator, from
// the sixth on. What the free algorithm needs comes after them.
void SynthModuleView::readFm(const Patch& patch)
{
    constexpr int kEach = 21;
    constexpr int kFixed = 17; // then coarse, fine
    const int first = panelValues[kOpLevel + kOperators - 1].param - 16;
    const float times[] = { valueOf(patch, waves[0].value.param), valueOf(patch, waves[1].value.param), valueOf(patch, waves[1].value.param),
                            valueOf(patch, waves[2].value.param) };
    for (int o = 0; o < kOperators; o++)
    {
        auto& op = operators[o];
        const int at = first + (kOperators - 1 - o) * kEach;
        for (int i = 0; i < 4; i++)
        {
            op.rates[i] = std::clamp(valueOf(patch, at + i) - times[i], 0.0f, 99.0f);
            op.levels[i] = valueOf(patch, at + 4 + i);
        }
        op.level = panelNumbers[kOpLevel + o];
        const float coarse = valueOf(patch, at + kFixed + 1);
        const float fine = valueOf(patch, at + kFixed + 2);
        if (valueOf(patch, at + kFixed) > 0.5f)
        {
            const float hz = std::pow(10.0f, static_cast<float>(static_cast<int>(coarse) & 3) + fine / 100);
            snprintf(op.ratio, sizeof(op.ratio), hz < 100 ? "%.1fHz" : "%.0fHz", static_cast<double>(hz));
        }
        else
        {
            snprintf(op.ratio, sizeof(op.ratio), "x%.2f", static_cast<double>((coarse < 1 ? 0.5f : coarse) * (1 + fine / 100)));
        }
    }

    const int algorithm = static_cast<int>(valueOf(patch, filterType) + 0.5f);
    freeRouting = algorithm >= 32;
    const auto& params = patch.getMetadata().params;
    const auto self = std::ranges::find_if(params, [](const auto& p) { return p.displayName == "OP1 Self"; });
    const int matrix = static_cast<int>(self - params.begin());
    for (int to = 0; to <= kOperators; to++)
    {
        for (int from = 0; from < kOperators; from++)
        {
            const int param = matrix + to * kOperators + from;
            routing[to][from] = !freeRouting ? static_cast<float>(kAlgorithms[algorithm][to] >> from & 1)
                                : param < static_cast<int>(params.size()) ? fraction(patch, param)
                                                                          : 0.0f;
        }
    }
}

void SynthModuleView::find(const Patch& patch)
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
    own = Own::kNone;
    freeRouting = false;
    panelValues = {};
    kit = false;
    foundDrum = -1;
    drumValues = {};
    masters = {};

    findKit(metadata);
    if (kit)
    {
        findKitDrum(metadata);
        return;
    }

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
    const auto findAll = [&](const PanelNames& names)
    {
        std::array<Value, kPanelValues> found;
        for (int i = 0; i < kPanelValues && !names[i].empty(); i++)
        {
            const auto at = std::ranges::find_if(metadata.params,
                                                 [&](const auto& p) { return p.displayName == names[i]; });
            if (at == metadata.params.end())
            {
                return false;
            }
            found[i].param = static_cast<int>(at - metadata.params.begin());
        }
        panelValues = found;
        return true;
    };
    own = findAll(kAcidNames)    ? Own::kAcid
          : findAll(kPianoNames) ? Own::kPiano
          : findAll(kFmNames)    ? Own::kFm
                                 : Own::kNone;
    if (own == Own::kFm)
    {
        findFm(metadata);
    }
    if (own == Own::kAcid)
    {
        const auto gate = std::ranges::find_if(metadata.params, [](const auto& p) { return p.displayName == "Gate Len"; });
        if (gate != metadata.params.end())
        {
            panelValues[kGate].param = static_cast<int>(gate - metadata.params.begin());
        }
        for (auto& wave : waves)
        {
            const std::string name = wave.name;
            if (name.starts_with("Square "))
            {
                snprintf(wave.name, sizeof(wave.name), "Sq %s", name.c_str() + 7);
            }
        }
    }
    if (own != Own::kNone)
    {
        return;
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

void SynthModuleView::read(const SynthModule& module, int slot)
{
    const Patch* patch = module.patch(slot);
    if (patch == nullptr)
    {
        *this = {};
        return;
    }
    if (foundSlot != slot || foundGeneration != module.generation(slot))
    {
        foundSlot = slot;
        foundGeneration = module.generation(slot);
        signature = 0;
        find(*patch);
    }

    // Formatting text for the same values again and again would be a waste.
    const auto& metadata = patch->getMetadata();
    uint32_t hash = 2166136261u ^ foundGeneration ^ static_cast<uint32_t>(slot << 24);
    for (int i = 0; i < static_cast<int>(metadata.params.size()); i++)
    {
        const float value = valueOf(*patch, i);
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
        drums[d].level = fraction(*patch, drumParams[d].level);
        drums[d].delay = fraction(*patch, drumParams[d].delay);
        drums[d].reverb = fraction(*patch, drumParams[d].reverb);
    }

    if (kit)
    {
        readKit(*patch);
    }
    for (auto& wave : waves)
    {
        readValue(wave.value, *patch);
    }
    for (int i = 0; i < kPanelValues; i++)
    {
        readValue(panelValues[i], *patch);
        panelNumbers[i] = valueOf(*patch, panelValues[i].param);
    }
    if (own == Own::kFm)
    {
        readFm(*patch);
    }
    if (own == Own::kAcid)
    {
        // Its own text is too long for the panel.
        auto& from = panelValues[kAccentFrom];
        const int velocity = static_cast<int>(panelNumbers[kAccentFrom] + 0.5f);
        snprintf(from.text, sizeof(from.text), velocity > 127 ? "Off" : "%d", velocity);
    }
    readValue(filter.cutoff, *patch);
    readValue(filter.resonance, *patch);
    readValue(filter.envelope, *patch);
    filter.hz = valueOf(*patch, filter.cutoff.param);
    filter.amount = fraction(*patch, filter.resonance.param);
    filter.type = FilterType::kLowPass;
    filter.steep = true;
    textOf(filter.name, *patch, filterType >= 0 ? filterType : filterMorph);
    if (filterType >= 0)
    {
        const std::string_view name = filter.name;
        filter.type = name.starts_with("HP")      ? FilterType::kHighPass
                      : name.starts_with("BP")    ? FilterType::kBandPass
                      : name.starts_with("Notch") ? FilterType::kNotch
                                                  : FilterType::kLowPass;
        filter.steep = !name.ends_with("12");
    }
    else if (filterMorph >= 0 && fraction(*patch, filterMorph) > 0.5f)
    {
        filter.type = FilterType::kBandPass;
    }

    if (own == Own::kPiano)
    {
        // Its low-pass has no resonance, and opens further for a high velocity. This is for 100.
        const float tone = filter.cutoff.param >= 0 ? valueOf(*patch, filter.cutoff.param) : 1.0f;
        const float velocity = valueOf(*patch, filter.envelope.param);
        const float root = std::clamp(50.0f + tone * tone * 160.0f + velocity * velocity * 180.0f, 70.0f, 210.0f);
        filter.hz = root * root / 6.2832f;
        filter.type = FilterType::kGentle;
    }

    for (int e = 0; e < kEnvelopes; e++)
    {
        auto& envelope = envelopes[e];
        const auto& ids = envelopeParams[e].ids;
        envelope.shown = std::ranges::all_of(ids, [](int id) { return id >= 0; });
        snprintf(envelope.name, sizeof(envelope.name), "%s", kEnvelopeNames[e]);
        envelope.attack = valueOf(*patch, ids[0]);
        envelope.decay = valueOf(*patch, ids[1]);
        envelope.sustain = std::clamp(valueOf(*patch, ids[2]), 0.0f, 1.0f);
        envelope.release = valueOf(*patch, ids[3]);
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
        textOf(lfo.rate, *patch, params.rate);
        textOf(lfo.shape, *patch, params.wave);
        lfo.wave = static_cast<Wave>(
          std::clamp(static_cast<int>(valueOf(*patch, params.wave) + 0.5f), 0, 5));
        lfo.hz = valueOf(*patch, params.rate);
        lfo.depth = 1;
        const bool only = l == 0 && lfoParams[1].rate < 0;
        if (params.wave >= 0)
        {
            snprintf(lfo.name, sizeof(lfo.name), only ? "LFO" : "LFO %d", l + 1);
            if (own == Own::kFm)
            {
                // Its own order of the waves, and a speed from 0 to 99.
                static constexpr Wave kWaveOf[] = { Wave::kTriangle, Wave::kRampDown, Wave::kRampUp,
                                                    Wave::kSquare,   Wave::kSine,     Wave::kRandom };
                lfo.wave = kWaveOf[static_cast<int>(lfo.wave)];
                lfo.hz = lfo.hz <= 65 ? 0.0625f + 0.1723f * lfo.hz : 11.3f + 1.118f * (lfo.hz - 65);
                snprintf(lfo.rate, sizeof(lfo.rate), "%.1f Hz", static_cast<double>(lfo.hz));
            }
            continue;
        }
        // CHIP's vibrato and OXIDE's drift: sines, the second with only a depth.
        lfo.wave = Wave::kSine;
        snprintf(lfo.name, sizeof(lfo.name), "%s", params.depth >= 0 ? "Vibrato" : "Drift");
        lfo.depth = fraction(*patch, params.depth >= 0 ? params.depth : params.rate);
        if (params.depth < 0)
        {
            lfo.hz = 0;
        }
    }
}
#endif
