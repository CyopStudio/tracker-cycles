// tracker-polix: firmware glue. Owns the engine, the preset in use and the MIDI output, and
// runs them from the audio callback on the tracker's clock (plan §5.3, D5/D10/D11).
#include "polix_host.h"

#include "Platform.h"
#include <new>
#include <string.h>
#include "mtConfig.h"
#include "mtMidi.h"
#include "mtStructs.h"

#include "../engine/polix_clock.h"
#include "../engine/polix_engine.h"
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

} // namespace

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
}

void polixConfigCheck()
{
    auto& c = mtConfig.polix;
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
}

void polixTogglePlay(bool song)
{
    sequencerTransport().togglePlay(song);
}

bool polixPlaying()
{
    return sequencerTransport().playing();
}
