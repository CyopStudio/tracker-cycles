#pragma once
// The synth module (SYNTH_MODULE images only): 8 slots, each with a synth engine of its choice on
// its own MIDI channel. See docs/synth_module.md.
//
// This class only depends on the PolySynth API, so the same code runs on the device
// (SynthModuleDevice.cpp) and in the emulator (util/synth_module_emu/).
#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)

#include "PolySynth/Core.h"
#include "PolySynth/Instrument.h"
#include "PolySynth/MidiSource.h"
#include "PolySynth/Patch.h"
#include "PolySynth/PatchStore.h"
#include "PolySynth/Synth.h"

#include <array>
#include <atomic>
#include <bitset>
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
    static constexpr int kMaxPan = 50; // -50..50
    static constexpr int kScopePoints = 198;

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

    struct Out
    {
        polysynth::AudioBufferStereoRef main;
        polysynth::AudioBufferRef delay;
        polysynth::AudioBufferRef reverb;
        bool sends = false; // render() sets it: false = both are silent and weren't written
    };

    // ---- Main loop

    // A setup: the settings of all slots, and the patches that were changed without saving them.
    struct Setup
    {
        std::string settings; // what formatSettings() made, or empty
        std::string folder;   // where saveEdits() put the patches: a full path, or empty
    };
    // `store` has the patches by engine, `setupStore` takes full paths.
    void start(const Host& host,
               std::shared_ptr<polysynth::Synth> synth,
               std::shared_ptr<polysynth::PatchStore> store,
               std::shared_ptr<polysynth::PatchStore> setupStore,
               Setup setup);
    // Everything stops, and update() loads the slots again. Not while a slot is edited.
    void loadSetup(Setup setup);
    // Before formatSettings(), for a setup in this folder. The folder has to exist.
    bool saveEdits(const std::string& folder);
    // Loads engines and patches, one a call. Returns true when something to show has changed.
    bool update();

    // As in the plugin: "ACD".
    [[nodiscard]] const char* name(int slot) const { return slots[slot].engine; }
    [[nodiscard]] SlotState state(int slot) const { return slots[slot].state; }
    [[nodiscard]] int channel(int slot) const { return slots[slot].channel; } // 1..16
    [[nodiscard]] int voices(int slot) const { return slots[slot].voices; }
    [[nodiscard]] int level(int slot) const { return slots[slot].level; }
    [[nodiscard]] int pan(int slot) const { return slots[slot].pan; }
    [[nodiscard]] int reverb(int slot) const { return slots[slot].reverb; }
    [[nodiscard]] int delay(int slot) const { return slots[slot].delay; }
    [[nodiscard]] bool muted(int slot) const { return slots[slot].muted; }
    [[nodiscard]] bool soloed(int slot) const { return slots[slot].soloed; }
    [[nodiscard]] bool audible(int slot) const
    {
        return !slots[slot].muted && (soloCount == 0 || slots[slot].soloed);
    }
    // The name of the patch that is loaded or about to be. It needn't be in the list.
    [[nodiscard]] std::string patchName(int slot) const;
    // The sound is no longer what its patch file says.
    [[nodiscard]] bool edited(int slot) const { return slots[slot].edited; }
    [[nodiscard]] const polysynth::Patch* patch(int slot) const
    {
        return slots[slot].state == SlotState::kReady ? slots[slot].patchData.get() : nullptr;
    }
    // Changes whenever the slot gets another engine or patch.
    [[nodiscard]] uint32_t generation(int slot) const { return slots[slot].generation; }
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
    [[nodiscard]] int lastNote(int slot) const { return slots[slot].lastNote; }
    [[nodiscard]] bool noteHeld(int slot) const { return slots[slot].notesHeld; }
    // The loudest sample since the last call, at the slot's level.
    float takePeak(int slot);
    // Which slot to watch; -1 = none.
    void watch(int slot);
    // True when `points` got a new picture of the watched slot's sound: -127..127, scaled to fit.
    // `peak` is how loud it is, before the slot's level.
    bool takeScope(std::array<int8_t, kScopePoints>& points, float& peak);
    // Counts the times that the engines needed more than a block.
    [[nodiscard]] uint32_t overloads() const { return overloadCount; }

    void setChannel(int slot, int channel);
    void setVoices(int slot, int voices);
    void setLevel(int slot, int level);
    void setPan(int slot, int pan);
    void setReverb(int slot, int level);
    void setDelay(int slot, int level);
    // For playing: not in the settings. A synth is silent when it is muted, or when only others are
    // soloed. It goes on playing unheard, so that it comes back in the middle of its notes.
    void setMuted(int slot, bool muted) { slots[slot].muted = muted; }
    void setSoloed(int slot, bool soloed);
    void selectPatch(int slot, int patch);
    // 0..1 along the range that the patch editor shows.
    void setParam(int slot, int param, float position);
    // By hundredths of its range, or by options or semitones when it has those.
    void changeParam(int slot, int param, int by);
    void playNote(int slot, int note, bool on);
    void silenceSlot(int slot);
    void allNotesOff();
    // How long render() may take on average, from what the rest of the audio leaves.
    void setLimitUs(uint32_t us) { limitUs = us; }

    // ---- Editing with the stock patch editor, which works on the first stock synth part:
    // the part borrows the slot's instrument and patch (Synth::bindModuleSlot).

    struct Loan
    {
        int typeId = 0;
        std::shared_ptr<polysynth::Instrument> instrument;
        std::shared_ptr<polysynth::Patch> patch;
        std::string patchName;
        bool edited = false;
    };
    // While `busy` is true, the slot isn't played. Program changes don't reach it until endEdit.
    Loan beginEdit(int slot, const std::atomic<bool>* busy);
    // The editor put another patch, perhaps of another engine, into the instrument (busy).
    void adoptPatch(int typeId, std::shared_ptr<polysynth::Patch> patch, const std::string& name);
    // The editor saved the patch: there may be one more in the list.
    void patchSaved(const std::string& name);
    void endEdit(bool edited);
    [[nodiscard]] int editedSlot() const { return editing; }

    // A plugin is about to be replaced by a newer file: free what uses it, then load it again.
    void releaseEngine(int typeId);
    void reloadEngine(int typeId);
    void setMissingEngine(int slot, const char* engine);
    // Engines may have been added: try those that were missing again.
    void retryMissing();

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
    void render(Out& out);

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
        int typeId = 0;
        char engine[12] = {};
        bool drums = false;
        bool stereo = false;
        int maxVoices = 1;
        int patch = -1;        // its place in the list; -1 = not from there
        std::string patchTitle; // from the settings, until the engine has loaded
        bool edited = false;
        bool inSetup = false; // the setup's folder has the patch, with its changes
        uint32_t generation = 0;
        std::string patchNames;      // one after the other
        std::vector<uint16_t> patchNameEnds;
        std::array<uint8_t, kControls> params{}; // CC -> parameter

        // Shared with the audio interrupt.
        volatile int channel = 1;
        volatile int voices = 1;
        volatile int level = 0;
        volatile int pan = 0;
        volatile int reverb = 0;
        volatile int delay = 0;
        volatile bool muted = false;
        volatile bool soloed = false;
        volatile uint32_t noteCount = 0;
        volatile uint8_t lastNote = 60;
        volatile bool notesHeld = false;
        volatile float peak = 0;
        volatile bool held = true;       // the main loop is changing this slot: hands off
        volatile int patchRequest = -1;  // the slot is also held until this has loaded

        // Audio interrupt only (or with the slot held).
        EventQueue events;
        std::array<uint8_t, kControls> controls{}; // the last value of each CC
        // The macros for single steps, as the TB303's slide, accent and octave.
        struct StepMacro
        {
            uint8_t cc = 0;          // 0 = there is none
            uint8_t neutral = 0;     // changes nothing
            uint8_t param = kNoParam; // which one it moves
            bool moved = false;
            uint32_t block = 0; // when it came
        };
        std::array<StepMacro, 3> stepMacros{};
        bool notesDeferred = false;
        std::bitset<128> sounding; // notes that are held
        std::array<float, 2> gain{};
        std::array<float, 2> sendGain{}; // delay, reverb
    };

    // Catches the watched slot's sound for the screen.
    struct Scope
    {
        volatile int slot = -1;
        volatile bool ready = false; // the main loop's turn
        volatile float peak = 0;
        std::array<float, kScopePoints> points{};
        // Audio interrupt only.
        int count = -1; // -1 = waits for the wave to start
        int waited = 0;
        int step = 1;
        int skip = 0;
        float last = 0;
        float loudest = 0;
    };

    void loadSlot(int slot);
    void loadPatch(int slot, int patch);
    bool usePatch(int slot, int typeId, std::shared_ptr<polysynth::Patch> patch);
    void listPatches(int slot);
    [[nodiscard]] int findPatch(int slot, const std::string& name) const;
    [[nodiscard]] bool busy(int slot) const
    {
        return slots[slot].held ||
               (slot == editing && editorBusy != nullptr &&
                editorBusy->load(std::memory_order_acquire));
    }
    void mapControls(int slot);
    void findStepMacros(int slot);
    void endStepMacros(int slot);
    void applyVoices(int slot);
    void applySetup(Setup setup);
    [[nodiscard]] std::string setupPatch(int slot) const;
    void readSettings(const std::string& text);
    void hold(int slot);
    void letGo(int slot);
    [[nodiscard]] int findType(const std::string& name) const;

    void queue(int slot, const Event& event);
    void handleEvents(int slot, int& noteBudget);
    void handle(int slot, const Event& event);
    void control(int slot, uint8_t number, uint8_t value);
    void silence(int slot);
    void renderSlot(int slot);
    void addToScope(int slot, const float* samples);

    Host host{};
    std::shared_ptr<polysynth::Synth> synth;
    std::shared_ptr<polysynth::PatchStore> store;
    std::shared_ptr<polysynth::PatchStore> setupStore;
    std::string setupFolder;
    NoteSource notes;
    std::array<Slot, kSlots> slots;
    Scope scope;
    int firstId = 0;
    int loadedSlots = 0;
    volatile int editing = -1;
    const std::atomic<bool>* editorBusy = nullptr;
    volatile uint32_t limitUs = 2600; // a block (2902 us), less some room for the rest of the audio
    int sendTail = 0;                 // blocks until the sends are known to be silent

    volatile int soloCount = 0;
    volatile bool running = false;
    volatile uint32_t overloadCount = 0;
    uint32_t blockCounter = 0;
    uint32_t backlog = 0; // cycles
    float limiterGain = 1; // of the sum of all slots
};

#endif
