#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "SynthModule.h"

#include "SynthModuleHeap.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

using polysynth::AudioBufferRef;
using polysynth::MidiEvent;
using polysynth::Patch;
using SynthModuleHeap::Memory;

namespace
{
constexpr int kNoteBudget = 2; // engines that may start notes in one block: starts cost most
constexpr int kDefaultLevel = 60;
constexpr size_t kHeapForPatch = 64 * 1024;
constexpr size_t kHeapForVoice = 16 * 1024;

constexpr uint8_t kVolumeCC = 7;
constexpr uint8_t kReverbCC = 8;
constexpr uint8_t kDelayCC = 9;
constexpr uint8_t kPanCC = 10;
constexpr uint8_t kAllSoundOffCC = 120;
constexpr uint8_t kAllNotesOffCC = 123;

// The drum engine's own CC numbers repeat for each of its drums. Here, parameter N is on this + N.
constexpr int kDrumControlStart = 12;
// Where the other engines' parameters without a CC number of their own go, in order.
constexpr std::pair<int, int> kExtraControls[] = { { 84, 101 }, { 108, 119 } };

struct Default
{
    const char* engine;
    int channel; // these leave the channels of the tracker-cycles example rig alone
    const char* patch;
};
constexpr std::array<Default, SynthModule::kSlots> kDefaults = { {
  { "ACD", 7, "Kaini" },
  { "CHIP", 9, "Spooky" },
  { "DIRT", 11, "80bass" },
  { "FAT", 12, "Mice Brass" },
  { "PERC", 13, "BrainPrance" },
  { "PHZ", 14, "Clocktowers" },
  { "VAP", 15, "Bladerunner" },
  { "WTFM", 16, "Scanner Darkly" },
} };

// Engines take turns, and render ahead into these rings. The effects get what is sent to them in
// mono, as from the stock synth parts.
using StereoBlock = std::array<std::array<float, polysynth::kAudioBufferSize>, 2>;
std::array<StereoBlock, 2> mix;
std::array<StereoBlock, 2>* sendMix = nullptr; // [ring][delay, reverb]; not in the fastest RAM

bool sameEngine(std::string_view a, std::string_view b)
{
    return std::ranges::equal(
      a,
      b,
      [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}

float levelToGain(int level)
{
    const float x = static_cast<float>(level) / SynthModule::kMaxLevel;
    return x * x;
}

// Some patches are far louder than 1, and count on the stock firmware's soft clip of each synth part
// (synth_part_clip.h). The same here, before the slot's level: then one synth can't push all the
// others into distortion.
void clipLikeStock(std::array<float, polysynth::kAudioBufferSize>& samples)
{
    for (float& sample : samples)
    {
        const float x = std::clamp(sample, -1.5f, 1.5f);
        sample = x - x * x * x * (1.0f / 6.72f);
    }
}

constexpr float kCeiling = 0.9f;        // the loudest that the sum may get
constexpr float kLimiterRelease = 0.02f; // of the way back in each block: about 150 ms
constexpr int kLimiterAttack = 32;      // samples

// Catches what the limiter is too late for. Leaves everything up to the knee alone, and never
// reaches 1.
float limitPeak(float x)
{
    constexpr float kKnee = kCeiling;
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

std::string SynthModule::patchName(int slot) const
{
    const auto& s = slots[slot];
    const int request = s.patchRequest;
    return request >= 0 ? patchName(slot, request) : s.patchTitle;
}

int SynthModule::findPatch(int slot, const std::string& name) const
{
    const int count = patchCount(slot);
    for (int i = 0; i < count; i++)
    {
        if (patchName(slot, i) == name)
        {
            return i;
        }
    }
    return -1;
}

int SynthModule::findType(const std::string& name) const
{
    for (int id : synth->getInstrumentTypeIds())
    {
        if (id > 0 && sameEngine(synth->getInstrumentName(id), name))
        {
            return id;
        }
    }
    // Setups from before these engines had their names.
    static constexpr const char* kRenamed[][2] = { { "TB303", "CP303" }, { "PIANO", "CPiano" }, { "DX7", "CX7" } };
    for (const auto& [before, now] : kRenamed)
    {
        if (sameEngine(name, before))
        {
            return findType(now);
        }
    }
    return 0;
}

// ---------------------------------------------------------------- main loop: loading

void SynthModule::start(const Host& host_,
                        std::shared_ptr<polysynth::Synth> synth_,
                        std::shared_ptr<polysynth::PatchStore> store_,
                        std::shared_ptr<polysynth::PatchStore> setupStore_,
                        Setup setup)
{
    static_assert(kBatch == std::tuple_size_v<decltype(mix)>);
    host = host_;
    synth = std::move(synth_);
    store = std::move(store_);
    setupStore = std::move(setupStore_);

    sendMix = new std::array<StereoBlock, 2>{};

    SynthModuleHeap::Scope heap(Memory::kExternal);

    std::array<std::shared_ptr<polysynth::Instrument>, kSlots> instruments;
    for (int i = 0; i < kSlots; i++)
    {
        auto& slot = slots[i];
        slot.params.fill(kNoParam);
        slot.controls.fill(kUnknown);
        slot.instrument = synth->createInstrument(i);
        slot.instrument->connect(notes);
        slot.instrument->setMidiChannel(i);
        instruments[i] = slot.instrument;
    }
    applySetup(std::move(setup));
    firstId = host.attach(instruments);
    running = true;
}

// The slots have to be held.
void SynthModule::applySetup(Setup setup)
{
    setupFolder = std::move(setup.folder);
    for (int i = 0; i < kSlots; i++)
    {
        auto& slot = slots[i];
        snprintf(slot.engine, sizeof(slot.engine), "%s", kDefaults[i].engine);
        slot.channel = kDefaults[i].channel;
        slot.voices = 1;
        slot.level = kDefaultLevel;
        slot.pan = 0;
        slot.reverb = 0;
        slot.delay = 0;
        slot.patchTitle = kDefaults[i].patch;
        slot.inSetup = false;
        slot.edited = false;
    }
    readSettings(setup.settings);
}

void SynthModule::loadSetup(Setup setup)
{
    if (!running || editing >= 0)
    {
        return;
    }
    // The slots give all their memory back first, so that the engines get the same places in the
    // fast RAM as when the module starts. An instrument can't be without a patch.
    std::shared_ptr<Patch> none;
    for (int i = 0; i < kSlots; i++)
    {
        auto& slot = slots[i];
        hold(i);
        if (slot.instrument->getVoiceCount() > 0)
        {
            slot.instrument->setVoiceCount(0);
        }
        if (slot.state == SlotState::kReady && none == nullptr)
        {
            SynthModuleHeap::Scope heap(Memory::kExternal);
            none = store->createPatch(slot.typeId);
        }
        host.lockAudio();
        slot.state = SlotState::kLoading;
        slot.patchRequest = -1;
        slot.patch = -1;
        slot.events.clear();
        slot.notesDeferred = false;
        slot.sounding.reset();
        slot.notesHeld = false;
        slot.controls.fill(kUnknown);
        slot.muted = false;
        slot.soloed = false;
        host.unlockAudio();
        slot.generation++;
    }
    soloCount = 0;
    if (none != nullptr)
    {
        for (auto& slot : slots)
        {
            slot.instrument->assignPatch(none);
            slot.patchData = nullptr;
        }
    }
    SynthModuleHeap::Scope heap(Memory::kExternal);
    applySetup(std::move(setup));
    loadedSlots = 0;
}

std::string SynthModule::setupPatch(int i) const
{
    return setupFolder + "/" + std::to_string(i + 1);
}

bool SynthModule::saveEdits(const std::string& folder)
{
    while (running && loadedSlots < kSlots)
    {
        update();
    }
    update(); // patches that a program change asked for
    const bool sameFolder = folder == setupFolder;
    {
        SynthModuleHeap::Scope heap(Memory::kExternal);
        setupFolder = folder;
    }
    bool saved = true;
    for (int i = 0; i < kSlots; i++)
    {
        auto& slot = slots[i];
        if (slot.state == SlotState::kReady)
        {
            slot.inSetup = slot.edited && setupStore->savePatch(setupPatch(i), *slot.patchData);
            saved = saved && slot.inSetup == slot.edited;
        }
        else if (!sameFolder)
        {
            slot.inSetup = false;
        }
    }
    return saved;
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

// The slot has to be held.
void SynthModule::loadSlot(int i)
{
    auto& slot = slots[i];
    slot.state = SlotState::kMissing;
    slot.generation++;
    const int typeId = findType(slot.engine);
    if (typeId <= 0 || SynthModuleHeap::available() < kHeapForPatch)
    {
        return;
    }
    {
        SynthModuleHeap::Scope heap(Memory::kFast);
        std::shared_ptr<Patch> patch = store->createPatch(typeId);
        if (patch == nullptr || patch->getMetadata().instrumentTypeId != typeId)
        {
            return;
        }
        slot.instrument->assignPatch(patch);
        usePatch(i, typeId, std::move(patch));
    }
    applyVoices(i);

    slot.state = SlotState::kReady;
    const int listed = findPatch(i, slot.patchTitle);
    // The file may be left over from a setup of the same name that had another engine here.
    if (slot.inSetup &&
        setupStore->loadPatchInstrumentType(setupPatch(i)) ==
          static_cast<polysynth::InstrumentTypeId>(typeId) &&
        setupStore->loadPatch(setupPatch(i), *slot.patchData, false))
    {
        slot.patch = listed;
        slot.edited = true;
        letGo(i);
        return;
    }
    slot.inSetup = false;
    slot.edited = false;
    if (listed >= 0)
    {
        loadPatch(i, listed);
        return;
    }
    // Patches in folders aren't in the list.
    if (!slot.patchTitle.empty() && slot.patchTitle.find('/') != std::string::npos &&
        store->loadPatch(slot.patchTitle, *slot.patchData, false))
    {
        slot.patch = -1;
        letGo(i);
        return;
    }
    if (patchCount(i) > 0)
    {
        loadPatch(i, 0);
        return;
    }
    slot.patchTitle = "Init";
    letGo(i);
}

// What the slot has to know about the patch in its instrument. Returns true when the slot has
// another engine now.
bool SynthModule::usePatch(int i, int typeId, std::shared_ptr<Patch> patch)
{
    auto& slot = slots[i];
    const bool changed = slot.typeId != typeId || patchCount(i) == 0;
    slot.typeId = typeId;
    slot.patchData = std::move(patch);
    snprintf(slot.engine, sizeof(slot.engine), "%s", synth->getInstrumentName(typeId).c_str());
    const auto& metadata = slot.patchData->getMetadata();
    slot.drums = metadata.rendersAuxSends;
    slot.stereo = metadata.outputChannels == Patch::Metadata::OutputChannels::kStereo;
    slot.maxVoices = std::clamp(metadata.maxVoices, 1, kMaxVoices);
    slot.voices = std::min(static_cast<int>(slot.voices), slot.maxVoices);
    slot.generation++;
    mapControls(i);
    findStepMacros(i);
    if (changed)
    {
        listPatches(i);
    }
    return changed;
}

void SynthModule::listPatches(int i)
{
    auto& slot = slots[i];
    // Program changes pick patches by number, so the order must not depend on the SD card.
    auto names = store->listPatchesByType(slot.typeId);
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
    std::string joined;
    std::vector<uint16_t> ends;
    {
        SynthModuleHeap::Scope heap(Memory::kExternal);
        joined.reserve(length);
        ends.reserve(names.size());
        for (auto name : names)
        {
            joined += name;
            ends.push_back(static_cast<uint16_t>(joined.size()));
        }
    }
    // Program changes look at the length.
    host.lockAudio();
    slot.patchNames.swap(joined);
    slot.patchNameEnds.swap(ends);
    host.unlockAudio();
}

void SynthModule::mapControls(int i)
{
    auto& slot = slots[i];
    const auto& metadata = slot.patchData->getMetadata();
    const int count = std::min<int>(metadata.params.size(), kNoParam);
    slot.params.fill(kNoParam);
    if (slot.drums)
    {
        for (int p = 0; p < count && kDrumControlStart + p < Patch::Metadata::Macro::kMacroCCStart; p++)
        {
            slot.params[kDrumControlStart + p] = static_cast<uint8_t>(p);
        }
        return;
    }
    std::bitset<kNoParam> mapped; // by parameter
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

// The macros that move nothing but one of the parameters called "Step ...". They can be assigned in
// the patch editor, so this is for each patch. The slot has to be held, or the audio locked.
void SynthModule::findStepMacros(int i)
{
    auto& slot = slots[i];
    const auto& metadata = slot.patchData->getMetadata();
    slot.stepMacros = {};
    size_t found = 0;
    const int macros = std::min<int>(metadata.macros.size(), polysynth::kUserMacroCount);
    for (int m = 0; m < macros && found < slot.stepMacros.size(); m++)
    {
        int param = -1;
        int count = 0;
        for (const auto& modifier : metadata.macros[m].modifiers)
        {
            if (modifier.paramId)
            {
                param = *modifier.paramId;
                count++;
            }
        }
        if (count == 1 && param >= 0 && param < std::min<int>(metadata.params.size(), kNoParam) &&
            metadata.params[param].displayName.starts_with("Step "))
        {
            slot.stepMacros[found++] = { .cc = static_cast<uint8_t>(Patch::Metadata::Macro::kMacroCCStart + m),
                                         .neutral = static_cast<uint8_t>(metadata.macros[m].bipolar ? 64 : 0),
                                         .param = static_cast<uint8_t>(param) };
        }
    }
}

// The slot has to be held.
void SynthModule::loadPatch(int i, int patch)
{
    auto& slot = slots[i];
    const std::string name = patchName(i, patch);
    const bool loaded = store->loadPatch(name, *slot.patchData, false);
    slot.controls.fill(kUnknown);
    if (loaded)
    {
        slot.patchTitle = name;
        slot.edited = false;
        slot.inSetup = false;
        slot.generation++;
    }
    host.lockAudio();
    findStepMacros(i);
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

// ---------------------------------------------------------------- main loop: controls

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

void SynthModule::setPan(int i, int pan)
{
    slots[i].pan = std::clamp(pan, -kMaxPan, kMaxPan);
}

void SynthModule::setReverb(int i, int level)
{
    slots[i].reverb = std::clamp(level, 0, kMaxLevel);
}

void SynthModule::setDelay(int i, int level)
{
    slots[i].delay = std::clamp(level, 0, kMaxLevel);
}

void SynthModule::setSoloed(int i, bool soloed)
{
    if (slots[i].soloed != soloed)
    {
        slots[i].soloed = soloed;
        soloCount = soloCount + (soloed ? 1 : -1);
    }
}

void SynthModule::setParam(int i, int param, float position)
{
    auto& slot = slots[i];
    if (slot.state != SlotState::kReady || slot.held)
    {
        return;
    }
    host.lockAudio();
    slot.patchData->setParamValueEditMapped(
      param, std::clamp(position, 0.0f, 1.0f), Patch::ParamChangeSource::kKnob);
    slot.controls.fill(kUnknown); // the next control change counts, even with its old value
    host.unlockAudio();
    slot.edited = true;
}

void SynthModule::changeParam(int i, int param, int by)
{
    const Patch* now = patch(i);
    if (now == nullptr || param < 0 || param >= static_cast<int>(now->getMetadata().params.size()))
    {
        return;
    }
    const auto& info = now->getMetadata().params[param];
    const float min = info.minValue;
    const float range = static_cast<float>(info.maxValue) - min;
    constexpr float kLongList = 20;
    constexpr float kTuning = 48; // the smallest one, two octaves up and down
    float steps = 100;
    if (info.isEnum && range > 0)
    {
        steps = range;
        by = range > kLongList ? by : std::clamp(by, -1, 1);
    }
    else if (min < 0 && range >= kTuning)
    {
        steps = range;
    }
    setParam(i,
             param,
             now->getParamValueEditMapped(param).value_or(0) + static_cast<float>(by) / steps);
}

void SynthModule::selectPatch(int i, int patch)
{
    auto& slot = slots[i];
    if (slot.state != SlotState::kReady || patchCount(i) == 0 || i == editing)
    {
        return;
    }
    host.lockAudio();
    slot.patchRequest = std::clamp(patch, 0, patchCount(i) - 1);
    slot.held = true;
    host.unlockAudio();
}

void SynthModule::playNote(int i, int note, bool on)
{
    host.lockAudio();
    queue(i, { on ? Message::kNoteOn : Message::kNoteOff, static_cast<uint8_t>(note & 0x7F), 100 });
    host.unlockAudio();
}

void SynthModule::silenceSlot(int i)
{
    host.lockAudio();
    silence(i);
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

// ---------------------------------------------------------------- main loop: what is on screen

float SynthModule::takePeak(int i)
{
    const float peak = slots[i].peak;
    slots[i].peak = 0;
    return peak;
}

void SynthModule::watch(int slot)
{
    if (!running)
    {
        return;
    }
    host.lockAudio();
    scope.slot = slot;
    scope.count = -1;
    scope.waited = 0;
    scope.ready = false;
    host.unlockAudio();
}

bool SynthModule::takeScope(std::array<int8_t, kScopePoints>& points, float& peak)
{
    if (!scope.ready)
    {
        return false;
    }
    float loudest = 1e-4f;
    for (float x : scope.points)
    {
        loudest = std::max(loudest, std::fabs(x));
    }
    peak = scope.peak;
    for (int i = 0; i < kScopePoints; i++)
    {
        points[i] = static_cast<int8_t>(std::lround(scope.points[i] / loudest * 127.0f));
    }
    scope.ready = false;
    return true;
}

// ---------------------------------------------------------------- main loop: the patch editor

SynthModule::Loan SynthModule::beginEdit(int i, const std::atomic<bool>* busy)
{
    auto& slot = slots[i];
    if (slot.state != SlotState::kReady || editing >= 0)
    {
        return {};
    }
    if (slot.patchRequest >= 0)
    {
        loadPatch(i, slot.patchRequest);
    }
    host.lockAudio();
    editorBusy = busy;
    editing = i;
    host.unlockAudio();
    return { .typeId = slot.typeId,
             .instrument = slot.instrument,
             .patch = slot.patchData,
             .patchName = slot.patchTitle,
             .edited = slot.edited };
}

void SynthModule::adoptPatch(int typeId, std::shared_ptr<Patch> patch, const std::string& name)
{
    const int i = editing;
    if (i < 0)
    {
        return;
    }
    auto& slot = slots[i];
    if (usePatch(i, typeId, std::move(patch)))
    {
        // Its events were for the engine that it had.
        host.lockAudio();
        slot.events.clear();
        slot.sounding.reset();
        slot.notesHeld = false;
        host.unlockAudio();
    }
    slot.controls.fill(kUnknown);
    slot.patchTitle = name;
    slot.patch = findPatch(i, name);
    slot.edited = false;
    slot.inSetup = false;
}

void SynthModule::patchSaved(const std::string& name)
{
    const int i = editing;
    if (i < 0)
    {
        return;
    }
    listPatches(i);
    slots[i].patchTitle = name;
    slots[i].patch = findPatch(i, name);
    slots[i].edited = false;
    slots[i].inSetup = false;
}

void SynthModule::endEdit(bool edited)
{
    const int i = editing;
    if (i < 0)
    {
        return;
    }
    slots[i].edited = edited;
    slots[i].voices = slots[i].instrument->getVoiceCount();
    host.lockAudio();
    slots[i].controls.fill(kUnknown);
    editing = -1;
    editorBusy = nullptr;
    findStepMacros(i);
    host.unlockAudio();
}

// ---------------------------------------------------------------- main loop: plugins

void SynthModule::releaseEngine(int typeId)
{
    for (int i = 0; i < kSlots; i++)
    {
        auto& slot = slots[i];
        if (slot.state == SlotState::kReady && slot.typeId == typeId)
        {
            hold(i);
            silence(i);
            slot.instrument->setVoiceCount(0);
            slot.state = SlotState::kLoading;
        }
    }
}

void SynthModule::reloadEngine(int typeId)
{
    for (int i = 0; i < kSlots; i++)
    {
        if (slots[i].state == SlotState::kLoading && slots[i].typeId == typeId && loadedSlots > i)
        {
            slots[i].patchRequest = -1;
            loadSlot(i);
        }
    }
}

void SynthModule::setMissingEngine(int i, const char* engine)
{
    if (slots[i].state == SlotState::kMissing && i < loadedSlots)
    {
        snprintf(slots[i].engine, sizeof(slots[i].engine), "%s", engine);
        slots[i].inSetup = false;
        loadSlot(i);
    }
}

void SynthModule::retryMissing()
{
    for (int i = 0; i < loadedSlots; i++)
    {
        if (slots[i].state == SlotState::kMissing)
        {
            loadSlot(i);
        }
    }
}

// ---------------------------------------------------------------- main loop: the settings file

std::string SynthModule::formatSettings() const
{
    std::string text = "-- Synth module settings (docs/synth_module.md). Saved from its screen.\n";
    for (int i = 0; i < kSlots; i++)
    {
        const auto& slot = slots[i];
        char line[160];
        snprintf(line,
                 sizeof(line),
                 "slot %d engine %-5s channel %-2d voices %d level %-3d pan %-3d reverb %-3d delay "
                 "%-3d%s patch ",
                 i + 1,
                 slot.engine,
                 slot.channel,
                 slot.voices,
                 slot.level,
                 slot.pan,
                 slot.reverb,
                 slot.delay,
                 slot.inSetup ? " edited 1" : "");
        text += line + slot.patchTitle + '\n';
    }
    return text;
}

// One slot a line: slot N [engine NAME] [channel N] [voices N] [level N] [pan N] [reverb N]
// [delay N] [patch THE REST OF THE LINE]. The first version had the engine's name instead of
// "slot N": those lines are for the slot that has this engine by default.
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
        std::string first = word();
        int index = -1;
        if (first == "slot")
        {
            index = static_cast<int>(strtol(word().c_str(), nullptr, 10)) - 1;
        }
        else
        {
            const auto* it = std::ranges::find_if(
              kDefaults, [&](const auto& d) { return sameEngine(first, d.engine); });
            index = it != kDefaults.end() ? static_cast<int>(it - kDefaults.begin()) : -1;
        }
        if (index < 0 || index >= kSlots)
        {
            continue;
        }
        auto& slot = slots[index];
        for (std::string key = word(); !key.empty(); key = word())
        {
            if (key == "patch")
            {
                pos = std::min(line.find_first_not_of(" \t", pos), line.size());
                slot.patchTitle = line.substr(pos);
                break;
            }
            const std::string value = word();
            if (key == "engine")
            {
                snprintf(slot.engine, sizeof(slot.engine), "%s", value.c_str());
                continue;
            }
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
            else if (key == "pan")
            {
                slot.pan = std::clamp(number, -kMaxPan, kMaxPan);
            }
            else if (key == "reverb")
            {
                slot.reverb = std::clamp(number, 0, kMaxLevel);
            }
            else if (key == "delay")
            {
                slot.delay = std::clamp(number, 0, kMaxLevel);
            }
            else if (key == "edited")
            {
                slot.inSetup = number != 0;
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
                 slot.engine,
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
    if (!busy(i))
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
    if (busy(i))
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
            if (event.data1 != slot.patch && event.data1 < patchCount(i) && i != editing)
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
            endStepMacros(i);
            slot.lastNote = event.data1;
            slot.noteCount = slot.noteCount + 1;
            slot.sounding[event.data1] = true;
            slot.notesHeld = true;
            break;
        case Message::kNoteOff:
            out.type = MidiEvent::Type::kNoteOff;
            out.data.note.velocity = 0;
            slot.sounding[event.data1] = false;
            slot.notesHeld = slot.sounding.any();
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

// Slide, accent and octave only count for the note they come with. The others go back to the patch's
// own. One that comes after its note is still in time: the engine starts the note again.
void SynthModule::endStepMacros(int i)
{
    // A sequencer that sends them first does so in the same step. Two batches of notes may be late.
    constexpr uint32_t kTogether = 9; // blocks, 26 ms
    for (auto& macro : slots[i].stepMacros)
    {
        if (macro.moved && blockCounter - macro.block > kTogether)
        {
            macro.moved = false;
            MidiEvent out = { .type = MidiEvent::Type::kControlChange, .channel = static_cast<uint8_t>(i), .data = {} };
            out.data.controlChange = { .id = macro.cc, .value = macro.neutral };
            notes.send(i, out, 0);
        }
    }
}

void SynthModule::control(int i, uint8_t number, uint8_t value)
{
    auto& slot = slots[i];
    for (auto& macro : slot.stepMacros)
    {
        // The parameter's own number does the same, so that it doesn't change the patch.
        if (macro.cc != 0 && (number == macro.cc || (number < kControls && slot.params[number] == macro.param)))
        {
            number = macro.cc;
            macro.moved = value != macro.neutral;
            macro.block = blockCounter;
            break;
        }
    }
    if (number == kVolumeCC)
    {
        slot.level = (value * kMaxLevel + 63) / 127;
        return;
    }
    if (number == kPanCC)
    {
        slot.pan = value <= 64 ? (value * kMaxPan + 32) / 64 - kMaxPan
                               : ((value - 64) * kMaxPan + 31) / 63;
        return;
    }
    if (number == kReverbCC || number == kDelayCC)
    {
        (number == kReverbCC ? slot.reverb : slot.delay) = (value * kMaxLevel + 63) / 127;
        return;
    }
    const bool notesOff = number == kAllSoundOffCC || number == kAllNotesOffCC;
    const bool macro = number >= Patch::Metadata::Macro::kMacroCCStart &&
                       number < Patch::Metadata::Macro::kMacroCCStart + polysynth::kUserMacroCount;
    if (notesOff)
    {
        slot.sounding.reset();
        slot.notesHeld = false;
    }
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
    const float level = audible(i) ? levelToGain(slot.level) : 0.0f;
    const float pan = static_cast<float>(slot.pan) / kMaxPan;
    const std::array<float, 2> target = { level * std::min(1.0f, 1.0f - pan),
                                          level * std::min(1.0f, 1.0f + pan) };
    const std::array<float, 2> sendTarget = { level * levelToGain(slot.delay),
                                              level * levelToGain(slot.reverb) };
    float peak = slot.peak;
    for (int b = 0; b < kBatch; b++)
    {
        std::array<AudioBufferRef, 2> auxRefs = { AudioBufferRef(aux[0]), AudioBufferRef(aux[1]) };
        synth->renderAudioBuffer({ AudioBufferRef(main[0]), AudioBufferRef(main[1]) },
                                 std::span<AudioBufferRef>(auxRefs),
                                 firstId + i);
        clipLikeStock(main[0]);
        if (slot.stereo)
        {
            clipLikeStock(main[1]);
        }
        if (slot.drums)
        {
            clipLikeStock(aux[0]);
            clipLikeStock(aux[1]);
        }
        const int ring = static_cast<int>((blockCounter + b) % kBatch);
        auto& to = mix[ring];
        for (int channel = 0; channel < 2; channel++)
        {
            const auto& from = slot.stereo ? main[channel] : main[0];
            float gain = slot.gain[channel];
            const float step = (target[channel] - gain) / polysynth::kAudioBufferSize;
            for (int s = 0; s < polysynth::kAudioBufferSize; s++)
            {
                gain += step;
                const float x = from[s] * gain;
                peak = std::max(peak, std::fabs(x));
                to[channel][s] += x;
            }
            slot.gain[channel] = target[channel];
        }
        for (int send = 0; send < 2; send++)
        {
            float gain = slot.sendGain[send];
            if (gain == 0.0f && sendTarget[send] == 0.0f)
            {
                continue;
            }
            // Drum engines have a send level for each drum, and render the sum for each effect.
            const auto& left = slot.drums ? aux[send] : main[0];
            const auto& right = !slot.drums && slot.stereo ? main[1] : left;
            auto& toSend = (*sendMix)[ring][send];
            const float step = (sendTarget[send] - gain) / polysynth::kAudioBufferSize;
            for (int s = 0; s < polysynth::kAudioBufferSize; s++)
            {
                gain += step;
                toSend[s] += (left[s] + right[s]) * 0.5f * gain;
            }
            slot.sendGain[send] = sendTarget[send];
            sendTail = kBatch + 1;
        }
        if (i == scope.slot)
        {
            addToScope(i, main[0].data());
        }
    }
    slot.peak = peak;
}

void SynthModule::addToScope(int i, const float* samples)
{
    if (scope.ready)
    {
        return;
    }
    constexpr int kPatience = 3000; // samples to wait for the wave to start
    constexpr float kDrumStart = 0.02f;
    const auto& slot = slots[i];
    for (int s = 0; s < polysynth::kAudioBufferSize; s++)
    {
        const float x = samples[s];
        if (scope.count < 0)
        {
            const float start = slot.drums ? kDrumStart : 0.0f;
            if ((scope.last <= start && x > start) || ++scope.waited > kPatience)
            {
                // Two and a half waves of the last note, or a tenth of a second of drums.
                const float hz = 440.0f * std::exp2((slot.lastNote - 69) / 12.0f);
                const float length = slot.drums ? 4410.0f : 2.5f * 44100.0f / hz;
                scope.step = std::clamp(static_cast<int>(length / kScopePoints + 0.5f), 1, 32);
                scope.count = 0;
                scope.skip = 0;
                scope.loudest = 0;
            }
        }
        scope.last = x;
        if (scope.count < 0)
        {
            continue;
        }
        scope.loudest = std::max(scope.loudest, std::fabs(x));
        if (scope.skip-- > 0)
        {
            continue;
        }
        scope.skip = scope.step - 1;
        scope.points[scope.count++] = x;
        if (scope.count == kScopePoints)
        {
            scope.count = -1;
            scope.waited = 0;
            scope.peak = scope.loudest;
            scope.ready = true;
            return;
        }
    }
}

void SynthModule::render(Out& out)
{
    const uint32_t limit = limitUs * host.cyclesPerUs;
    out.sends = false;
    if (!running || backlog > limit)
    {
        // Behind by a block: gives the main loop the time that late blocks took from it.
        if (running)
        {
            backlog -= limit;
            overloadCount = overloadCount + 1;
        }
        std::ranges::fill(out.main[0], 0.0f);
        std::ranges::fill(out.main[1], 0.0f);
        return;
    }

    const uint32_t start = host.cycles();

    // Neighbours take turns, so that every block gets half of the engines.
    const int turn = static_cast<int>(blockCounter % kBatch);
    auto forEachSlot = [this, turn](auto function)
    {
        for (int i = turn; i < kSlots; i += kBatch)
        {
            if (slots[i].state == SlotState::kReady && !busy(i))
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
    float loudest = kCeiling;
    for (const auto& channel : done)
    {
        for (float x : channel)
        {
            loudest = std::max(loudest, std::fabs(x));
        }
    }
    const float before = limiterGain;
    limiterGain = std::min(before + (1.0f - before) * kLimiterRelease, kCeiling / loudest);
    const float step = (limiterGain - before) / kLimiterAttack;
    for (int channel = 0; channel < 2; channel++)
    {
        float gain = before;
        for (int s = 0; s < polysynth::kAudioBufferSize; s++)
        {
            gain = s < kLimiterAttack ? gain + step : limiterGain;
            out.main[channel][s] = limitPeak(done[channel][s] * gain);
        }
    }
    done = {};
    if (sendTail > 0)
    {
        sendTail--;
        auto& sent = (*sendMix)[blockCounter % kBatch];
        for (int s = 0; s < polysynth::kAudioBufferSize; s++)
        {
            out.delay[s] = limitPeak(sent[0][s]);
            out.reverb[s] = limitPeak(sent[1][s]);
        }
        sent = {};
        out.sends = true;
    }
    blockCounter++;

    backlog = std::max(backlog + (host.cycles() - start), limit) - limit;
}

#endif
