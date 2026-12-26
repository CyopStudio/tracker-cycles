#pragma once
// The synth module (SYNTH_MODULE images only): every synth engine at once, each on its own MIDI
// channel. See docs/synth_module.md.
//
// This class only depends on the PolySynth API, so the same code runs on the Mini
// (SynthModuleDevice.cpp) and in the emulator (util/synth_module_emu/).
#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)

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

class SynthModule
{
  public:
    static constexpr int kSlots = 8;
    static constexpr int kMaxVoices = 8; // for each engine
    static constexpr int kMaxLevel = 100;

    struct Host
    {
        uint32_t (*cycles)();
        uint32_t cyclesPerUs;
        void (*lockAudio)();
        void (*unlockAudio)();
        // Adds the module's instruments behind the stock ones; returns the id of the first.
        int (*attach)(std::span<std::shared_ptr<polysynth::Instrument>> instruments);
    };

    enum class SlotState : uint8_t
    {
        kLoading,
        kReady,
        kMissing, // the engine isn't on the SD card, or didn't load
    };

    // ---- Main loop

    // `settings` is what formatSettings() made, or empty.
    void start(const Host& host,
               std::shared_ptr<polysynth::Synth> synth,
               std::shared_ptr<polysynth::PatchStore> store,
               const std::string& settings);
    // Loads engines and patches, one a call. Returns true when something to show has changed.
    bool update();

    [[nodiscard]] static const char* name(int slot);
    [[nodiscard]] SlotState state(int slot) const { return slots[slot].state; }
    [[nodiscard]] int channel(int slot) const { return slots[slot].channel; } // 1..16
    [[nodiscard]] int voices(int slot) const { return slots[slot].voices; }
    [[nodiscard]] int level(int slot) const { return slots[slot].level; }
    // The one it is about to load, if any. -1 = none.
    [[nodiscard]] int patchIndex(int slot) const
    {
        const int request = slots[slot].patchRequest;
        return request >= 0 ? request : slots[slot].patch;
    }
    [[nodiscard]] int patchCount(int slot) const;
    [[nodiscard]] std::string patchName(int slot, int patch) const;
    // Counts the notes that the engine has started.
    [[nodiscard]] uint32_t noteCount(int slot) const { return slots[slot].noteCount; }
    // Counts the times that the engines needed more than a block.
    [[nodiscard]] uint32_t overloads() const { return overloadCount; }

    void setChannel(int slot, int channel);
    void setVoices(int slot, int voices);
    void setLevel(int slot, int level);
    void selectPatch(int slot, int patch);
    void testNote(int slot, bool on);
    void allNotesOff();

    [[nodiscard]] std::string formatSettings() const;
    // The CC numbers of every engine, for writing its MIDI identity.
    [[nodiscard]] std::string describeControls(int slot) const;

    // ---- Audio interrupt

    enum class Message : uint8_t
    {
        kNoteOff,
        kNoteOn,
        kControl,
        kProgram,
        kPressure,
        kBend, // data1 = low 7 bits, data2 = high 7 bits
    };
    void midi(Message message, int channel, uint8_t data1, uint8_t data2);
    // One block.
    void render(polysynth::AudioBufferStereoRef out);

  private:
    static constexpr int kBatch = 2; // blocks that an engine renders in one go
    static constexpr int kControls = 128;
    static constexpr uint8_t kNoParam = 0xFF;
    static constexpr uint8_t kUnknown = 0xFF; // no CC value

    struct Event
    {
        Message message;
        uint8_t data1;
        uint8_t data2;
    };

    class EventQueue
    {
      public:
        bool push(const Event& event);
        void pop() { head = (head + 1) % kSize; }
        void clear() { head = tail; }
        [[nodiscard]] bool empty() const { return head == tail; }
        [[nodiscard]] const Event& front() const { return events[head]; }

      private:
        static constexpr int kSize = 64;
        std::array<Event, kSize> events{};
        int head = 0;
        int tail = 0;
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
        void send(int slot, const polysynth::MidiEvent& event, int note);

      private:
        std::vector<std::weak_ptr<MidiEventCallback>> callbacks;
    };

    struct Slot
    {
        std::shared_ptr<polysynth::Instrument> instrument;
        std::shared_ptr<polysynth::Patch> patchData;
        SlotState state = SlotState::kLoading;
        bool drums = false;
        bool stereo = false;
        int maxVoices = 1;
        int patch = -1;
        std::string wantedPatchName; // from the settings, until the engine has loaded
        std::string patchNames;      // one after the other
        std::vector<uint16_t> patchNameEnds;
        std::array<uint8_t, kControls> params{}; // CC -> parameter

        // Shared with the audio interrupt.
        volatile int channel = 1;
        volatile int voices = 1;
        volatile int level = 0;
        volatile uint32_t noteCount = 0;
        volatile bool held = true;       // the main loop is changing this slot: hands off
        volatile int patchRequest = -1;  // the slot is also held until this has loaded

        // Audio interrupt only (or with the slot held).
        EventQueue events;
        std::array<uint8_t, kControls> controls{}; // the last value of each CC
        bool notesDeferred = false;
        uint8_t lastNote = 60;
        float pan = 0.5f;
        std::array<float, 2> gain{};
    };

    void loadSlot(int slot);
    void loadPatch(int slot, int patch);
    void listPatches(int slot, int typeId);
    void mapControls(int slot);
    void applyVoices(int slot);
    void readSettings(const std::string& text);
    void hold(int slot);
    void letGo(int slot);
    [[nodiscard]] int findType(const char* name) const;

    void queue(int slot, const Event& event);
    void handleEvents(int slot, int& noteBudget);
    void handle(int slot, const Event& event);
    void control(int slot, uint8_t number, uint8_t value);
    void silence(int slot);
    void renderSlot(int slot);

    Host host{};
    std::shared_ptr<polysynth::Synth> synth;
    std::shared_ptr<polysynth::PatchStore> store;
    NoteSource notes;
    std::array<Slot, kSlots> slots;
    int firstId = 0;
    int loadedSlots = 0;

    volatile bool running = false;
    volatile uint32_t overloadCount = 0;
    uint32_t blockCounter = 0;
    uint32_t backlog = 0; // cycles
};

#endif
