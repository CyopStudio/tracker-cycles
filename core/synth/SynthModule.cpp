#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "SynthModule.h"

#include "SynthModuleHeap.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using polysynth::AudioBufferRef;
using polysynth::MidiEvent;
using polysynth::Patch;
using SynthModuleHeap::Memory;

namespace
{
constexpr uint32_t kLimitUs = 2600; // a block (2902 us), less some room for the rest of the audio
constexpr int kNoteBudget = 2;      // engines that may start notes in one block: starts cost most
constexpr int kDefaultLevel = 60;
constexpr size_t kHeapForPatch = 64 * 1024;
constexpr size_t kHeapForVoice = 16 * 1024;

constexpr uint8_t kVolumeCC = 7;
constexpr uint8_t kPanCC = 10;
constexpr uint8_t kAllSoundOffCC = 120;
constexpr uint8_t kAllNotesOffCC = 123;

// The drum engine's own CC numbers repeat for each of its drums. Here, parameter N is on this + N.
constexpr int kDrumControlStart = 12;
// Where the other engines' parameters without a CC number of their own go, in order.
constexpr std::pair<int, int> kExtraControls[] = { { 84, 101 }, { 108, 119 } };

struct Engine
{
    const char* name; // as in the MIDI identities
    const char* type; // as in the plugin
    int channel;      // these leave the channels of the tracker-cycles example rig alone
    const char* patch;
};
constexpr std::array<Engine, SynthModule::kSlots> kEngines = { {
  { "acd", "ACD", 7, "Kaini" },
  { "chip", "CHIP", 9, "Spooky" },
  { "dirt", "DIRT", 11, "80bass" },
  { "fat", "FAT", 12, "Mice Brass" },
  { "perc", "PERC", 13, "BrainPrance" },
  { "phz", "PHZ", 14, "Clocktowers" },
  { "vap", "VAP", 15, "Bladerunner" },
  { "wtfm", "WTFM", 16, "Scanner Darkly" },
} };

// Engines take turns, and render ahead into this ring.
using StereoBlock = std::array<std::array<float, polysynth::kAudioBufferSize>, 2>;
std::array<StereoBlock, 2> mix;

float levelToGain(int level)
{
    const float x = static_cast<float>(level) / SynthModule::kMaxLevel;
    return x * x;
}

// Leaves everything up to the knee alone, and never reaches 1.
float limitPeak(float x)
{
    constexpr float kKnee = 0.7f;
    const float over = std::fabs(x) - kKnee;
    if (over <= 0.0f)
    {
        return x;
    }
    const float bent = kKnee + (1.0f - kKnee) * over / (over + (1.0f - kKnee));
    return x < 0.0f ? -bent : bent;
}
}

// ---------------------------------------------------------------- small parts

bool SynthModule::EventQueue::push(const Event& event)
{
    const int next = (tail + 1) % kSize;
    if (next == head)
    {
        return false;
    }
    events[tail] = event;
    tail = next;
    return true;
}

void SynthModule::NoteSource::send(int slot, const MidiEvent& event, int note)
{
    if (slot < static_cast<int>(callbacks.size()))
    {
        if (auto callback = callbacks[slot].lock())
        {
            (*callback)(event, kExternalPortSourceIdsStart + note);
        }
    }
}

const char* SynthModule::name(int slot)
{
    return kEngines[slot].name;
}

int SynthModule::patchCount(int slot) const
{
    return static_cast<int>(slots[slot].patchNameEnds.size());
}

std::string SynthModule::patchName(int slot, int patch) const
{
    const auto& s = slots[slot];
    if (patch < 0 || patch >= patchCount(slot))
    {
        return {};
    }
    const int begin = patch > 0 ? s.patchNameEnds[patch - 1] : 0;
    return s.patchNames.substr(begin, s.patchNameEnds[patch] - begin);
}

int SynthModule::findType(const char* name) const
{
    for (int id : synth->getInstrumentTypeIds())
    {
        if (synth->getInstrumentName(id) == name)
        {
            return id;
        }
    }
    return 0;
}

// ---------------------------------------------------------------- main loop: loading

void SynthModule::start(const Host& host_,
                        std::shared_ptr<polysynth::Synth> synth_,
                        std::shared_ptr<polysynth::PatchStore> store_,
                        const std::string& settings)
{
    static_assert(kBatch == std::tuple_size_v<decltype(mix)>);
    host = host_;
    synth = std::move(synth_);
    store = std::move(store_);

    SynthModuleHeap::Scope heap(Memory::kExternal);

    std::array<std::shared_ptr<polysynth::Instrument>, kSlots> instruments;
    for (int i = 0; i < kSlots; i++)
    {
        auto& slot = slots[i];
        slot.channel = kEngines[i].channel;
        slot.level = kDefaultLevel;
        slot.wantedPatchName = kEngines[i].patch;
        slot.params.fill(kNoParam);
        slot.controls.fill(kUnknown);
        slot.instrument = synth->createInstrument(i);
        slot.instrument->connect(notes);
        slot.instrument->setMidiChannel(i);
        instruments[i] = slot.instrument;
    }
    readSettings(settings);
    firstId = host.attach(instruments);
    running = true;
}

bool SynthModule::update()
{
    if (!running)
    {
        return false;
    }
    if (loadedSlots < kSlots)
    {
        loadSlot(loadedSlots++);
        return true;
    }
    bool changed = false;
    for (int i = 0; i < kSlots; i++)
    {
        const int wanted = slots[i].patchRequest;
        if (wanted >= 0)
        {
            loadPatch(i, wanted);
            changed = true;
        }
    }
    return changed;
}

void SynthModule::loadSlot(int i)
{
    auto& slot = slots[i];
    slot.state = SlotState::kMissing;
    const int typeId = findType(kEngines[i].type);
    if (typeId <= 0 || SynthModuleHeap::available() < kHeapForPatch)
    {
        return;
    }
    listPatches(i, typeId);
    {
        SynthModuleHeap::Scope heap(Memory::kFast);
        slot.patchData = store->createPatch(typeId);
        if (slot.patchData == nullptr || slot.patchData->getMetadata().instrumentTypeId != typeId)
        {
            slot.patchData = nullptr;
            return;
        }
        slot.instrument->assignPatch(slot.patchData);
    }
    const auto& metadata = slot.patchData->getMetadata();
    slot.drums = metadata.rendersAuxSends;
    slot.stereo = metadata.outputChannels == Patch::Metadata::OutputChannels::kStereo;
    slot.maxVoices = std::clamp(metadata.maxVoices, 1, kMaxVoices);
    slot.voices = std::min(static_cast<int>(slot.voices), slot.maxVoices);
    mapControls(i);
    applyVoices(i);

    const int count = patchCount(i);
    int first = 0;
    while (first < count && patchName(i, first) != slot.wantedPatchName)
    {
        first++;
    }
    slot.state = SlotState::kReady;
    if (count > 0)
    {
        loadPatch(i, first < count ? first : 0);
    }
    else
    {
        letGo(i);
    }
}

void SynthModule::listPatches(int i, int typeId)
{
    auto& slot = slots[i];
    // Program changes pick patches by number, so the order must not depend on the SD card.
    auto names = store->listPatchesByType(typeId);
    std::ranges::sort(names,
                      [](std::string_view a, std::string_view b)
                      {
                          return std::ranges::lexicographical_compare(
                            a,
                            b,
                            [](unsigned char x, unsigned char y)
                            { return std::tolower(x) < std::tolower(y); });
                      });
    size_t length = 0;
    for (auto name : names)
    {
        length += name.size();
    }
    SynthModuleHeap::Scope heap(Memory::kExternal);
    slot.patchNames.reserve(length);
    slot.patchNameEnds.reserve(names.size());
    for (auto name : names)
    {
        slot.patchNames += name;
        slot.patchNameEnds.push_back(static_cast<uint16_t>(slot.patchNames.size()));
    }
}

void SynthModule::mapControls(int i)
{
    auto& slot = slots[i];
    const auto& metadata = slot.patchData->getMetadata();
    const int count = static_cast<int>(metadata.params.size());
    slot.params.fill(kNoParam);
    if (slot.drums)
    {
        for (int p = 0; p < count && kDrumControlStart + p < Patch::Metadata::Macro::kMacroCCStart; p++)
        {
            slot.params[kDrumControlStart + p] = static_cast<uint8_t>(p);
        }
        return;
    }
    std::bitset<kControls> mapped;
    for (int p = 0; p < count; p++)
    {
        const auto cc = metadata.params[p].midiCC;
        if (cc && *cc < kControls && slot.params[*cc] == kNoParam)
        {
            slot.params[*cc] = static_cast<uint8_t>(p);
            mapped[p] = true;
        }
    }
    int p = 0;
    for (const auto& [from, to] : kExtraControls)
    {
        for (int cc = from; cc <= to; cc++)
        {
            while (p < count && (mapped[p] || p == metadata.voiceSleepParamId ||
                                 metadata.params[p].minValue == metadata.params[p].maxValue))
            {
                p++;
            }
            if (p < count && slot.params[cc] == kNoParam)
            {
                slot.params[cc] = static_cast<uint8_t>(p++);
            }
        }
    }
}

// The slot has to be held.
void SynthModule::loadPatch(int i, int patch)
{
    auto& slot = slots[i];
    const bool loaded = store->loadPatch(patchName(i, patch), *slot.patchData, false);
    slot.controls.fill(kUnknown);
    host.lockAudio();
    if (loaded)
    {
        slot.patch = patch;
    }
    if (slot.patchRequest == patch)
    {
        slot.patchRequest = -1;
    }
    host.unlockAudio();
    letGo(i);
}

// The slot has to be held.
void SynthModule::applyVoices(int i)
{
    auto& slot = slots[i];
    const int before = slot.instrument->getVoiceCount();
    if (slot.voices > before && SynthModuleHeap::available() < kHeapForVoice)
    {
        slot.voices = before;
        return;
    }
    SynthModuleHeap::Scope heap(Memory::kFastVoice);
    slot.instrument->setVoiceCount(slot.voices);
    slot.controls.fill(kUnknown); // without voices, the engine ignores them
}

// ---------------------------------------------------------------- main loop: settings

void SynthModule::hold(int i)
{
    host.lockAudio();
    slots[i].held = true;
    host.unlockAudio();
}

void SynthModule::letGo(int i)
{
    host.lockAudio();
    slots[i].held = slots[i].patchRequest >= 0;
    host.unlockAudio();
}

void SynthModule::setChannel(int i, int channel)
{
    host.lockAudio();
    silence(i);
    slots[i].channel = std::clamp(channel, 1, 16);
    host.unlockAudio();
}

void SynthModule::setVoices(int i, int voices)
{
    auto& slot = slots[i];
    if (slot.state != SlotState::kReady)
    {
        return;
    }
    hold(i);
    slot.voices = std::clamp(voices, 0, slot.maxVoices);
    applyVoices(i);
    letGo(i);
}

void SynthModule::setLevel(int i, int level)
{
    slots[i].level = std::clamp(level, 0, kMaxLevel);
}

void SynthModule::selectPatch(int i, int patch)
{
    auto& slot = slots[i];
    if (slot.state != SlotState::kReady || patchCount(i) == 0)
    {
        return;
    }
    host.lockAudio();
    slot.patchRequest = std::clamp(patch, 0, patchCount(i) - 1);
    slot.held = true;
    host.unlockAudio();
}

void SynthModule::testNote(int i, bool on)
{
    host.lockAudio();
    queue(i, { on ? Message::kNoteOn : Message::kNoteOff, 60, 100 });
    host.unlockAudio();
}

void SynthModule::allNotesOff()
{
    if (!running)
    {
        return;
    }
    host.lockAudio();
    for (int i = 0; i < kSlots; i++)
    {
        silence(i);
    }
    host.unlockAudio();
}

std::string SynthModule::formatSettings() const
{
    std::string text = "-- Synth module settings (docs/synth_module.md). Saved from its screen.\n";
    for (int i = 0; i < kSlots; i++)
    {
        const auto& slot = slots[i];
        const std::string patch = slot.patch >= 0 ? patchName(i, slot.patch) : slot.wantedPatchName;
        char line[128];
        snprintf(line,
                 sizeof(line),
                 "%-4s channel %d voices %d level %d patch %s\n",
                 kEngines[i].name,
                 slot.channel,
                 slot.voices,
                 slot.level,
                 patch.c_str());
        text += line;
    }
    return text;
}

// One engine a line: NAME [channel N] [voices N] [level N] [patch THE REST OF THE LINE].
// What isn't understood is left at its default.
void SynthModule::readSettings(const std::string& text)
{
    size_t at = 0;
    while (at < text.size())
    {
        const size_t end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())))
        {
            line.pop_back();
        }

        size_t pos = 0;
        auto word = [&line, &pos]
        {
            pos = std::min(line.find_first_not_of(" \t", pos), line.size());
            const size_t wordEnd = std::min(line.find_first_of(" \t", pos), line.size());
            std::string found = line.substr(pos, wordEnd - pos);
            pos = wordEnd;
            return found;
        };
        const std::string engine = word();
        const auto* it = std::ranges::find_if(kEngines, [&](const auto& e) { return engine == e.name; });
        if (it == kEngines.end())
        {
            continue;
        }
        auto& slot = slots[it - kEngines.begin()];
        for (std::string key = word(); !key.empty(); key = word())
        {
            if (key == "patch")
            {
                pos = std::min(line.find_first_not_of(" \t", pos), line.size());
                slot.wantedPatchName = line.substr(pos);
                break;
            }
            const std::string value = word();
            char* rest = nullptr;
            const int number = static_cast<int>(strtol(value.c_str(), &rest, 10));
            if (value.empty() || *rest != '\0')
            {
                break;
            }
            if (key == "channel")
            {
                slot.channel = std::clamp(number, 1, 16);
            }
            else if (key == "voices")
            {
                slot.voices = std::clamp(number, 0, kMaxVoices);
            }
            else if (key == "level")
            {
                slot.level = std::clamp(number, 0, kMaxLevel);
            }
        }
    }
}

std::string SynthModule::describeControls(int i) const
{
    const auto& slot = slots[i];
    std::string text;
    if (slot.patchData == nullptr)
    {
        return text;
    }
    const auto& params = slot.patchData->getMetadata().params;
    for (int cc = 0; cc < kControls; cc++)
    {
        if (slot.params[cc] == kNoParam)
        {
            continue;
        }
        const auto& param = params[slot.params[cc]];
        char line[128];
        snprintf(line,
                 sizeof(line),
                 "%s cc %3d = %2d %s%s (%d..%d /1000)\n",
                 kEngines[i].name,
                 cc,
                 slot.params[cc],
                 param.displayName.c_str(),
                 param.isEnum ? " [steps]" : "",
                 static_cast<int>(static_cast<float>(param.minValue) * 1000.0f),
                 static_cast<int>(static_cast<float>(param.maxValue) * 1000.0f));
        text += line;
        const int first = static_cast<int>(static_cast<float>(param.minValue));
        const int last = static_cast<int>(static_cast<float>(param.maxValue));
        if (param.isEnum && param.valueFormatter && last - first < 32)
        {
            text += "   ";
            for (int value = first; value <= last; value++)
            {
                const auto step = static_cast<Patch::paramvalue_t>(value);
                text += " " + std::to_string(value) + "=" +
                        param.valueFormatter(*slot.patchData, step) + ",";
            }
            text += "\n";
        }
    }
    return text;
}

// ---------------------------------------------------------------- audio interrupt: MIDI

void SynthModule::midi(Message message, int channel, uint8_t data1, uint8_t data2)
{
    if (!running)
    {
        return;
    }
    for (int i = 0; i < kSlots; i++)
    {
        if (slots[i].channel == channel)
        {
            queue(i, { message, static_cast<uint8_t>(data1 & 0x7F), static_cast<uint8_t>(data2 & 0x7F) });
        }
    }
}

void SynthModule::queue(int i, const Event& event)
{
    auto& slot = slots[i];
    if (slot.state != SlotState::kReady || slot.events.push(event))
    {
        return;
    }
    // Full. Late notes are of no use, and a lost note-off would hang.
    slot.events.clear();
    if (!slot.held)
    {
        silence(i);
    }
    slot.events.push(event);
}

void SynthModule::silence(int i)
{
    auto& slot = slots[i];
    slot.events.clear();
    slot.notesDeferred = false;
    const Event off = { Message::kControl, kAllNotesOffCC, 0 };
    if (slot.held)
    {
        slot.events.push(off);
    }
    else
    {
        handle(i, off);
    }
}

// Applies what came in since the engine's last turn.
void SynthModule::handleEvents(int i, int& noteBudget)
{
    auto& slot = slots[i];
    std::bitset<128> started;
    bool mayStart = false;
    slot.notesDeferred = false;
    while (!slot.events.empty())
    {
        const Event event = slot.events.front();
        if (event.message == Message::kNoteOn && !mayStart)
        {
            if (noteBudget == 0)
            {
                slot.notesDeferred = true;
                return;
            }
            noteBudget--;
            mayStart = true;
        }
        if (event.message == Message::kNoteOff && started[event.data1])
        {
            return; // let it sound first
        }
        slot.events.pop();
        if (event.message == Message::kProgram)
        {
            if (event.data1 != slot.patch && event.data1 < patchCount(i))
            {
                // The main loop loads it. What comes after it waits.
                slot.patchRequest = event.data1;
                slot.held = true;
                return;
            }
            continue;
        }
        if (event.message == Message::kNoteOn)
        {
            started[event.data1] = true;
        }
        handle(i, event);
    }
}

void SynthModule::handle(int i, const Event& event)
{
    auto& slot = slots[i];
    MidiEvent out = { .type = MidiEvent::Type::kNoteOn,
                      .channel = static_cast<uint8_t>(i),
                      .data = {} };
    out.data.note.note = event.data1;
    out.data.note.velocity = event.data2;
    int note = event.data1;
    switch (event.message)
    {
        case Message::kNoteOn:
            slot.lastNote = event.data1;
            slot.noteCount = slot.noteCount + 1;
            break;
        case Message::kNoteOff:
            out.type = MidiEvent::Type::kNoteOff;
            out.data.note.velocity = 0;
            break;
        case Message::kControl: control(i, event.data1, event.data2); return;
        case Message::kPressure:
            out.type = MidiEvent::Type::kPolyAftertouch;
            note = slot.lastNote;
            out.data.note.note = slot.lastNote;
            out.data.note.velocity = event.data1;
            break;
        case Message::kBend:
            out.type = MidiEvent::Type::kPitchBendChange;
            out.data.pitchBendChange.value =
              static_cast<int16_t>((event.data2 << 7 | event.data1) - 8192);
            break;
        case Message::kProgram: return;
    }
    notes.send(i, out, note);
}

void SynthModule::control(int i, uint8_t number, uint8_t value)
{
    auto& slot = slots[i];
    if (number == kVolumeCC)
    {
        slot.level = (value * kMaxLevel + 63) / 127;
        return;
    }
    if (number == kPanCC)
    {
        slot.pan = value <= 64 ? value / 128.0f : 0.5f + (value - 64) / 126.0f;
        return;
    }
    const bool notesOff = number == kAllSoundOffCC || number == kAllNotesOffCC;
    const bool macro = number >= Patch::Metadata::Macro::kMacroCCStart &&
                       number < Patch::Metadata::Macro::kMacroCCStart + polysynth::kUserMacroCount;
    if (notesOff || macro)
    {
        MidiEvent out = { .type = MidiEvent::Type::kControlChange,
                          .channel = static_cast<uint8_t>(i),
                          .data = {} };
        out.data.controlChange = { .id = notesOff ? kAllNotesOffCC : number, .value = value };
        notes.send(i, out, 0);
        return;
    }
    // tracker-cycles sends its controls again with every note.
    if (slot.params[number] == kNoParam || slot.voices == 0 || slot.controls[number] == value)
    {
        return;
    }
    slot.controls[number] = value;
    const int paramId = slot.params[number];
    const auto& param = slot.patchData->getMetadata().params[paramId];
    const float position = value / 127.0f;
    if (param.isEnum)
    {
        const float min = param.minValue;
        const float max = param.maxValue;
        slot.patchData->setParamValue(
          paramId, std::round(min + position * (max - min)), Patch::ParamChangeSource::kMidiPort);
    }
    else
    {
        slot.patchData->setParamValueEditMapped(
          paramId, position, Patch::ParamChangeSource::kMidiPort);
    }
}

// ---------------------------------------------------------------- audio interrupt: rendering

void SynthModule::renderSlot(int i)
{
    static StereoBlock main;
    static StereoBlock aux;

    auto& slot = slots[i];
    const float level = levelToGain(slot.level);
    const std::array<float, 2> target = { level * std::min(1.0f, 2.0f - 2.0f * slot.pan),
                                          level * std::min(1.0f, 2.0f * slot.pan) };
    for (int b = 0; b < kBatch; b++)
    {
        std::array<AudioBufferRef, 2> auxRefs = { AudioBufferRef(aux[0]), AudioBufferRef(aux[1]) };
        synth->renderAudioBuffer({ AudioBufferRef(main[0]), AudioBufferRef(main[1]) },
                                 std::span<AudioBufferRef>(auxRefs),
                                 firstId + i);
        auto& to = mix[(blockCounter + b) % kBatch];
        for (int channel = 0; channel < 2; channel++)
        {
            const auto& from = slot.stereo ? main[channel] : main[0];
            float gain = slot.gain[channel];
            const float step = (target[channel] - gain) / polysynth::kAudioBufferSize;
            for (int s = 0; s < polysynth::kAudioBufferSize; s++)
            {
                gain += step;
                to[channel][s] += from[s] * gain;
            }
            slot.gain[channel] = target[channel];
        }
    }
}

void SynthModule::render(polysynth::AudioBufferStereoRef out)
{
    const uint32_t limit = kLimitUs * host.cyclesPerUs;
    if (!running || backlog > limit)
    {
        // Behind by a block: gives the main loop the time that late blocks took from it.
        if (running)
        {
            backlog -= limit;
            overloadCount = overloadCount + 1;
        }
        std::ranges::fill(out[0], 0.0f);
        std::ranges::fill(out[1], 0.0f);
        return;
    }

    const uint32_t start = host.cycles();

    // Neighbours take turns, so that every block gets half of the engines.
    const int turn = static_cast<int>(blockCounter % kBatch);
    auto forEachSlot = [this, turn](auto function)
    {
        for (int i = turn; i < kSlots; i += kBatch)
        {
            if (!slots[i].held && slots[i].state == SlotState::kReady)
            {
                function(i);
            }
        }
    };
    // Engines that had to wait go first, then the drums.
    int noteBudget = kNoteBudget;
    std::bitset<kSlots> handled;
    for (int pass = 0; pass < 3; pass++)
    {
        forEachSlot(
          [&](int i)
          {
              const bool now = pass == 0 ? slots[i].notesDeferred : pass == 1 ? slots[i].drums : true;
              if (now && !handled[i])
              {
                  handled[i] = true;
                  handleEvents(i, noteBudget);
              }
          });
    }
    forEachSlot(
      [this](int i)
      {
          if (slots[i].voices > 0)
          {
              renderSlot(i);
          }
      });

    auto& done = mix[blockCounter % kBatch];
    for (int channel = 0; channel < 2; channel++)
    {
        for (int s = 0; s < polysynth::kAudioBufferSize; s++)
        {
            out[channel][s] = limitPeak(done[channel][s]);
        }
    }
    done = {};
    blockCounter++;

    backlog = std::max(backlog + (host.cycles() - start), limit) - limit;
}

#endif
