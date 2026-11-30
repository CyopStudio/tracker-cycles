// tracker-polix: MIDI mirror of the Metropolix outputs (plan §5.1, decisions D3/D6/D7).
// Turns engine events into MIDI for a generic MIDI-to-CV converter:
//  * TRK 1/2 pitch + gate -> note on/off on the track's channel; legato notes overlap
//    (new note on, then old note off) so the converter keeps its gate high.
//  * Pitch Offset and slides -> pitch bend (the converter's bend range must match).
//  * CV lanes and MOD lanes -> CC (send on change, rate limited).
//  * OUT A / OUT B -> CC (continuous types, gates and triggers) or a note (gates and triggers).
// Portable (no tracker headers): the firmware glue supplies a MidiWriter.
#pragma once
#include <stdint.h>

#include "../engine/polix_engine.h"

namespace polix
{

class MidiWriter
{
  public:
    virtual ~MidiWriter() = default;
    virtual void noteOn(uint8_t channel, uint8_t note, uint8_t velocity) = 0; // channel 1..16
    virtual void noteOff(uint8_t channel, uint8_t note) = 0;
    virtual void controlChange(uint8_t channel, uint8_t cc, uint8_t value) = 0;
    virtual void pitchBend(uint8_t channel, int value) = 0; // -8192..8191
};

enum class SlideMidi : uint8_t
{
    Bend, // glide with pitch bend (falls back to a jump if the interval exceeds the bend range)
    Ccs,  // Slide Toggle CC 127/0 per note (the converter / synth glides)
    Off,
};

struct MidiOutSettings
{
    uint8_t trackChannel[kNoteTracks] = { 1, 2 }; // 0 = off
    uint8_t zeroVoltNote = 24;                    // MIDI note for pitch 0 (C0 = 0 V)
    uint8_t bendRange = 2;                        // semitones, 1..24
    SlideMidi slide[kNoteTracks] = { SlideMidi::Bend, SlideMidi::Bend };
    uint8_t slideToggleCc[kNoteTracks] = { 0, 0 }; // 0 = off
    uint8_t cvCc[kNoteTracks] = { 0, 0 };          // 0 = off
    uint8_t laneChannel[kModLanes] = {};           // 0 = off
    uint8_t laneCc[kModLanes] = { 20, 21, 22, 23, 24, 25, 26, 27 };
    uint8_t ccIntervalMs = 10; // minimum time between two updates of one CC / bend
    // OUT A / OUT B: channel (0 = off), CC (0 = off), note for gate / trigger types (0 = use the CC)
    uint8_t outChannel[2] = {};
    uint8_t outCc[2] = { 1, 2 };
    uint8_t outNote[2] = {};
};

// Volts to a 7-bit CC: bipolar -5..+5 V -> 0..127 (64 = 0 V), unipolar 0..5 V -> 0..127.
uint8_t voltsToCc(float volts, bool bipolar);

class MidiOut : public EngineSink
{
  public:
    void setWriter(MidiWriter* w) { writer = w; }
    void setSettings(const MidiOutSettings& s) { settings = s; }
    const MidiOutSettings& getSettings() const { return settings; }

    // EngineSink
    void noteOn(int track, const NoteOut& note) override;
    void noteOff(int track) override;
    void pitchChange(int track, float pitch, float slideSeconds) override;
    void trigger(Trig trig, int source) override;

    // Called once per audio block: advances bend glides and sends CV/MOD lane CCs.
    void update(float seconds, const Engine& engine, const Preset& preset);
    // All notes off (transport stop, settings change).
    void allNotesOff();

  private:
    struct TrackState
    {
        int note = -1;          // sounding MIDI note, -1 none
        uint8_t channel = 0;    // channel the note was sent on
        float lastPitch = 0.0f; // engine pitch of the last note
        bool hasPitch = false;
        float bendNow = 0.0f;   // semitones currently applied by bend
        float bendFrom = 0.0f, bendTo = 0.0f;
        float glideElapsed = 0.0f, glideTime = 0.0f;
        int sentBend = 0x7FFF;  // last bend value sent
        float sinceBend = 1.0f; // seconds since the last bend message
        int sentCv = -1;
        float sinceCv = 1.0f;
    };

    void sendBend(int track, bool force);
    void updateOut(int o, float seconds, const Engine& engine, const Preset& preset);
    void outLevel(int o, bool high); // gate / trigger edge on OUT o (note or CC)
    int bendValue(float semis) const;

    MidiWriter* writer = nullptr;
    MidiOutSettings settings;
    TrackState trk[kNoteTracks];
    int sentLane[kModLanes] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    float sinceLane[kModLanes] = {};

    // Triggers since the last update(), latched per kind (bit per track / lane).
    uint8_t trigFirst = 0, trigLast = 0, trigNewStage = 0, trigLaneClock = 0;
    bool trigReset = false;
    struct OutState
    {
        bool high = false;      // gate / trigger currently high
        uint8_t channel = 0;    // where `high` was sent
        uint8_t note = 0;       // 0 = sent as CC
        uint8_t cc = 0;
        int sent = -1;          // last continuous CC value
        float since = 1.0f;
        bool cvHigh = false;    // Mod Trigs: previous CV lane gate state
    } out[2];
};

} // namespace polix
