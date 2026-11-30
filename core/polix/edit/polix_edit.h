// tracker-polix: editing logic behind the Polix screen (portable, host-tested).
// The firmware screen (core/polix/ui) maps pads, jog wheel and buttons onto these calls.
//
// Lanes are what the Metropolix edits per stage: the three panel rows (sliders, PULSE COUNT,
// GATE TYPE, shared by both tracks) and the EDIT lanes of the selected track (manual p.85-106).
#pragma once
#include <stdint.h>

#include "../engine/polix_preset.h"

namespace polix
{

enum class Lane : uint8_t
{
    Slider,     // panel PITCH slider (one scale degree per jog detent)
    PulseCount, // panel PULSE COUNT 1..8
    GateType,   // panel GATE TYPE Hold / Multi / Single / Rest
    Slide,
    Skip,
    Pitch,   // pitch override: off or C0..C5
    Gate,    // gate override: --, Rest, 1..99 %, 100 %
    Ratchet, // 1..8
    Prob,    // 0..100 %
    Accum,   // -28..+28 scale degrees
    Cv,      // -5..+5 V (0..5 V unipolar; on/off for Gate Toggle)
    Velocity, // -- (track Velocity) or 1..127; not on the Metropolix (it uses the CV lane)
    Count
};

static constexpr int kEditLaneFirst = static_cast<int>(Lane::Slide); // the EDIT lanes

const char* laneName(Lane lane);
bool laneIsPanel(Lane lane);  // shared by both tracks
bool laneIsToggle(Lane lane); // a tap flips it

// Jog: changes the value of `lane` for (track, stage) by `delta` detents.
// coarse (Shift held) uses bigger steps where the range is large.
void stepLane(Preset& p, const GlobalSettings& g, int track, int stage, Lane lane, int delta, bool coarse);
// Tap on a pad: toggles on/off lanes, cycles pulse count and gate type; other lanes: nothing.
void tapLane(Preset& p, int track, int stage, Lane lane);
// Resets the stage's value in `lane` to its default (long press / Delete).
void clearLane(Preset& p, int track, int stage, Lane lane);

// Short text for a stage's value (fits a stage column: up to 6 characters).
void laneValueText(const Preset& p, const GlobalSettings& g, int track, int stage, Lane lane, char* out, int cap);
// Pad brightness level 0 (off) .. 3 (full) for a stage's value.
int laneLevel(const Preset& p, int track, int stage, Lane lane);

// ORDER screen names (manual p.71-74).
const char* orderName(Order order);
// Next / previous play order (wraps), and Forward/Reverse toggle, for a track.
void stepOrder(Preset& p, int track, int delta);
void toggleDirection(Preset& p, int track);

// "C#3" style name; octave numbering: semitone 0 = C0.
void noteName(int semis, char* out, int cap);

} // namespace polix
