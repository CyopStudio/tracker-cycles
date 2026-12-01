// tracker-polix: firmware glue. Owns the engine, the preset in use and the MIDI output, and
// runs them from the audio callback on the tracker's clock (plan §5.3, D5/D10/D11).
#include "polix_host.h"

#include "Platform.h"
#include <new>
#include <stddef.h>
#include <string.h>
#include "mtConfig.h"
#include "mtMidi.h"
#include "mtStructs.h"

#include "../engine/polix_clock.h"
#include "../engine/polix_engine.h"
#include "../engine/polix_scale.h"
#include "../io/polix_midi_out.h"
#include "polix_transport.h"

using namespace polix;

namespace
{

// Internal RAM: the audio callback reads these every block (SDRAM is uncached on the MK66).
// They are raw zero-initialized storage, constructed in polixInit(): objects with default member
// initializers would be constant-initialized into .data, which lives in the nearly full lower
// SRAM bank on the MK66 (the linker checks the SRAM_L boundary). .bss of libTracker.a goes to the
// upper bank.
template<typename T>
struct Slot
{
    alignas(T) uint8_t bytes[sizeof(T)];
    T& get() { return *reinterpret_cast<T*>(bytes); }
};
Slot<Preset> s_presetSlot;
Slot<GlobalSettings> s_settingsSlot;
Slot<Engine> s_engineSlot;
Slot<MidiOut> s_midiOutSlot;
Slot<TickClock> s_clockSlot;
#define s_preset (s_presetSlot.get())
#define s_settings (s_settingsSlot.get())
#define s_engine (s_engineSlot.get())
#define s_midiOut (s_midiOutSlot.get())
#define s_clock (s_clockSlot.get())

volatile uint32_t s_pendingMidiClocks = 0;
bool s_initialized = false;
bool s_wasPlaying = false;
uint32_t s_gridTick = 0; // ticks since the transport started (96 per step)
volatile bool s_settingsDirty = true;
// MIDI in (written by the MIDI receive handlers, read in the audio tick).
volatile float s_auxIn[kAuxInputs];
volatile uint8_t s_auxNotesHeld[kAuxInputs];
// Stage Player requests from the UI, played in the audio tick (MIDI is sent from there).
struct AuditionReq
{
    uint8_t mask, stage, on;
};
AuditionReq s_audition[8];
volatile uint8_t s_auditionHead, s_auditionTail;
volatile uint8_t s_ctrlIn[2];
volatile uint8_t s_rootIn; // MIDI Root channel: pitch class + 1, 0 none
// CC learn (stopped): CCs to send from the audio tick.
struct LearnCc
{
    uint8_t ch, cc, value;
};
LearnCc s_learn[8];
volatile uint8_t s_learnHead, s_learnTail; // pending CTRL CC: value + 1, 0 = none (zero-init: no .data)
// Last applied copy of mtConfig.polix: the Config menu writes the struct directly, so changes are
// picked up by comparing it once per audio block (40 bytes).
decltype(mtConfig.polix) s_appliedConfig;

class PortWriter final : public MidiWriter
{
  public:
    void noteOn(uint8_t ch, uint8_t note, uint8_t vel) override
    {
        if (Midi* m = usb())
            m->sendNoteOn(note, vel, ch);
        if (Midi* m = jack())
            m->sendNoteOn(note, vel, ch);
    }
    void noteOff(uint8_t ch, uint8_t note) override
    {
        if (Midi* m = usb())
            m->sendNoteOff(note, 0, ch);
        if (Midi* m = jack())
            m->sendNoteOff(note, 0, ch);
    }
    void controlChange(uint8_t ch, uint8_t cc, uint8_t value) override
    {
        if (Midi* m = usb())
            m->sendControlChange(cc, value, ch);
        if (Midi* m = jack())
            m->sendControlChange(cc, value, ch);
    }
    void pitchBend(uint8_t ch, int value) override
    {
        if (Midi* m = usb())
            m->sendPitchBend(value, ch);
        if (Midi* m = jack())
            m->sendPitchBend(value, ch);
    }

  private:
    static Midi* usb() { return (mtConfig.polix.outPort & 1u) ? static_cast<Midi*>(midiUsbPort()) : nullptr; }
    static Midi* jack() { return (mtConfig.polix.outPort & 2u) ? static_cast<Midi*>(midiJackPort()) : nullptr; }
};

PortWriter s_writer;

uint8_t clampU8(int v, int lo, int hi)
{
    return static_cast<uint8_t>(v < lo ? lo : (v > hi ? hi : v));
}

void applySettings()
{
    const auto& c = mtConfig.polix;
    MidiOutSettings s;
    for (int t = 0; t < kNoteTracks; t++)
    {
        s.trackChannel[t] = c.trackChannel[t];
        s.slide[t] = static_cast<SlideMidi>(c.slideMode[t] > 2 ? 0 : c.slideMode[t]);
        s.slideToggleCc[t] = c.slideToggleCc[t];
        s.cvCc[t] = c.cvCc[t];
    }
    s.zeroVoltNote = c.zeroVoltNote;
    s.bendRange = c.bendRange;
    for (int l = 0; l < kModLanes; l++)
    {
        s.laneChannel[l] = c.laneChannel[l];
        s.laneCc[l] = c.laneCc[l];
    }
    s.ccIntervalMs = c.ccIntervalMs;
    for (int o = 0; o < 2; o++)
    {
        s.outChannel[o] = c.outChannel[o];
        s.outCc[o] = c.outCc[o];
        s.outNote[o] = c.outNote[o];
    }
    s.mxChannel = c.mxChannel;
    s.mxNotes = c.mxType == 0;
    s.mxMode = static_cast<MxMode>(c.mxMode);
    s.mxAssign = c.mxAssign;
    s.clkChannel = c.clkChannel;
    s.clkNote = c.clkNote;
    s.clkCc = c.clkCc;
    s.clkDiv = static_cast<uint16_t>(c.clkDivM1 + 1);
    s.clkOffset = c.clkOffset;
    s_midiOut.allNotesOff(); // channels may have changed: release notes on the old ones
    s_midiOut.setSettings(s);
}

// A small built-in sequence so Polix can be heard before it has a UI (phase 3) and presets
// (phase 7): C minor pentatonic over two octaves; TRK 2 plays the same stages as a pendulum at
// half speed, an octave down.
void loadDemoPreset(Preset& p)
{
    p = Preset{};
    p.scaleIndex = 22; // Minor Pentatonic
    p.root = 0;
    const uint16_t sliders[kStages] = { 0, 300, 520, 440, 700, 260, 860, 600 };
    const uint8_t pulses[kStages] = { 1, 1, 2, 1, 1, 1, 2, 1 };
    const GateType gates[kStages] = { GateType::Multi,  GateType::Single, GateType::Multi, GateType::Rest,
                                      GateType::Single, GateType::Multi,  GateType::Hold,  GateType::Single };
    for (int s = 0; s < kStages; s++)
    {
        p.panel.slider[s] = sliders[s];
        p.panel.pulseCount[s] = pulses[s];
        p.panel.gateType[s] = gates[s];
    }
    TrackData& t1 = p.track[0];
    t1.gateLength = 60;
    t1.stage[5].ratchets = 2;
    t1.stage[7].slide = true;
    t1.slideAmount = 40;
    TrackData& t2 = p.track[1];
    t2.order = Order::Pendulum;
    t2.clockDiv = 2;
    t2.transpose = -12;
    t2.gateLength = 85;
    t2.stage[0].accumAmount = 1;
    t2.accum.positive = 4;
}

using PolixConfig = decltype(mtConfig.polix);
// Older layouts of mtConfig.polix: their size, and how many leading bytes are still valid in
// the current layout (everything before the fields that were added after them).
// Layout 1 = phases 2-4, layout 2 = phases 5-7.
constexpr uint16_t kLayout1Size = 40;
constexpr uint16_t kLayout2Size = 64;
static_assert(offsetof(PolixConfig, inPort) == kLayout1Size - 1, "phase 5 fields follow the layout 1 fields");
static_assert(offsetof(PolixConfig, mxChannel) == kLayout2Size - 5, "phase 8 fields replace layout 2's reserved bytes");

void newFieldDefaults(PolixConfig& c)
{
    c.mxChannel = 0;
    c.mxType = 0;
    c.mxMode = 0;
    c.mxAssign = 0;
    c.clkChannel = 0;
    c.clkNote = 0;
    c.clkCc = 0;
    c.clkDivM1 = 0;
    c.clkOffset = 0;
    c.rootChannel = 0;
    c.inPort = 3;
    for (int i = 0; i < 3; i++)
    {
        c.auxChannel[i] = 0;
        c.auxSource[i] = 0;
        c.auxNumber[i] = static_cast<uint8_t>(16 + i); // CC 16/17/18 (general purpose)
    }
    c.ctrlChannel = 0;
    c.ctrlCc[0] = 14;
    c.ctrlCc[1] = 15;
    for (int o = 0; o < 2; o++)
    {
        c.outChannel[o] = 0;
        c.outCc[o] = static_cast<uint8_t>(1 + o);
        c.outNote[o] = 0;
    }
}

float ccVolts(uint8_t v)
{
    // bipolar: 0 -> -5 V, 64 -> 0 V, 127 -> +5 V (the inverse of the OUT mapping)
    return v >= 64 ? (v - 64) * 5.0f / 63.0f : (v - 64) * 5.0f / 64.0f;
}

} // namespace

void polixMidiIn(uint8_t port, uint8_t status, uint8_t channel, uint8_t d1, uint8_t d2)
{
    const auto& c = mtConfig.polix;
    if (!s_initialized || !(c.inPort & port))
        return;
    const bool noteOn = status == 0x90 && d2 > 0;
    const bool noteOff = status == 0x80 || (status == 0x90 && d2 == 0);
    for (int i = 0; i < kAuxInputs; i++)
    {
        if (c.auxChannel[i] == 0 || c.auxChannel[i] != channel)
            continue;
        switch (c.auxSource[i])
        {
            case 0: // CC
                if (status == 0xB0 && d1 == c.auxNumber[i])
                    s_auxIn[i] = ccVolts(d2);
                break;
            case 1: // note gate: held = +5 V
                if (d1 == c.auxNumber[i] && (noteOn || noteOff))
                {
                    if (noteOn)
                        s_auxNotesHeld[i] = static_cast<uint8_t>(s_auxNotesHeld[i] + 1);
                    else if (s_auxNotesHeld[i] > 0)
                        s_auxNotesHeld[i] = static_cast<uint8_t>(s_auxNotesHeld[i] - 1);
                    s_auxIn[i] = s_auxNotesHeld[i] ? 5.0f : 0.0f;
                }
                break;
            default: // note pitch: 1V/oct from the 0 V note, held after note off
                if (noteOn)
                    s_auxIn[i] = (static_cast<int>(d1) - static_cast<int>(c.zeroVoltNote)) / 12.0f;
                break;
        }
    }
    if (noteOn && c.rootChannel != 0 && c.rootChannel == channel)
        s_rootIn = static_cast<uint8_t>(d1 % 12 + 1);
    if (status == 0xB0 && c.ctrlChannel != 0 && c.ctrlChannel == channel)
        for (int k = 0; k < 2; k++)
            if (c.ctrlCc[k] != 0 && d1 == c.ctrlCc[k])
                s_ctrlIn[k] = static_cast<uint8_t>(d2 + 1);
}

void polixConfigDefaults()
{
    auto& c = mtConfig.polix;
    c = {};
    c.size = sizeof(c);
    c.run = 0;
    c.outPort = 3;
    c.trackChannel[0] = 1;
    c.trackChannel[1] = 2;
    c.zeroVoltNote = 24;
    c.bendRange = 2;
    for (int i = 0; i < 8; i++)
        c.laneCc[i] = static_cast<uint8_t>(20 + i);
    c.ccIntervalMs = 10;
    newFieldDefaults(c);
}

void polixConfigCheck()
{
    auto& c = mtConfig.polix;
    if (c.size == kLayout1Size || c.size == kLayout2Size)
    {
        // An older layout: keep its settings, default the fields added since.
        const size_t keep = c.size == kLayout1Size ? offsetof(PolixConfig, inPort) : offsetof(PolixConfig, mxChannel);
        uint8_t old[sizeof(PolixConfig)];
        memcpy(old, &c, keep);
        polixConfigDefaults();
        memcpy(&c, old, keep);
        c.size = sizeof(c);
    }
    if (c.size != sizeof(c))
    {
        polixConfigDefaults();
        return;
    }
    c.run = clampU8(c.run, 0, 1);
    c.outPort = clampU8(c.outPort, 0, 3);
    for (int t = 0; t < 2; t++)
    {
        c.trackChannel[t] = clampU8(c.trackChannel[t], 0, 16);
        c.slideMode[t] = clampU8(c.slideMode[t], 0, 2);
        c.slideToggleCc[t] = clampU8(c.slideToggleCc[t], 0, 127);
        c.cvCc[t] = clampU8(c.cvCc[t], 0, 127);
    }
    c.zeroVoltNote = clampU8(c.zeroVoltNote, 0, 96);
    c.bendRange = clampU8(c.bendRange, 1, 24);
    for (int l = 0; l < 8; l++)
    {
        c.laneChannel[l] = clampU8(c.laneChannel[l], 0, 16);
        c.laneCc[l] = clampU8(c.laneCc[l], 0, 127);
    }
    c.ccIntervalMs = clampU8(c.ccIntervalMs, 1, 50);
    c.inPort = clampU8(c.inPort, 0, 3);
    for (int i = 0; i < 3; i++)
    {
        c.auxChannel[i] = clampU8(c.auxChannel[i], 0, 16);
        c.auxSource[i] = clampU8(c.auxSource[i], 0, 2);
        c.auxNumber[i] = clampU8(c.auxNumber[i], 0, 127);
    }
    c.ctrlChannel = clampU8(c.ctrlChannel, 0, 16);
    c.pcChannel = clampU8(c.pcChannel, 0, 16);
    c.mxChannel = clampU8(c.mxChannel, 0, 16);
    c.mxType = clampU8(c.mxType, 0, 1);
    c.mxMode = clampU8(c.mxMode, 0, static_cast<int>(MxMode::Count) - 1);
    c.mxAssign = clampU8(c.mxAssign, 0, 7);
    c.clkChannel = clampU8(c.clkChannel, 0, 16);
    c.clkNote = clampU8(c.clkNote, 0, 127);
    c.clkCc = clampU8(c.clkCc, 0, 127);
    c.clkOffset = clampU8(c.clkOffset, 0, c.clkDivM1);
    c.rootChannel = clampU8(c.rootChannel, 0, 16);
    for (int o = 0; o < 2; o++)
    {
        c.ctrlCc[o] = clampU8(c.ctrlCc[o], 0, 127);
        c.outChannel[o] = clampU8(c.outChannel[o], 0, 16);
        c.outCc[o] = clampU8(c.outCc[o], 0, 127);
        c.outNote[o] = clampU8(c.outNote[o], 0, 127);
    }
}

void polixConfigChanged()
{
    s_settingsDirty = true;
}

void polixInit()
{
    new (s_presetSlot.bytes) Preset();
    new (s_settingsSlot.bytes) GlobalSettings();
    new (s_engineSlot.bytes) Engine();
    new (s_midiOutSlot.bytes) MidiOut();
    new (s_clockSlot.bytes) TickClock();
    loadDemoPreset(s_preset);
    polixStorageInit(); // the live state replaces the demo once the SD card is read (polixUpdate)
    s_midiOut.setWriter(&s_writer);
    s_engine.init(&s_preset, &s_settings, &s_midiOut, 0x5EED1234u);
    s_initialized = true;
}

void polixMidiClock()
{
    s_pendingMidiClocks = s_pendingMidiClocks + 1;
}

void polixAudioTick(float blockSeconds)
{
    if (!s_initialized)
        return;
    if (s_settingsDirty || memcmp(&s_appliedConfig, &mtConfig.polix, sizeof(s_appliedConfig)) != 0)
    {
        s_settingsDirty = false;
        memcpy(&s_appliedConfig, &mtConfig.polix, sizeof(s_appliedConfig));
        applySettings();
    }

    polixStorageAudio(false); // a queued preset load while stopped happens at once
    for (int i = 0; i < kAuxInputs; i++)
        s_engine.setAuxInput(i, s_auxIn[i]);
    if (s_rootIn)
    {
        // MIDI Root (manual p.181): factory scales only - user scales keep their own root.
        if (s_preset.scaleIndex < kFactoryScales)
            s_preset.root = static_cast<uint8_t>(s_rootIn - 1);
        s_rootIn = 0;
    }
    while (s_learnTail != s_learnHead)
    {
        const LearnCc& l = s_learn[s_learnTail & 7u];
        s_writer.controlChange(l.ch, l.cc, l.value);
        s_learnTail = static_cast<uint8_t>(s_learnTail + 1);
    }
    while (s_auditionTail != s_auditionHead)
    {
        const AuditionReq& a = s_audition[s_auditionTail & 7u];
        for (int t = 0; t < kNoteTracks; t++)
            if ((a.mask >> t) & 1u)
                s_engine.audition(t, a.stage, a.on != 0);
        s_auditionTail = static_cast<uint8_t>(s_auditionTail + 1);
    }
    for (int k = 0; k < 2; k++)
    {
        const int v = s_ctrlIn[k];
        if (v > 0)
        {
            s_ctrlIn[k] = 0;
            s_preset.ctrl[k].value = static_cast<uint8_t>(v - 1);
            applyCtrl(s_preset, k);
        }
    }

    Transport& tr = sequencerTransport();
    const bool playing = tr.playing();
    const bool internal = tr.internalClock();
    const float tempo = tr.tempo();

    if (playing && !s_wasPlaying)
    {
        // Transport start: Polix step 0 lands on the tracker's first step.
        s_clock.reset();
        s_gridTick = 0;
        s_pendingMidiClocks = 0;
    }
    if (!playing && s_wasPlaying)
    {
        s_engine.stop(true);
        s_midiOut.allNotesOff();
    }
    s_wasPlaying = playing;

    if (playing)
    {
        if (tempo > 0.0f)
            s_engine.setPulseSeconds(60.0f / (tempo * TickClock::kPulsesPerBeat));

        uint32_t ticks;
        if (internal)
        {
            ticks = s_clock.advance(blockSeconds, tempo);
        }
        else
        {
            const uint32_t clocks = s_pendingMidiClocks;
            s_pendingMidiClocks = 0;
            ticks = clocks * TickClock::midiClockTicks();
        }

        const bool runWanted = mtConfig.polix.run != 0;
        for (uint32_t i = 0; i < ticks; i++)
        {
            // Polix Run starts and stops on a step boundary (D11).
            if (s_gridTick % kTicksPerPulse == 0)
            {
                if (runWanted && !s_engine.isRunning())
                {
                    s_engine.stop(true);
                    s_engine.start();
                }
                else if (!runWanted && s_engine.isRunning())
                {
                    s_engine.stop(true);
                }
                if (s_engine.isRunning())
                    polixStorageAudio(true); // queued preset loads land on a pulse
            }
            s_engine.tick();
            s_gridTick++;
        }
    }
    else
    {
        s_pendingMidiClocks = 0;
    }

    s_midiOut.update(blockSeconds, s_engine, s_preset);
}

polix::Preset& polixPreset()
{
    return s_preset;
}

polix::GlobalSettings& polixSettings()
{
    return s_settings;
}

const polix::Engine& polixEngine()
{
    return s_engine;
}

void polixReset()
{
    s_engine.requestReset(0x7, true);
    polixStorageManualReset(); // Queue Pulses "--": queued presets load on a manual reset
}

void polixResetForLoad()
{
    s_engine.requestReset(0x7, true);
}

void polixSetCtrl(int knob, int value)
{
    if (knob < 0 || knob > 1)
        return;
    s_preset.ctrl[knob].value = clampU8(value, 0, 127);
    applyCtrl(s_preset, knob);
}

float polixAuxInput(int input)
{
    return (input >= 0 && input < kAuxInputs) ? s_auxIn[input] : 0.0f;
}

void polixSetLoopy(int track, int first, int second)
{
    s_engine.setLoopy(track, first, second);
}

bool polixLoopyActive(int track)
{
    return track >= 0 && track < kNoteTracks && s_engine.loopyActive(track);
}

void polixLearnCc(int kind, int index, int stage)
{
    // While stopped, a CC-mapped value that is edited is sent once, for MIDI learn (p.186).
    if (s_engine.isRunning() || index < 0 || stage < 0 || stage >= kStages)
        return;
    const auto& c = mtConfig.polix;
    uint8_t ch = 0, cc = 0, value = 0;
    if (kind == 0 && index < kModLanes) // MOD lane stage
    {
        const ModLaneData& l = s_preset.lane[index];
        ch = c.laneChannel[index];
        cc = c.laneCc[index];
        const DestKind k = destInfo(l.dest).kind;
        if (k == DestKind::Gate || k == DestKind::Trigger || l.cvType == CvType::GateToggle)
            value = ((l.gateMask >> stage) & 1u) ? 127 : 0;
        else
            value = voltsToCc(l.millivolts[stage] / 1000.0f, l.cvType == CvType::Bipolar);
    }
    else if (kind == 1 && index < kNoteTracks) // CV lane stage
    {
        const TrackData& t = s_preset.track[index];
        ch = c.trackChannel[index];
        cc = c.cvCc[index];
        const int mv = t.stage[stage].cvMillivolts;
        value = t.cvType == CvType::GateToggle ? (mv > 0 ? 127 : 0) : voltsToCc(mv / 1000.0f, t.cvType == CvType::Bipolar);
    }
    if (ch == 0 || cc == 0 || static_cast<uint8_t>(s_learnHead - s_learnTail) >= 8)
        return;
    s_learn[s_learnHead & 7u] = { ch, cc, value };
    s_learnHead = static_cast<uint8_t>(s_learnHead + 1);
}

void polixAudition(uint8_t mask, int stage, bool on)
{
    if (static_cast<uint8_t>(s_auditionHead - s_auditionTail) >= 8)
        return; // full (the audio tick drains it every block)
    s_audition[s_auditionHead & 7u] = { mask, static_cast<uint8_t>(stage), static_cast<uint8_t>(on ? 1 : 0) };
    s_auditionHead = static_cast<uint8_t>(s_auditionHead + 1);
}

void polixTogglePlay(bool song)
{
    sequencerTransport().togglePlay(song);
}

bool polixPlaying()
{
    return sequencerTransport().playing();
}
