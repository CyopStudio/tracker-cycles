// tracker-polix: firmware entry points. These are the only Polix symbols the stock firmware
// calls (hooks in Tracker.cpp, mtMidi.cpp, mtConfig.cpp, configMenu.cpp).
#pragma once

void polixInit();
// Audio callback, right after sequencer.tick(): advances Polix by one audio block.
void polixAudioTick(float blockSeconds);
// Incoming MIDI clock (from mtMidi.cpp, after the tracker's own clock-source filtering).
void polixMidiClock();
// mtConfig.polix defaults / validation (from mtConfig.cpp).
void polixConfigDefaults();
void polixConfigCheck();
// Config menu: something on the Polix MIDI page changed.
void polixConfigChanged();

// For the Polix screen (core/polix/ui). Edits to the preset take effect on the next pulse.
namespace polix
{
struct Preset;
struct GlobalSettings;
class Engine;
} // namespace polix
polix::Preset& polixPreset();
polix::GlobalSettings& polixSettings();
const polix::Engine& polixEngine();
void polixReset();                // RESET: all tracks and lanes, on the next pulse
void polixTogglePlay(bool song);  // the tracker transport (Polix follows it)
bool polixPlaying();
