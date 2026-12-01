// tracker-polix: firmware entry points. These are the only Polix symbols the stock firmware
// calls (hooks in Tracker.cpp, mtMidi.cpp, mtConfig.cpp, configMenu.cpp).
#pragma once
#include <stdint.h>

namespace polix
{
struct Chain;
struct Preset;
struct GlobalSettings;
class Engine;
} // namespace polix

void polixInit();
// Audio callback, right after sequencer.tick(): advances Polix by one audio block.
void polixAudioTick(float blockSeconds);
// Incoming MIDI clock (from mtMidi.cpp, after the tracker's own clock-source filtering).
void polixMidiClock();
// Incoming notes and CCs (from mtMidi.cpp, before the tracker's own filtering) for the AUX
// X/Y/Z inputs and the CTRL 1/2 CCs. port: 1 USB, 2 MIDI jack. status: 0x80 / 0x90 / 0xB0.
void polixMidiIn(uint8_t port, uint8_t status, uint8_t channel, uint8_t data1, uint8_t data2);
// mtConfig.polix defaults / validation (from mtConfig.cpp).
void polixConfigDefaults();
void polixConfigCheck();
// Config menu: something on the Polix MIDI page changed.
void polixConfigChanged();
// Main loop (Tracker.cpp, after sequencer.update()): SD work - live-state autosave, preset
// reads, MIDI Program Change loads.
void polixUpdate();
// MIDI Program Change (mtMidi.cpp): loads preset `program` (0..63) on the Polix PC channel.
void polixProgramChange(uint8_t channel, uint8_t program);

// Presets (polix_storage.cpp). Slots 0..63 = bank * 8 + slot. Main loop / UI only.
bool polixStorageReady();         // SD scanned
uint64_t polixPresetsUsed();      // bit per slot
int polixPresetCurrent();         // slot in use, -1 none
int polixPresetQueued();          // slot waiting for its LOAD DELAY, -1 none
void polixPresetLoad(int slot);   // per LOAD DELAY; the queued (or an empty) slot cancels
bool polixPresetSave(int slot);
bool polixPresetClear(int slot);
// Preset chains (manual p.171-178). The working chain may only be edited while disabled;
// while enabled presets are read-only (no load / save).
polix::Chain& polixChain();
bool polixChainEnabled();
void polixChainEnable(bool on); // playback starts at link 1 (now if stopped, else next pulse)
int polixChainLink();           // playing link, -1 none
uint8_t polixChainsUsed();      // bit per chain slot 0..7
int polixChainSlot();           // slot the working chain came from / was saved to, -1 none
bool polixChainSave(int slot);
bool polixChainLoad(int slot);
bool polixChainClearSlot(int slot);
// Internal (polix_host.cpp <-> polix_storage.cpp).
void polixStorageInit();
void polixStorageAudio(bool boundary);
void polixStorageManualReset();
void polixResetForLoad();

// For the Polix screen (core/polix/ui). Edits to the preset take effect on the next pulse.
polix::Preset& polixPreset();
polix::GlobalSettings& polixSettings();
const polix::Engine& polixEngine();
void polixReset();                // RESET: all tracks and lanes, on the next pulse
void polixSetCtrl(int knob, int value); // CTRL 1/2 knob position 0..127 (applies unipolar params)
float polixAuxInput(int input);   // AUX X/Y/Z input volts (for the screen)
void polixSetLoopy(int track, int first, int second); // Loopy stages (first -1 = release)
bool polixLoopyActive(int track);
// Stage Player (while Polix is stopped): gate on / off for a stage on the tracks in `mask`.
void polixAudition(uint8_t mask, int stage, bool on);
// CC learn: while stopped, sends the CC of an edited value once. kind 0 = MOD lane `index`
// stage, 1 = CV lane of track `index`.
void polixLearnCc(int kind, int index, int stage);
void polixTogglePlay(bool song);  // the tracker transport (Polix follows it)
bool polixPlaying();
