#if defined(SYNTH_LOAD_TEST) && defined(FEATURE_SYNTH)
#include "SynthLoadTest.h"

#include "synth_part_clip.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

using polysynth::AudioBufferRef;
using polysynth::MidiEvent;
using SynthLoadTestHeap::Memory;

namespace
{
constexpr uint32_t kBlockUs = 2902;
constexpr uint32_t kStockUs = 2100; // the stock limit: PolySynth::update mutes the synths above it
constexpr uint32_t kLimitUs = 2600; // a block, less some room for the rest of the audio chain
constexpr uint32_t kAbortUs = 9000; // no point in going on
constexpr int kNoteBlocks = 86;     // a new note (or chord) every 250 ms
constexpr int kStepBlocks = 4 * kNoteBlocks;
constexpr uint32_t kHeapForPatch = 64 * 1024;
constexpr uint32_t kHeapForVoice = 16 * 1024;
constexpr float kOutputGain = 1.0f / 8.0f; // for each engine

constexpr std::array<int, 8> kChord = { 0, 7, 12, 16, 19, 24, 28, 31 };
constexpr std::array<int, 8> kRoot = { 36, 48, 55, 60, 43, 52, 64, 67 };
constexpr int kDrumNotes = 4;

// The typical (median) and heaviest patch of every engine, as measured on a Mini by the first
// version of this test.
struct Engine
{
    const char* name;
    const char* typical;
    const char* heaviest;
};
constexpr std::array<Engine, SynthLoadTest::kSlots> kEngines = { {
  { "ACD", "Kaini", "Portis Vibe" },
  { "CHIP", "Spooky", "Bossed" },
  { "DIRT", "80bass", "Churchpad" },
  { "FAT", "Mice Brass", "Bass Grooves" },
  { "PERC", "BrainPrance", "DiscoBiscuits" },
  { "PHZ", "Clocktowers", "LFO Bros" },
  { "VAP", "Bladerunner", "Falling" },
  { "WTFM", "Scanner Darkly", "Ether Key" },
} };

using Lineup = std::array<int8_t, SynthLoadTest::kSlots>; // indices of kEngines, -1 = no engine
constexpr Lineup kAll = { 0, 1, 2, 3, 4, 5, 6, 7 };
constexpr Lineup kFour = { 0, 3, 6, 7, -1, -1, -1, -1 };
constexpr Lineup kFourTwice = { 0, 0, 3, 3, 6, 6, 7, 7 };

struct Round
{
    const char* name;
    const char* title;
    Lineup lineup;
    bool heaviest;
    Memory memory;
    bool spreadNotes; // engines start their notes up to 3 blocks apart
    int batch;        // blocks that an engine renders in one go, every so many blocks
};
constexpr Round kRounds[] = {
    { "A", "as in test 1", kAll, false, Memory::kExternal, false, 1 },
    { "B", "fast memory", kAll, false, Memory::kFast, false, 1 },
    { "C", "fast memory, spread notes", kAll, false, Memory::kFast, true, 1 },
    { "D", "fast, spread, 2 blocks at a time", kAll, false, Memory::kFast, true, 2 },
    { "E", "fast, spread, 4 blocks at a time", kAll, false, Memory::kFast, true, 4 },
    { "F", "as D, heaviest patches", kAll, true, Memory::kFast, true, 2 },
    { "G", "as E, heaviest patches", kAll, true, Memory::kFast, true, 4 },
    { "H", "as C, 4 engines twice", kFourTwice, false, Memory::kFast, true, 1 },
    { "I", "as A, chords on 4 engines", kFour, false, Memory::kExternal, false, 1 },
    { "J", "as D, chords on 4 engines", kFour, false, Memory::kFast, true, 2 },
};
constexpr int kRoundCount = std::size(kRounds);

// The emulator can run a few rounds at a time.
#ifndef SYNTH_LOAD_TEST_ROUNDS
#define SYNTH_LOAD_TEST_ROUNDS "ABCDEFGHIJ"
#endif

int noteFor(int slot, int voice, bool drums)
{
    return drums ? 60 + voice : kRoot[slot] + kChord[voice];
}

// Engines take turns, and render ahead into this ring.
using StereoBlock = std::array<std::array<float, polysynth::kAudioBufferSize>, 2>;
std::array<StereoBlock, SynthLoadTest::kMaxBatch> mix;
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

unsigned SynthLoadTest::us(uint64_t cycles) const
{
    return static_cast<unsigned>(cycles / host.cyclesPerUs);
}

int SynthLoadTest::findType(const char* name) const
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

void SynthLoadTest::start(const Host& host_,
                          std::shared_ptr<polysynth::Synth> synth_,
                          std::shared_ptr<polysynth::PatchStore> store_)
{
    static_assert(kRoundCount <= kMaxRounds);
    host = host_;
    synth = std::move(synth_);
    store = std::move(store_);

    SynthLoadTestHeap::Scope externalHeap(Memory::kExternal);

    print("Synth load test 2\n");
    print("CPU %u MHz, audio block %u us, free internal heap %u bytes\n",
          static_cast<unsigned>(host.cyclesPerUs),
          static_cast<unsigned>(kBlockUs),
          static_cast<unsigned>(host.freeHeap()));
    print("Every engine gets a new note (or chord) 4 times a second. All times in us per block.\n");
    print("  >%u, >%u: blocks over the stock synth budget, and over a whole block less its other\n"
          "                work, out of %d\n",
          static_cast<unsigned>(kStockUs),
          static_cast<unsigned>(kLimitUs),
          kStepBlocks);
    print("  behind: the furthest the synths fell behind; one extra block of buffering absorbs %u\n",
          static_cast<unsigned>(kLimitUs));
    print("  audio: the whole audio chain, average, as a share of the block\n");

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
    state = State::kRound;
}

bool SynthLoadTest::update()
{
    switch (state)
    {
        case State::kOff:
        case State::kDone: return false;
        case State::kRound: beginRound(); break;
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
bool SynthLoadTest::setSlot(int idx, int typeId, const char* patchName)
{
    auto& slot = slots[idx];
    const Memory memory = kRounds[round].memory;
    if (slot.typeId != typeId || slot.memory != memory)
    {
        if (SynthLoadTestHeap::available() < kHeapForPatch)
        {
            return false;
        }
        std::shared_ptr<polysynth::Patch> created = store->createPatch(typeId);
        if (created == nullptr)
        {
            return false;
        }
        slot.instrument->assignPatch(created);
        slot.patch = std::move(created);
        slot.typeId = typeId;
        slot.memory = memory;
        const auto& metadata = slot.patch->getMetadata();
        slot.drums = metadata.rendersAuxSends;
        slot.stereo =
          metadata.outputChannels == polysynth::Patch::Metadata::OutputChannels::kStereo;
        slot.maxVoices = std::clamp(metadata.maxVoices, 1, kMaxVoicesPerSlot);
    }
    return store->loadPatch(patchName, *slot.patch, true);
}

void SynthLoadTest::setVoices(int idx, int voices)
{
    if (slots[idx].typeId == 0)
    {
        return; // an instrument without a patch can't make voices
    }
    SynthLoadTestHeap::Scope heap(
      slots[idx].memory == Memory::kFast ? Memory::kFastVoice : Memory::kExternal);
    slots[idx].instrument->setVoiceCount(voices);
    slots[idx].voices = voices;
}

void SynthLoadTest::run(int slotCount, int blocks)
{
    host.lockAudio();
    stats = {};
    overload = false;
    blockCounter = 0;
    pause = 0;
    batch = kRounds[round].batch;
    spreadNotes = kRounds[round].spreadNotes;
    for (auto& slot : slots)
    {
        slot.playing = false;
        slot.noteDue = false;
    }
    for (auto& block : mix)
    {
        block = {};
    }
    blocksLeft = blocks;
    activeSlots = slotCount;
    host.resetAudioUs();
    host.unlockAudio();
}

void SynthLoadTest::stopRun()
{
    host.lockAudio();
    activeSlots = 0;
    host.unlockAudio();
    for (auto& slot : slots)
    {
        if (slot.voices > 0)
        {
            slot.instrument->reset();
        }
    }
}

// ---------------------------------------------------------------- audio interrupt

void SynthLoadTest::sendNotes(int s)
{
    auto& slot = slots[s];
    const int count = slot.drums ? kDrumNotes : slot.voices;
    for (int v = 0; slot.playing && v < count; v++)
    {
        notes.send(s, false, noteFor(s, v, slot.drums));
    }
    for (int v = 0; v < count; v++)
    {
        notes.send(s, true, noteFor(s, v, slot.drums));
    }
    slot.playing = true;
    slot.noteDue = false;
}

void SynthLoadTest::renderSlot(int s, int blocks)
{
    static StereoBlock main;
    static StereoBlock aux;
    static std::array<std::array<int16_t, polysynth::kAudioBufferSize>, 2> converted;

    for (int b = 0; b < blocks; b++)
    {
        std::array<AudioBufferRef, 2> auxRefs = { AudioBufferRef(aux[0]), AudioBufferRef(aux[1]) };
        synth->renderAudioBuffer({ AudioBufferRef(main[0]), AudioBufferRef(main[1]) },
                                 std::span<AudioBufferRef>(auxRefs),
                                 firstId + s);
        // The conversion that PolySynth::update does for each part.
        part_clip::monoPart<polysynth::kAudioBufferSize>(
          main[0].data(), 0.5f, false, converted[0].data(), converted[1].data());

        auto& to = mix[(blockCounter + b) % kMaxBatch];
        const auto& right = slots[s].stereo ? main[1] : main[0];
        for (int i = 0; i < polysynth::kAudioBufferSize; i++)
        {
            to[0][i] += main[0][i];
            to[1][i] += right[i];
        }
    }
}

void SynthLoadTest::render(polysynth::AudioBufferStereoRef out)
{
    std::fill(out[0].begin(), out[0].end(), 0.0f);
    std::fill(out[1].begin(), out[1].end(), 0.0f);

    const int count = activeSlots;
    if (count == 0 || runFinished())
    {
        return;
    }
    if (pause > 0)
    {
        // Gives the main loop the time that a late block took from it.
        pause--;
        return;
    }

    const uint32_t start = host.cycles();

    for (int s = 0; s < count; s++)
    {
        // Spread: two engines a block, over 4 blocks.
        const uint32_t delay = spreadNotes ? s / 2 : 0;
        if (blockCounter % kNoteBlocks == delay)
        {
            slots[s].noteDue = true;
        }
        // Neighbours take turns, so that every block gets the same number of engines. All start
        // with block 0, but then an engine's first turn is a short one.
        const uint32_t turn = (blockCounter + s) % batch;
        if (turn != 0 && blockCounter != 0)
        {
            continue;
        }
        if (slots[s].noteDue)
        {
            sendNotes(s);
        }
        renderSlot(s, batch - static_cast<int>(turn));
    }

    const uint32_t used = host.cycles() - start;

    auto& done = mix[blockCounter % kMaxBatch];
    for (int channel = 0; channel < 2; channel++)
    {
        for (int i = 0; i < polysynth::kAudioBufferSize; i++)
        {
            const float sample = done[channel][i];
            stats.peak = std::max(stats.peak, std::fabs(sample));
            out[channel][i] = std::clamp(sample * kOutputGain, -1.0f, 1.0f);
        }
    }
    done = {};

    const uint32_t limit = kLimitUs * host.cyclesPerUs;
    // Block 0 is a full one for every engine, which only happens at the start of a batched run.
    if (batch == 1 || blockCounter >= static_cast<uint32_t>(kMaxBatch))
    {
        stats.blocks++;
        stats.sum += used;
        stats.worst = std::max(stats.worst, used);
        stats.overStock += used > kStockUs * host.cyclesPerUs ? 1 : 0;
        stats.overBlock += used > limit ? 1 : 0;
        stats.backlog = std::max(stats.backlog + used, limit) - limit;
        stats.backlogWorst = std::max(stats.backlogWorst, stats.backlog);
    }
    if (used > limit)
    {
        pause = static_cast<int>(used / (kBlockUs * host.cyclesPerUs)) + 1;
    }
    if (used > kAbortUs * host.cyclesPerUs)
    {
        overload = true;
    }
    blockCounter++;
    blocksLeft = blocksLeft - 1;
}

// ---------------------------------------------------------------- rounds

void SynthLoadTest::beginRound()
{
    while (round < kRoundCount && strchr(SYNTH_LOAD_TEST_ROUNDS, kRounds[round].name[0]) == nullptr)
    {
        round++;
    }
    if (round >= kRoundCount)
    {
        state = State::kSummary;
        return;
    }
    for (int i = 0; i < kSlots; i++)
    {
        setVoices(i, 0);
    }
    totalVoices = 0;
    usedSlots = 0;
    lateSteps = 0;
    lineupCount = 0;
    for (int e : kRounds[round].lineup)
    {
        if (e >= 0 && findType(kEngines[e].name) > 0)
        {
            lineup[lineupCount++] = e;
        }
    }
    if (lineupCount == 0)
    {
        print("No synth engines found: /System/Synths is missing from the SD card.\n");
        host.screen("Synth load test", "No synth engines on the SD card", "Copy System/Synths");
        host.flushReport();
        state = State::kDone;
        return;
    }
    print("\n%s. %s\n", kRounds[round].name, kRounds[round].title);
    print("%7s %6s %8s %6s %6s %6s %7s %6s %6s %6s  %s\n",
          "engines",
          "voices",
          "average",
          "worst",
          ">2100",
          ">2600",
          "behind",
          "audio",
          "fast",
          "ext",
          "added");
    state = State::kStep;
}

void SynthLoadTest::beginStep()
{
    const auto& config = kRounds[round];
    SynthLoadTestHeap::Scope heap(config.memory);

    if (usedSlots < lineupCount)
    {
        added = usedSlots;
        const auto& e = kEngines[lineup[added]];
        if (!setSlot(added, findType(e.name), config.heaviest ? e.heaviest : e.typical))
        {
            print("%s could not be loaded\n", e.name);
            endRound("a missing patch or no memory");
            return;
        }
        usedSlots++;
        setVoices(added, 1);
    }
    else
    {
        // One more voice on the engine that has the fewest.
        added = -1;
        for (int s = 0; s < usedSlots; s++)
        {
            if (slots[s].voices < slots[s].maxVoices &&
                (added < 0 || slots[s].voices < slots[added].voices))
            {
                added = s;
            }
        }
        if (added < 0)
        {
            endRound("every engine has all its voices");
            return;
        }
        if (SynthLoadTestHeap::available() < kHeapForVoice)
        {
            endRound("no memory");
            return;
        }
        setVoices(added, slots[added].voices + 1);
    }

    totalVoices++;
    char title[48];
    char line[48];
    snprintf(title, sizeof(title), "Synth load test %d/%d", round + 1, kRoundCount);
    snprintf(line, sizeof(line), "%d engines, %d voices", usedSlots, totalVoices);
    host.screen(title, config.title, line);
    run(usedSlots, kStepBlocks);
    state = State::kStepRun;
}

void SynthLoadTest::endStep()
{
    int audioAverage = 0;
    int audioWorst = 0;
    host.audioUs(audioAverage, audioWorst);
    stopRun();

    const auto average =
      stats.blocks > 0 ? static_cast<uint32_t>(stats.sum / stats.blocks) : stats.worst;
    const uint32_t limit = kLimitUs * host.cyclesPerUs;
    print("%7d %6d %8u %6u %6u %6u %7u %5d%% %5uK %5uK  %s%s%s\n",
          usedSlots,
          totalVoices,
          us(average),
          us(stats.worst),
          static_cast<unsigned>(stats.overStock),
          static_cast<unsigned>(stats.overBlock),
          us(stats.backlogWorst),
          audioAverage * 100 / static_cast<int>(kBlockUs),
          static_cast<unsigned>(SynthLoadTestHeap::usedFast() / 1024),
          static_cast<unsigned>(SynthLoadTestHeap::usedExternal() / 1024),
          kEngines[lineup[added]].name,
          stats.peak > 0.0f ? "" : "  SILENT",
          overload ? "  OVERLOAD" : "");

    auto mark = [this](Fit& fit, bool met)
    {
        fit.open = fit.open && met && !overload;
        if (fit.open)
        {
            fit.engines = usedSlots;
            fit.voices = totalVoices;
        }
    };
    auto& result = results[round];
    mark(result.stock, stats.overStock == 0);
    mark(result.block, stats.overBlock == 0);
    mark(result.buffered, stats.backlogWorst <= limit);

    lateSteps = stats.backlogWorst > limit ? lateSteps + 1 : 0;
    if (overload || average > limit || (usedSlots == lineupCount && lateSteps >= 2))
    {
        endRound("CPU");
        return;
    }
    state = State::kStep;
}

void SynthLoadTest::endRound(const char* reason)
{
    print("Ended by: %s\n", reason);
    host.flushReport();
    round++;
    state = State::kRound;
}

void SynthLoadTest::summary()
{
    print("\nSummary: engines / voices that fit\n");
    print("   %-34s %11s %11s %13s\n", "", "every block", "every block", "1 extra block");
    print("   %-34s %11s %11s %13s\n", "", "<= 2100 us", "<= 2600 us", "of buffering");
    char lines[2][64] = {};
    for (int i = 0; i < kRoundCount; i++)
    {
        const auto& r = results[i];
        print("%s  %-34s %6d / %2d %6d / %2d %8d / %2d\n",
              kRounds[i].name,
              kRounds[i].title,
              r.stock.engines,
              r.stock.voices,
              r.block.engines,
              r.block.voices,
              r.buffered.engines,
              r.buffered.voices);
        // The screen has room for two: the heaviest patches, and chords.
        const int line = i == 5 ? 0 : i == 9 ? 1 : -1;
        if (line >= 0)
        {
            snprintf(lines[line],
                     sizeof(lines[line]),
                     "%s: %d engines, %d voices",
                     kRounds[i].name,
                     r.block.engines,
                     r.block.voices);
        }
    }
    print("\nTest finished\n");
    host.flushReport();
    host.screen("Done: /synth_load.txt", lines[0], lines[1]);
    state = State::kDone;
}

#endif
