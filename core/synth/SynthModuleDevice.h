#pragma once
// The synth module on the Mini (SYNTH_MODULE images only): its memory, MIDI ports, audio and
// settings file. See SynthModule.h and docs/synth_module.md.
#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "PolySynth/Core.h"

class SynthModule;
class UartMidi;
class UsbMidi;

SynthModule& synthModule();

// Takes over both MIDI inputs.
void synthModuleMidiInit(UartMidi* uartMidi, UsbMidi* usbMidi);

// Main loop.
void synthModuleStart(); // once the project has loaded; later calls do nothing
void synthModuleUpdate();
bool synthModuleSaveSettings();
// The computer owns the SD card: no loading.
void synthModuleSuspendCard(bool suspended);

// Audio interrupt, instead of the stock synth parts. False until the module has started.
bool synthModuleRender(polysynth::AudioBufferStereoRef out);
#endif
