// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Tracker Cycles Tidal file player (plan 4a stage 3): the normal firmware's
// music source until the device editor (4d). Once the project's instruments
// are loaded it reads /project.tidal from the card and evaluates every block
// in it (d1-d8 on the sample tracks, d9-d16 MIDI, `setcps`). The Play key
// re-reads the file and re-evaluates it (edit the file on a computer, put
// the card back, press Play); stop / hush silences everything. MIDI clock
// out (24 ppqn, 4 beats per cycle) follows Tidal's cycles when Config's
// clock out is on. Not built into the -DTIDAL_TICK / -DTIDAL_BENCH test
// images, which own the runtime themselves.
#pragma once
#include <stdint.h>

class Platform;
namespace tc {
struct EncoderState;
struct EncoderUse;
class Program;
class Mirror;
}

// Messages of the outside MIDI clock (docs/tidal_midi_clock.md); beats: 1/16
// notes, for Position.
enum class TidalMidiIn : uint8_t { Clock, Start, Stop, Continue, Position };

#if (!defined(PLATFORM_IMX) || defined(TIDAL_EDITOR)) && !defined(TIDAL_TICK) && !defined(TIDAL_BENCH)
#define TC_TIDAL_PLAYER 1

// Main loop: start-up, queries, the clock snapshot for MIDI clock out.
void tidalPlayerUpdate(Platform* platform);
// Audio interrupt, once per block (where sequencer.tick runs).
void tidalPlayerTick();

// Audio interrupt: what the outside MIDI clock sends
void tidalPlayerMidiIn(TidalMidiIn what, int beats = 0);
bool tidalPlayerFollows();  // the tempo is an outside clock's
bool tidalPlayerWaits();    // stopped from outside: plays from the next Start on

// For the editor's status view (main loop).
constexpr const char* kTidalPlayerFile = "/project.tidal";
bool tidalPlayerReload();  // read the file and evaluate it; false on a file / parse error
void tidalPlayerHush();
bool tidalPlayerStarted();             // the runtime is up (project loaded)
bool tidalPlayerAnyPlaying();
const char* tidalPlayerMessage();      // last file / parse / check message ("" = fine)
bool tidalPlayerSlotPlaying(int slot);
const char* tidalPlayerSlotError(int slot);  // evaluate / Tracker-mode error, or nullptr
const char* tidalPlayerSlotWarning(int slot, char* buf, int len);  // mapping warnings, or nullptr
float tidalPlayerCps();
int tidalPlayerAudioLoad();            // smoothed audio load, %
// the notes queued since (toEd: live node -> the editor's), and where the music is
void tidalPlayerMirror(tc::Mirror& m, const uint16_t* toEd, bool start, bool clock);
// The words `s` names in what plays (and in a switch that is pending): `fn` for each.
void tidalPlayerSounds(void (*fn)(void* ctx, const tc::Program& p, uint16_t node), void* ctx);
// An instrument is called `to` from now on: the playing blocks that say `from` follow.
void tidalPlayerRenameSound(const char* from, const char* to);
// A program to read other code into on the main loop (nullptr before the player starts)
tc::Program* tidalPlayerSpare();
// us until the queued note of an engine slot that comes first; false: none is queued
bool tidalPlayerNextStart(int slot, uint32_t& inUs);
void tidalPlayerRefill();  // one round of queries, for a wait on the main loop
float tidalPlayerAheadSeconds();       // music queued beyond now (least over playing slots; large if none)
int tidalPlayerSounding();             // sample players sounding now
int tidalPlayerCap();                  // the load-driven polyphony cap now

// The device editor (-DTIDAL_EDITOR, plan 4d) owns the program; it plays
// it through these (main loop). Loading plays nothing in that build: the
// file is only read at start-up, for the editor.
namespace tc {
class Program;
struct LitRecord;
class IdentitySet;
}
// The project's MIDI identities for the mapper (`s` on MIDI slots); kept
// by pointer: reload them on the main loop only (where the mapper runs).
void tidalPlayerSetIdentities(const tc::IdentitySet* ids);
bool tidalPlayerReadFile(const char*& text, int& len, char* msg, int msgLen);  // /project.tidal
bool tidalPlayerReadText(const char* path, const char*& text, int& len, char* msg, int msgLen);  // any file
bool tidalPlayerWriteFile(const char* text, int len, char* msg, int msgLen);
bool tidalPlayerWriteText(const char* path, const char* text, int len, char* msg, int msgLen);  // any file
// checked block; liveRoot: its copy's root in the live program (highlighting)
bool tidalPlayerEvaluate(const tc::Program& p, int slot, char* msg, int msgLen, uint16_t* liveRoot = nullptr);
const tc::Program* tidalPlayerLive();  // the program the scheduler plays (live node ids)
// Steps of played entries since the last call (TC_EVENT_SRC builds; live node
// ids); `nowSample` gets the scheduler's current sample position, the clock
// their onsets are on. Returns how many records were written.
int tidalPlayerTakeLit(tc::LitRecord* out, int cap, int64_t& nowSample);
#ifndef PLATFORM_IMX
constexpr double kTidalSampleRate = 750000.0 / 17.0;  // MK66: 180 MHz * 16 / 255 / 256
#else
constexpr double kTidalSampleRate = 44100.0;  // IMX: SAI1 MCLK 11.2896 MHz = 256 * 44100
#endif
void tidalPlayerSilence(int slot);
// Perform mode: `code` (with a `silence`) around what the slots play, "" = off;
// not before cycle fromCycle. `moved`: a slot's own code went from one live
// root to another. Returns the slots that took it.
uint32_t tidalPlayerPunch(uint32_t slots, const char* code, int32_t fromCycle, void (*moved)(int, uint16_t, uint16_t));
tc::Program& tidalPlayerScratch();  // the program evaluating parses into: free between calls
// EditorOutput::requeue: `now` false cancels
uint32_t tidalPlayerRequeue(uint32_t slots, bool now);
// Encoders (EditorOutput::encodersTurned, encoderControls, encoderPlays)
void tidalPlayerEncoders(uint32_t encoders);
void tidalPlayerEncoderControls(uint32_t encoders, const tc::EncoderState* was);
void tidalPlayerEncoderFreeze(int i);
bool tidalPlayerEncoderPlays(int i, tc::EncoderUse& u);
uint16_t tidalPlayerPlainRoot(int slot);  // the live root of its own code
uint32_t tidalPlayerNotes(int slot, uint32_t hold);  // EditorOutput::notes
uint32_t tidalPlayerPunchFailed();  // slots whose code was too much since the last call
uint16_t tidalPlayerPunchRoot(int slot);  // the live root with the moves, 0 = none
bool tidalPlayerClock(int32_t& cycle, float& part, float& cps);
void tidalPlayerMute(int slot, bool on);
void tidalPlayerUnmuteAll();
void tidalPlayerSetCps(const tc::Program& p);
// USB storage mode (Config > USB > Storage): while the computer owns the
// card, the Tidal file reads / writes refuse ("the card is in USB storage
// mode") and the editor holds its autosave and folder loading.
void tidalPlayerSetCardSuspended(bool on);
bool tidalPlayerCardSuspended();
#ifdef TIDAL_PUNCH_TEST  // punch_test.cpp works on the runtime itself
namespace tc { class Scheduler; }
class DeviceVoice;
tc::Scheduler* tidalPlayerScheduler();  // nullptr before the start
DeviceVoice& tidalPlayerVoice();
// `code` parsed and checked in the player's spare program; nullptr on an error
const tc::Program* tidalPlayerParse(const char* code);
#endif
#else
inline void tidalPlayerUpdate(Platform*) {}
inline void tidalPlayerTick() {}
inline void tidalPlayerMidiIn(TidalMidiIn, int = 0) {}
#endif
