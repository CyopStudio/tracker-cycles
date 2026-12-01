// tracker-polix engine: the sequencer. Plays a Preset tick by tick (96 ticks per pulse) and
// reports notes, gates and triggers to an EngineSink; CV values are polled.
//
// Per global pulse: resets requested since the last pulse are applied (the Metropolix syncs
// RESET to the next pulse), MOD lanes step, modulation is summed per track, each note track
// steps (CLOCK DIV, then SWING delays every second track pulse), and a new stage schedules all
// its gate edges (warped by swing) for the ticks that follow.
//
// Loopy (manual p.39-45): while a loop is held the track's own player keeps advancing in the
// background; its pulse events are replaced by a linear sub-loop over the held stages (skips
// ignored, pulse counts and CLOCK DIV / swing honoured). On release playback resumes where the
// sequence would have been. Stage Player: audition() plays one stage while stopped.
//
// Not in this engine yet (later phases): preset loading and chains, randomize, Accum Reverse,
// BPM modulation (the host owns the tempo).
#pragma once
#include "polix_gates.h"
#include "polix_pitch.h"
#include "polix_preset.h"
#include "polix_rng.h"
#include "polix_track.h"

namespace polix
{

enum class Trig : uint8_t
{
    Clock,       // every global pulse (source -1)
    NewStage,    // source = track
    FirstPulse,  // source = track
    LastPulse,   // source = track
    GlobalReset, // source -1
    LaneClock,   // a MOD lane's (divided) clock pulse, source = lane
};

struct NoteOut
{
    float pitch = 0.0f;        // semitones above C0
    uint8_t velocity = 100;    // 0..127
    float slideSeconds = 0.0f; // glide into this pitch (0 = jump)
    bool legato = false;       // the previous gate is still high (tied): no gate-off before this note
};

class EngineSink
{
  public:
    virtual ~EngineSink() = default;
    virtual void noteOn(int track, const NoteOut& note) = 0;
    virtual void noteOff(int track) = 0;
    // Pitch change without a new gate (Rest Pitch = Update).
    virtual void pitchChange(int track, float pitch, float slideSeconds) = 0;
    virtual void trigger(Trig trig, int source) = 0;
};

// Scale in use (factory or user scale, root), with optional Scale (User) steps and root shift.
ScaleRef resolveScale(const Preset& p, const GlobalSettings& g, int userSteps, int rootShift, int* bottomPitch);
// The stage pitch as shown on the Note Overview (manual p.29): scale, sliders, override and
// transpose; no modulation or accumulation. Semitones above C0.
int displayPitch(const Preset& p, const GlobalSettings& g, int track, int stage);

class Engine
{
  public:
    // preset and settings are owned by the host and may be edited between ticks.
    void init(Preset* preset, GlobalSettings* settings, EngineSink* sink, uint32_t seed);

    // Transport. start() begins at the current position (after stop(true) that is the start).
    void start();
    void stop(bool resetPosition);
    bool isRunning() const { return running; }

    // Reset on the next pulse. mask: bit 0 = TRK 1, bit 1 = TRK 2, bit 2 = MOD lanes.
    // global = true honours each track's "Global Reset" setting (RESET button / jack).
    void requestReset(uint8_t mask, bool global);

    // Loopy: loop the stages first..second (second -1 = 1-finger) from the next track pulse;
    // first -1 releases it. LOOP PULSES comes from Preset::loopy.
    void setLoopy(int track, int first, int second);
    bool loopyActive(int track) const { return trk[track].loopy.active; }
    // Stage Player (only while stopped): gate on / off for one stage of a track.
    void audition(int track, int stage, bool on);

    // AUX X/Y/Z input voltage (before the attenuverter). Routing, tracks and the attenuverter
    // amount come from the preset (Preset::aux).
    void setAuxInput(int input, float volts);
    // Seconds per pulse at the current tempo (Tempo slides).
    void setPulseSeconds(float seconds) { pulseSeconds = seconds; }

    // Advances one tick (1/96 pulse).
    void tick();

    // Polled outputs.
    float trackCv(int track) const;   // volts
    float laneVolts(int lane) const;  // volts
    bool laneGate(int lane) const;
    bool trackOutSwap() const { return outSwap; }
    int currentStage(int track) const { return trk[track].stage; }
    int currentLaneStage(int lane) const { return lanes[lane].stage; }
    bool trackMuted(int track) const { return trk[track].mutedNow; }
    uint8_t trackVelocity(int track) const { return velocity(track); }
    uint32_t pulseCount() const { return globalPulses; }
    int pulseTick() const { return tickInPulse; } // 0..95 within the global pulse

  private:
    struct TrackRt
    {
        TrackPlayer player;
        Accumulator stageAcc[kStages];
        Accumulator trackAcc;
        ModBus bus;
        uint32_t trackPulseIndex = 0;
        int pendingDelay = -1;
        PulseEvent pending;
        // current stage
        int stage = -1;
        GateType gateType = GateType::Rest;
        Gate gates[kMaxStageGates];
        uint16_t onAt[kMaxStageGates];
        uint16_t offAt[kMaxStageGates];
        int gateCount = 0;
        uint32_t stageStart = 0;
        int openGate = -1;      // index of the gate that is high, -1 none
        bool gateHigh = false;
        bool tiedHigh = false;  // gate held over from the previous stage
        bool firstNoteDone = false;
        float slideForStage = 0.0f;
        bool acidSlideNext = false;
        float lastPitch = 0.0f;
        bool hasPitch = false;
        // CV lane
        float cvPrev = 0.0f, cvTarget = 0.0f;
        Ramp cvRamp = Ramp::Step;
        uint32_t cvStart = 0, cvStageTicks = 1, cvPulseTicks = 1;
        // modulation edge memory
        bool prevReset = false, prevAccumReset = false, prevSkipInvert = false;
        bool mutedNow = false;
        bool justReset = false;
        struct Loopy
        {
            int8_t reqA = -1, reqB = -1; // requested by the UI
            bool active = false;
            int8_t a = -1, b = -1;       // loop in use
            int8_t stage = -1;
            uint8_t idx = 0;             // next position in the span
            uint8_t remaining = 0;       // pulses left in the loop stage
            uint8_t inStage = 0;
            uint16_t pulses = 0;         // pulses since the loop (re)started
        } loopy;
    };

    struct LaneRt
    {
        TrackPlayer player;
        int stage = -1;
        float prev = 0.0f, target = 0.0f;
        bool ramp = false;
        uint32_t start = 0, ticks = 1;
    };

    void globalPulse();
    void resetTrack(int t, bool manual);
    void resetLanes();
    void buildBuses();
    TrackConfig trackConfig(int t) const;
    void trackPulse(int t, const PulseEvent& ev);
    PulseEvent loopyStep(int t, const PulseEvent& ev);
    void startStage(int t, int stage);
    void processEdges(int t);
    void accumulate(int t, int stage);
    float stagePitch(int t, int stage) const;
    uint8_t velocity(int t) const;
    void closeGate(int t);
    ScaleRef effectiveScale(const ModBus& bus, int* bottomPitch) const;
    uint32_t warp(int t, uint32_t x) const;

    Preset* p = nullptr;
    GlobalSettings* g = nullptr;
    EngineSink* sink = nullptr;
    Rng rng;
    TrackRt trk[kNoteTracks];
    LaneRt lanes[kModLanes];
    float auxVolts[kAuxInputs] = {};

    bool running = false;
    uint32_t now = 0;        // ticks since init
    int tickInPulse = 0;
    uint32_t globalPulses = 0;     // since the last global reset
    uint8_t resetMask = 0;
    bool resetGlobal = false;
    bool outSwap = false;
    float pulseSeconds = 0.125f;
};

} // namespace polix
