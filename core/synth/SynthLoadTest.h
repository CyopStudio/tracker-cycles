#pragma once
// Synth load test (test images only, -DSYNTH_LOAD_TEST): stacks synth engines and voices until
// the audio block runs out, once for each way of running them. See docs/synth_load_test.md.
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
#include "SynthLoadTestHeap.h"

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
    static constexpr int kMaxBatch = 4;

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

    // Audio interrupt: one block. Leaves silence in the buffers when nothing is being measured.
    void render(polysynth::AudioBufferStereoRef out);

  private:
    enum class State
    {
        kOff,
        kRound,
        kStep,
        kStepRun,
        kSummary,
        kDone,
    };

    // Written by the audio interrupt while a measurement runs.
    struct Stats
    {
        uint32_t blocks = 0;
        uint64_t sum = 0;
        uint32_t worst = 0;
        uint32_t overStock = 0;
        uint32_t overBlock = 0;
        uint32_t backlog = 0;
        uint32_t backlogWorst = 0;
        float peak = 0;
    };

    // The most engines (one voice each) and voices that met a limit.
    struct Fit
    {
        int engines = 0;
        int voices = 0;
        bool open = true;
    };

    struct Result
    {
        Fit stock;    // every block inside the stock budget
        Fit block;    // every block in time
        Fit buffered; // in time with one extra block of buffering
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
        SynthLoadTestHeap::Memory memory = SynthLoadTestHeap::Memory::kExternal;
        int typeId = 0;
        int voices = 0;
        int maxVoices = 1;
        bool drums = false;
        bool stereo = false;
        bool playing = false;
        bool noteDue = false;
    };

    void beginRound();
    void beginStep();
    void endStep();
    void endRound(const char* reason);
    void summary();

    bool setSlot(int slot, int typeId, const char* patchName);
    void setVoices(int slot, int voices);
    void run(int slots, int blocks);
    void stopRun();
    void sendNotes(int slot);
    void renderSlot(int slot, int blocks);
    [[nodiscard]] int findType(const char* name) const;
    [[nodiscard]] bool runFinished() const { return blocksLeft == 0 || overload; }
    void print(const char* format, ...) __attribute__((format(printf, 2, 3)));
    [[nodiscard]] unsigned us(uint64_t cycles) const;

    Host host{};
    std::shared_ptr<polysynth::Synth> synth;
    std::shared_ptr<polysynth::PatchStore> store;
    NoteSource notes;
    std::array<Slot, kSlots> slots;
    int firstId = 0;

    State state = State::kOff;
    static constexpr int kMaxRounds = 12;
    std::array<Result, kMaxRounds> results;
    int round = 0;
    int totalVoices = 0;
    int usedSlots = 0;
    int lineupCount = 0;
    std::array<int, kSlots> lineup{};
    int added = 0;
    int lateSteps = 0;

    // Shared with the audio interrupt.
    volatile int activeSlots = 0;
    volatile int blocksLeft = 0;
    volatile bool overload = false;
    uint32_t blockCounter = 0;
    int pause = 0;
    int batch = 1;
    bool spreadNotes = false;
    Stats stats;
};

#endif
