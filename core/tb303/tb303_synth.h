#pragma once

// The built-in CP303 of the Original Tracker (TB303 in the code): one part, played as synth
// instrument 1 (S1), with its patch in the project like on the Tracker Mini (0.patch).
#ifdef FEATURE_TB303

#include "tb303_part.h"

#include "mtStructs.h"

class FileSystem;

void tb303Init();
tb303::Part& tb303Part();

// What the sequencer, the pads and MIDI send to a synth. `channel` is the part, from 1.
void tb303NoteOn(uint8_t note, uint8_t velocity, uint8_t channel);
void tb303NoteOff(uint8_t note, uint8_t channel);
void tb303ControlChange(uint8_t cc, uint8_t value, uint8_t channel);
void tb303PitchBend(int value, uint8_t channel);
// Whether a note with this value of the slide effect slides; -1 = it doesn't have the effect.
bool tb303Slides(int effect);

// Level, pan, sends and the macros' positions: kept in the project's values.
constexpr float kTb303GainMin = -96.0f;
constexpr float kTb303GainMax = 12.0f;
constexpr float kTb303GainInit = -9.0f;
constexpr uint8_t kTb303GateMin = 5; // percent of a step
constexpr uint8_t kTb303GateInit = 50;
constexpr uint8_t kTb303GateFull = 101; // until the next note
SynthPartSettings& tb303Settings();
void tb303InitSettings(SynthPartSettings& settings);
void tb303ApplySettings(); // checks them and passes them on to the audio engine

// Editing
void tb303SetParam(int id, float value);
void tb303ResetParam(int id); // to the default of the engine
const char* tb303DisplayName(); // "CP303 <patch>"

// Patches: the ones built in, then those in /System/Synths/Patches/CP303 and,
// from before the synth had this name, in .../TB303.
int tb303PatchCount(bool rescan = false);
const char* tb303PatchName(int index);
bool tb303LoadPatch(int index);
bool tb303SaveUserPatch(); // under the next free name "User n"; false if that failed

// Called by the file manager
void tb303NewProject(SynthPartSettings& settings);
void tb303CopyProjectPatch(const char* fromFolder, const char* toFolder);
void tb303LoadWorkspacePatch();
void tb303SaveWorkspacePatch();
bool tb303PatchDirty();

// The last bit of sound, for the screen: 64 points of about 17 ms, from a rising zero crossing.
constexpr int kTb303ScopePoints = 64;
void tb303Scope(const float* samples, int count); // from the audio interrupt
bool tb303TakeScope(int8_t* points);              // -100..100; false if there is nothing new

#endif
