#pragma once
// Synth load test (test images only, -DSYNTH_LOAD_TEST): times every synth engine and then
// stacks engines and voices until the audio block runs out. See docs/synth_load_test.md.
//
// This class only depends on the PolySynth API, so the same code runs on the Mini
// (SynthLoadTestDevice.cpp) and in the emulator (util/synth_load_emu/).
#if defined(SYNTH_LOAD_TEST) && defined(FEATURE_SYNTH)

#include "PolySynth/Core.h"
#include "PolySynth/Instrument.h"
#include "PolySynth/MidiSource.h"
#include "PolySynth/Patch.h"
#include "PolySynth/PatchStore.h"
#include "PolySynth/Synth.h"

#include <array>
#include <memory>
#include <span>
#include <string>
#include <vector>

class SynthLoadTest
{
  public:
    static constexpr int kSlots = 8;
    static constexpr int kMaxVoicesPerSlot = 8;
    static constexpr int kMaxEngines = 12;
    static constexpr int kMaxPatches = 100;

    struct Host
    {
        uint32_t (*cycles)();
        uint32_t cyclesPerUs;
        uint32_t (*freeHeap)();
        void (*lockAudio)();
        void (*unlockAudio)();
        // Whole audio callback, average and worst block since the last reset, in microseconds.
        void (*audioUs)(int& average, int& worst);
        void (*resetAudioUs)();
        void (*report)(const char* text);
        void (*flushReport)();
        void (*screen)(const char* line1, const char* line2, const char* line3);
        // Adds the test's instruments behind the stock ones; returns the id of the first.
        int (*attach)(std::span<std::shared_ptr<polysynth::Instrument>> instruments);
    };

    void start(const Host& host,
               std::shared_ptr<polysynth::Synth> synth,
               std::shared_ptr<polysynth::PatchStore> store);

    // Main loop. Returns false once the test has finished.
    bool update();

    [[nodiscard]] bool isRunning() const { return state != State::kOff && state != State::kDone; }

    // Audio interrupt: one block. Leaves silence in the buffers when nothing is being measured.
    void render(polysynth::AudioBufferStereoRef out);

  private:
    enum class State
    {
        kOff,
        kEngine,
        kPatch,
        kPatchRun,
        kRig,
        kStep,
        kStepRun,
        kSummary,
        kDone,
    };

    enum class Stop
    {
        kNone,
        kTime,
        kMemory,
        kAllVoices,
    };

    class NoteSource : public polysynth::MidiSource
    {
      public:
        NoteSource()
          : MidiSource(Type::kExternalPort)
        {
        }
        void subscribeMidiEvents(int, std::weak_ptr<MidiEventCallback> callback) override
        {
            callbacks.push_back(std::move(callback));
        }
        void send(int slot, bool on, int note);

      private:
        std::vector<std::weak_ptr<MidiEventCallback>> callbacks;
    };

    struct Slot
    {
        std::shared_ptr<polysynth::Instrument> instrument;
        std::shared_ptr<polysynth::Patch> patch;
        int engine = -1;
        int voices = 0;
        bool drums = false;
    };

    struct Engine
    {
        int typeId = 0;
        char name[24] = {};
        bool drums = false;
        int maxVoices = 1;
        int patches = 0;
        uint32_t typicalCycles = 0;
        uint32_t heaviestCycles = 0;
        uint32_t worstBlockCycles = 0;
        char typicalPatch[64] = {};
        char heaviestPatch[64] = {};
    };

    // Written by the audio interrupt while a measurement runs.
    struct Stats
    {
        uint32_t blocks = 0;
        uint32_t activeBlocks = 0;
        uint64_t sum = 0;
        uint32_t worst = 0;
        uint32_t notesWorst = 0;
        uint32_t overBudget = 0;
        float peak = 0;
    };

    struct RigResult
    {
        int engines = 0;       // most engines, one voice each, with every block in budget
        int voices = 0;        // most voices in total with every block in budget
        int averageVoices = 0; // most voices with the average in budget
        int reachedEngines = 0;
        int reachedVoices = 0;
        bool overBudget = false;
        Stop stop = Stop::kNone;
    };

    void beginEngine();
    void beginPatch();
    void endPatch();
    void endEngine();
    void beginRig();
    void beginStep();
    void endStep();
    void summary();

    bool setSlot(int slot, int engine, const char* patchName);
    void clearSlots();
    void setVoices(int slot, int voices);
    void run(int slots, int blocks);
    void stopRun();
    [[nodiscard]] bool runFinished() const;
    void print(const char* format, ...) __attribute__((format(printf, 2, 3)));
    [[nodiscard]] uint32_t tenths(uint64_t cycles) const; // 0.1 us

    Host host{};
    std::shared_ptr<polysynth::Synth> synth;
    std::shared_ptr<polysynth::PatchStore> store;
    NoteSource notes;
    std::array<Slot, kSlots> slots;
    int firstId = 0;

    State state = State::kOff;
    std::array<Engine, kMaxEngines> engines;
    int engineCount = 0;
    int engine = 0;
    int patch = 0;
    std::vector<std::string> patchNames;
    std::array<uint32_t, kMaxPatches> patchCycles{};
    std::array<int, kSlots> lineup{};
    int lineupCount = 0;
    int rig = 0;
    int totalVoices = 0;
    int usedSlots = 0;
    std::array<RigResult, 2> results;

    // Shared with the audio interrupt.
    volatile int activeSlots = 0;
    volatile int blocksLeft = 0;
    volatile bool overload = false;
    uint32_t blockCounter = 0;
    Stats stats;
};

#endif
