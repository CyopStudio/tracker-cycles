#pragma once
// The synth module on the device (SYNTH_MODULE images only): its memory, MIDI ports, audio and
// settings file. See SynthModule.h and docs/synth_module.md.
#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "PolySynth/Core.h"

#include <array>
#include <string>

class SynthModule;
class UartMidi;
class UsbMidi;

SynthModule& synthModule();

// Takes over both MIDI inputs.
void synthModuleMidiInit(UartMidi* uartMidi, UsbMidi* usbMidi);

// Main loop.
void synthModuleStart(); // once the project has loaded; later calls do nothing
void synthModuleUpdate();

// A setup is a folder with the settings of all slots, their changed patches, and the reverb, delay
// and master settings. The module starts with the one that was saved or loaded last.
inline constexpr const char* kSynthSetupsFolder = "/SynthSetups";
inline constexpr const char* kSynthSetupFile = "setup.txt";
// The full path of the folder. Empty when there is none yet.
const std::string& synthModuleSetup();
bool synthModuleSaveSetup(const std::string& folder);
bool synthModuleLoadSetup(const std::string& folder);

// The computer owns the SD card: no loading.
void synthModuleSuspendCard(bool suspended);

// The stock patch editor and patch browser work on the first stock synth part, which borrows a
// slot's instrument and patch in between. False when the slot has nothing to edit.
bool synthModuleBeginEdit(int slot);
void synthModuleEndEdit(); // does nothing when nothing is edited
// Another engine, with its first patch.
void synthModuleSetEngine(int slot, int typeIndex);

// Audio interrupt, instead of the stock synth parts: left, right, to the delay, to the reverb
// (`sends` = false: nothing goes to the last two). False until the module has started.
bool synthModuleRender(
  std::array<std::array<polysynth::sample_t, polysynth::kAudioBufferSize>, 4>& out, bool& sends);
#endif
