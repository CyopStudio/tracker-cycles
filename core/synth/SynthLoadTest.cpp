#if defined(SYNTH_LOAD_TEST) && defined(FEATURE_SYNTH)
#include "SynthLoadTest.h"
#include "SynthLoadTestHeap.h"

#include "synth_part_clip.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <numeric>

using polysynth::AudioBufferRef;
using polysynth::MidiEvent;

namespace
{
constexpr uint32_t kBlockUs = 2902;
constexpr uint32_t kBudgetUs = 2100;   // the stock limit: PolySynth::update mutes the synths above it
constexpr uint32_t kHardLimitUs = 2600; // leave the rest of the audio chain some room
constexpr int kNoteBlocks = 86;         // a new note (or chord) every 250 ms
constexpr int kPatchBlocks = kNoteBlocks;
constexpr int kStepBlocks = 4 * kNoteBlocks;
constexpr uint32_t kHeapForPatch = 64 * 1024;
constexpr uint32_t kHeapForVoice = 16 * 1024;
constexpr int kOutputShift = 8; // engines are added up at 1/8 each

constexpr std::array<int, 8> kChord = { 0, 7, 12, 16, 19, 24, 28, 31 };
constexpr std::array<int, 8> kRoot = { 36, 48, 55, 60, 43, 52, 64, 67 };
constexpr int kDrumNotes = 4;

int noteFor(int slot, int voice, bool drums)
{
    return drums ? 60 + voice : kRoot[slot] + kChord[voice];
}

void copyName(char* to, size_t size, const std::string& from)
{
    snprintf(to, size, "%s", from.c_str());
}
}

void SynthLoadTest::NoteSource::send(int slot, bool on, int note)
{
    MidiEvent event = { .type = on ? MidiEvent::Type::kNoteOn : MidiEvent::Type::kNoteOff,
                        .channel = static_cast<uint8_t>(slot),
                        .data = {} };
    event.data.note.note = static_cast<uint8_t>(note);
    event.data.note.velocity = on ? 127 : 0;
    if (slot < static_cast<int>(callbacks.size()))
    {
        if (auto callback = callbacks[slot].lock())
        {
            (*callback)(event, kExternalPortSourceIdsStart + note);
        }
    }
}

void SynthLoadTest::print(const char* format, ...)
{
    char line[200];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    host.report(line);
}

uint32_t SynthLoadTest::tenths(uint64_t cycles) const
{
    return static_cast<uint32_t>(cycles * 10 / host.cyclesPerUs);
}

#define US(cycles) static_cast<unsigned>(tenths(cycles) / 10), static_cast<unsigned>(tenths(cycles) % 10)

void SynthLoadTest::start(const Host& host_,
                          std::shared_ptr<polysynth::Synth> synth_,
                          std::shared_ptr<polysynth::PatchStore> store_)
{
    host = host_;
    synth = std::move(synth_);
    store = std::move(store_);

    SynthLoadTestHeap::Scope externalHeap;

    print("Synth load test\n");
    print("CPU %u MHz, audio block %u us, stock synth budget %u us\n",
          static_cast<unsigned>(host.cyclesPerUs),
          static_cast<unsigned>(kBlockUs),
          static_cast<unsigned>(kBudgetUs));
    print("Free internal heap at the start: %u bytes (patches go to external RAM here)\n",
          static_cast<unsigned>(host.freeHeap()));

    std::vector<std::pair<std::string, int>> types;
    for (int id : synth->getInstrumentTypeIds())
    {
        types.emplace_back(synth->getInstrumentName(id), id);
    }
    std::sort(types.begin(), types.end());
    for (const auto& [name, id] : types)
    {
        if (id > 0 && id < 1000 && name != "NONE" && !name.empty() && engineCount < kMaxEngines)
        {
            auto& e = engines[engineCount++];
            e.typeId = id;
            copyName(e.name, sizeof(e.name), name);
        }
    }
    if (engineCount == 0)
    {
        print("No synth engines found: /System/Synths is missing from the SD card.\n");
        host.screen("Synth load test", "No synth engines on the SD card", "Copy System/Synths");
        host.flushReport();
        state = State::kDone;
        return;
    }

    std::array<std::shared_ptr<polysynth::Instrument>, kSlots> instruments;
    for (int i = 0; i < kSlots; i++)
    {
        auto& instrument = slots[i].instrument;
        instrument = synth->createInstrument(i);
        instrument->connect(notes);
        instrument->setMidiChannel(i);
        instruments[i] = instrument;
    }
    firstId = host.attach(instruments);

    print("\n1. One voice of each engine, every patch on the card\n");
    print("   (us per block; averages count only the blocks in which the voice was sounding)\n");
    print("%-8s %7s %9s %9s %9s  %s\n",
          "engine", "patches", "typical", "heaviest", "worst blk", "heaviest patch");
    state = State::kEngine;
}

bool SynthLoadTest::update()
{
    // Everything the test allocates (patches, voices) lives in external RAM.
    SynthLoadTestHeap::Scope externalHeap;

    switch (state)
    {
        case State::kOff:
        case State::kDone: return false;
        case State::kEngine: beginEngine(); break;
        case State::kPatch: beginPatch(); break;
        case State::kPatchRun:
            if (runFinished())
            {
                endPatch();
            }
            break;
        case State::kRig: beginRig(); break;
        case State::kStep: beginStep(); break;
        case State::kStepRun:
            if (runFinished())
            {
                endStep();
            }
            break;
        case State::kSummary: summary(); break;
    }
    return state != State::kDone;
}

// ---------------------------------------------------------------- slots

// Audio is stopped (activeSlots == 0) whenever slots change, so nothing here needs a lock.
bool SynthLoadTest::setSlot(int idx, int engineIdx, const char* patchName)
{
    auto& slot = slots[idx];
    auto& e = engines[engineIdx];
    if (slot.engine != engineIdx)
    {
        if (SynthLoadTestHeap::available() < kHeapForPatch)
        {
            return false;
        }
        std::shared_ptr<polysynth::Patch> created = store->createPatch(e.typeId);
        if (created == nullptr)
        {
            return false;
        }
        slot.instrument->assignPatch(created);
        slot.patch = std::move(created);
        slot.engine = engineIdx;
        slot.drums = slot.patch->getMetadata().rendersAuxSends;
        e.drums = slot.drums;
        e.maxVoices = std::clamp(slot.patch->getMetadata().maxVoices, 1, kMaxVoicesPerSlot);
    }
    if (patchName[0] != '\0' && !store->loadPatch(patchName, *slot.patch, true))
    {
        return false;
    }
    return true;
}

void SynthLoadTest::setVoices(int idx, int voices)
{
    if (slots[idx].engine < 0)
    {
        return; // an instrument without a patch can't make voices
    }
    slots[idx].instrument->setVoiceCount(voices);
    slots[idx].voices = voices;
}

void SynthLoadTest::clearSlots()
{
    for (int i = 0; i < kSlots; i++)
    {
        if (slots[i].engine >= 0)
        {
            setVoices(i, 0);
        }
    }
    totalVoices = 0;
    usedSlots = 0;
}

void SynthLoadTest::run(int slotCount, int blocks)
{
    host.lockAudio();
    stats = {};
    overload = false;
    blockCounter = 0;
    blocksLeft = blocks;
    activeSlots = slotCount;
    host.resetAudioUs();
    host.unlockAudio();
}

bool SynthLoadTest::runFinished() const
{
    return blocksLeft == 0 || overload;
}

void SynthLoadTest::stopRun()
{
    host.lockAudio();
    activeSlots = 0;
    host.unlockAudio();
    for (int i = 0; i < kSlots; i++)
    {
        if (slots[i].voices > 0)
        {
            slots[i].instrument->reset();
        }
    }
}

// ---------------------------------------------------------------- audio interrupt

void SynthLoadTest::render(polysynth::AudioBufferStereoRef out)
{
    std::fill(out[0].begin(), out[0].end(), 0.0f);
    std::fill(out[1].begin(), out[1].end(), 0.0f);

    const int count = activeSlots;
    if (count == 0 || blocksLeft == 0 || overload)
    {
        return;
    }

    static std::array<std::array<float, polysynth::kAudioBufferSize>, 2> main;
    static std::array<std::array<float, polysynth::kAudioBufferSize>, 2> aux;
    static std::array<std::array<int16_t, polysynth::kAudioBufferSize>, 2> converted;

    const uint32_t start = host.cycles();

    if (blockCounter % kNoteBlocks == 0)
    {
        for (int s = 0; s < count; s++)
        {
            const int n = slots[s].drums ? kDrumNotes : slots[s].voices;
            for (int v = 0; v < n; v++)
            {
                if (blockCounter > 0)
                {
                    notes.send(s, false, noteFor(s, v, slots[s].drums));
                }
            }
            for (int v = 0; v < n; v++)
            {
                notes.send(s, true, noteFor(s, v, slots[s].drums));
            }
        }
        stats.notesWorst = std::max(stats.notesWorst, host.cycles() - start);
    }

    const uint32_t hardLimit = kHardLimitUs * host.cyclesPerUs;
    bool active = false;
    for (int s = 0; s < count; s++)
    {
        std::array<AudioBufferRef, 2> auxRefs = { AudioBufferRef(aux[0]), AudioBufferRef(aux[1]) };
        synth->renderAudioBuffer({ AudioBufferRef(main[0]), AudioBufferRef(main[1]) },
                                 std::span<AudioBufferRef>(auxRefs),
                                 firstId + s);
        active = active || !synth->isInstrumentIdle(firstId + s);

        const bool stereo = slots[s].patch->getMetadata().outputChannels ==
                            polysynth::Patch::Metadata::OutputChannels::kStereo;
        // The conversion that PolySynth::update does for each part.
        part_clip::monoPart<polysynth::kAudioBufferSize>(
          main[0].data(), 0.5f, false, converted[0].data(), converted[1].data());
        const auto& right = stereo ? main[1] : main[0];
        for (int i = 0; i < polysynth::kAudioBufferSize; i++)
        {
            out[0][i] += main[0][i];
            out[1][i] += right[i];
        }

        if (host.cycles() - start > hardLimit)
        {
            overload = true;
            break;
        }
    }

    const uint32_t used = host.cycles() - start;
    for (int i = 0; i < polysynth::kAudioBufferSize; i++)
    {
        stats.peak = std::max(stats.peak, std::fabs(out[0][i]));
        for (auto& channel : out)
        {
            channel[i] = std::clamp(channel[i] * (1.0f / kOutputShift), -1.0f, 1.0f);
        }
    }

    stats.blocks++;
    if (active)
    {
        stats.activeBlocks++;
        stats.sum += used;
    }
    stats.worst = std::max(stats.worst, used);
    if (used > kBudgetUs * host.cyclesPerUs)
    {
        stats.overBudget++;
    }
    blockCounter++;
    blocksLeft = blocksLeft - 1;
}

// ---------------------------------------------------------------- 1. each engine

void SynthLoadTest::beginEngine()
{
    if (engine >= engineCount)
    {
        clearSlots();
        patchNames.clear();
        patchNames.shrink_to_fit();
        // One of each, and round again if there are fewer than 8 engines. OXIDE (samples) only
        // gets a place if one is left.
        for (int pass = 0; pass < 2 && lineupCount < kSlots; pass++)
        {
            for (int i = 0; i < engineCount && lineupCount < kSlots; i++)
            {
                const bool oxide = strcmp(engines[i].name, "OXIDE") == 0;
                if (oxide == (pass == 1) && engines[i].heaviestCycles > 0)
                {
                    lineup[lineupCount++] = i;
                }
            }
        }
        for (int i = 0; lineupCount > 0 && lineupCount < kSlots; i++)
        {
            lineup[lineupCount++] = lineup[i];
        }
        host.flushReport();
        state = lineupCount > 0 ? State::kRig : State::kSummary;
        return;
    }

    auto& e = engines[engine];
    host.screen("Synth load test 1/3", e.name, "timing every patch");
    patchNames.clear();
    for (auto name : store->listPatchesByType(e.typeId))
    {
        if (static_cast<int>(patchNames.size()) < kMaxPatches - 1)
        {
            patchNames.emplace_back(name);
        }
    }
    patchNames.insert(patchNames.begin(), std::string()); // the engine's init patch
    patchCycles.fill(0);
    patch = 0;

    setVoices(0, 0);
    const uint32_t before = SynthLoadTestHeap::available();
    if (!setSlot(0, engine, ""))
    {
        print("%-8s could not be loaded (free heap %u)\n", e.name, static_cast<unsigned>(before));
        engine++;
        return;
    }
    setVoices(0, 1);
    state = State::kPatch;
}

void SynthLoadTest::beginPatch()
{
    if (patch >= static_cast<int>(patchNames.size()))
    {
        endEngine();
        return;
    }
    if (!setSlot(0, engine, patchNames[patch].c_str()))
    {
        patch++;
        return;
    }
    run(1, kPatchBlocks);
    state = State::kPatchRun;
}

void SynthLoadTest::endPatch()
{
    stopRun();
    auto& e = engines[engine];
    // Silent patches (OXIDE's init patch has no sample) say nothing about the cost.
    if (stats.activeBlocks > 0 && stats.peak > 0.0f)
    {
        patchCycles[patch] = static_cast<uint32_t>(stats.sum / stats.activeBlocks);
        e.worstBlockCycles = std::max(e.worstBlockCycles, stats.worst);
        e.patches++;
    }
    patch++;
    state = State::kPatch;
}

void SynthLoadTest::endEngine()
{
    auto& e = engines[engine];
    std::array<int, kMaxPatches> order{};
    std::iota(order.begin(), order.end(), 0);
    const auto end = std::remove_if(
      order.begin(), order.end(), [this](int i) { return patchCycles[i] == 0; });
    std::sort(
      order.begin(), end, [this](int a, int b) { return patchCycles[a] < patchCycles[b]; });
    const int measured = static_cast<int>(end - order.begin());
    if (measured == 0)
    {
        print("%-8s made no sound with any patch\n", e.name);
    }
    else
    {
        const int typical = order[measured / 2];
        const int heaviest = order[measured - 1];
        e.typicalCycles = patchCycles[typical];
        e.heaviestCycles = patchCycles[heaviest];
        copyName(e.typicalPatch, sizeof(e.typicalPatch), patchNames[typical]);
        copyName(e.heaviestPatch, sizeof(e.heaviestPatch), patchNames[heaviest]);
        print("%-8s %7d %7u.%u %7u.%u %7u.%u  %s\n",
              e.name,
              measured,
              US(e.typicalCycles),
              US(e.heaviestCycles),
              US(e.worstBlockCycles),
              e.heaviestPatch[0] != '\0' ? e.heaviestPatch : "(init)");
    }
    host.flushReport();
    engine++;
    state = State::kEngine;
}

// ---------------------------------------------------------------- 2 and 3. engines together

void SynthLoadTest::beginRig()
{
    if (rig >= static_cast<int>(results.size()))
    {
        state = State::kSummary;
        return;
    }
    clearSlots();
    print("\n%d. Engines together, %s patches\n",
          rig + 2,
          rig == 0 ? "typical" : "the heaviest");
    print("   (a new note on every engine in the same block, 4 times a second)\n");
    print("%7s %6s %9s %9s %9s %6s %6s %6s  %s\n",
          "engines",
          "voices",
          "average",
          "worst blk",
          "notes",
          "over",
          "audio",
          "memory",
          "added");
    state = State::kStep;
}

void SynthLoadTest::beginStep()
{
    auto& result = results[rig];
    int added = -1;
    if (usedSlots < lineupCount)
    {
        added = usedSlots;
        const auto& e = engines[lineup[added]];
        if (!setSlot(added, lineup[added], rig == 0 ? e.typicalPatch : e.heaviestPatch))
        {
            result.stop = Stop::kMemory;
        }
        else
        {
            usedSlots++;
            setVoices(added, 1);
        }
    }
    else
    {
        // One more voice on the engine that has the fewest.
        for (int s = 0; s < usedSlots; s++)
        {
            if (slots[s].voices < engines[slots[s].engine].maxVoices &&
                (added < 0 || slots[s].voices < slots[added].voices))
            {
                added = s;
            }
        }
        if (added < 0)
        {
            result.stop = Stop::kAllVoices;
        }
        else if (SynthLoadTestHeap::available() < kHeapForVoice)
        {
            result.stop = Stop::kMemory;
        }
        else
        {
            setVoices(added, slots[added].voices + 1);
        }
    }

    if (result.stop != Stop::kNone)
    {
        if (result.stop == Stop::kMemory)
        {
            print("Stopped: not enough memory for the next one (free heap %u)\n",
                  static_cast<unsigned>(SynthLoadTestHeap::available()));
        }
        else
        {
            print("Stopped: every engine has all the voices it supports\n");
        }
        host.flushReport();
        rig++;
        state = State::kRig;
        return;
    }

    totalVoices++;
    char line[48];
    snprintf(line, sizeof(line), "%d engines, %d voices", usedSlots, totalVoices);
    host.screen(rig == 0 ? "Synth load test 2/3" : "Synth load test 3/3",
                line,
                rig == 0 ? "typical patches" : "heaviest patches");
    patch = added; // for endStep
    run(usedSlots, kStepBlocks);
    state = State::kStepRun;
}

void SynthLoadTest::endStep()
{
    int audioAverage = 0;
    int audioWorst = 0;
    host.audioUs(audioAverage, audioWorst);
    stopRun();

    auto& result = results[rig];
    const uint32_t average =
      stats.activeBlocks > 0 ? static_cast<uint32_t>(stats.sum / stats.activeBlocks) : 0;
    const auto& e = engines[slots[patch].engine];
    const char* name = rig == 0 ? e.typicalPatch : e.heaviestPatch;
    print("%7d %6d %7u.%u %7u.%u %7u.%u %6u %5d%% %5uK  %s %s%s\n",
          usedSlots,
          totalVoices,
          US(average),
          US(stats.worst),
          US(stats.notesWorst),
          static_cast<unsigned>(stats.overBudget),
          static_cast<int>(audioAverage * 100 / static_cast<int>(kBlockUs)),
          static_cast<unsigned>(SynthLoadTestHeap::used() / 1024),
          e.name,
          name[0] != '\0' ? name : "(init)",
          overload ? "  OVERLOAD" : "");

    if (!overload)
    {
        result.reachedEngines = usedSlots;
        result.reachedVoices = totalVoices;
        result.overBudget = result.overBudget || stats.overBudget > 0;
        if (!result.overBudget)
        {
            if (totalVoices == usedSlots)
            {
                result.engines = usedSlots;
            }
            result.voices = totalVoices;
        }
        if (average <= kBudgetUs * host.cyclesPerUs)
        {
            result.averageVoices = totalVoices;
        }
        state = State::kStep;
        return;
    }

    result.stop = Stop::kTime;
    print("Stopped: a block took more than %u us\n", static_cast<unsigned>(kHardLimitUs));
    host.flushReport();
    rig++;
    state = State::kRig;
}

void SynthLoadTest::summary()
{
    clearSlots();
    print("\nSummary (every block inside the stock %u us budget)\n",
          static_cast<unsigned>(kBudgetUs));
    char lines[2][64] = {};
    for (int i = 0; i < 2; i++)
    {
        const auto& r = results[i];
        const char* label = i == 0 ? "typical patches" : "heaviest patches";
        const char* stop = r.stop == Stop::kTime     ? "CPU"
                           : r.stop == Stop::kMemory ? "memory"
                                                     : "voice cap";
        print("%-17s %d engines with one voice each, %d voices in total "
              "(%d if only the average has to fit); ended by %s at %d voices\n",
              label,
              r.engines,
              r.voices,
              r.averageVoices,
              stop,
              r.reachedVoices);
        snprintf(lines[i],
                 sizeof(lines[i]),
                 "%s: %d eng, %d voices",
                 i == 0 ? "Typical" : "Heaviest",
                 r.engines,
                 r.voices);
    }
    print("\nTest finished\n");
    host.flushReport();
    host.screen("Done: /synth_load.txt", lines[0], lines[1]);
    state = State::kDone;
}

#endif
