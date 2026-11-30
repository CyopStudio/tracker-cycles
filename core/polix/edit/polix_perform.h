// tracker-polix: randomize / morph / undo (manual p.179) and copy / paste (p.164-165).
// Portable and host-tested; the Polix screen maps the function pads and the Copy button here.
//
// Randomize ("AUX X") sets every value in the scope to a random value of its range.
// Morph ("AUX Y"): on/off values flip with a 20 % chance; values with fewer than 10 options
// move by ±1 with a 20 % chance; others always move by 1 .. 10 % of their range, up or down.
// Values that are "--" (no override) stay "--" when morphed.
#pragma once
#include <stdint.h>

#include "../engine/polix_preset.h"
#include "../engine/polix_rng.h"
#include "polix_edit.h"

namespace polix
{

enum class RandTarget : uint8_t
{
    StageLane, // one EDIT lane of a track (index = track)
    Panel,     // sliders, pulse counts, gate types
    Track,     // the Track page of a track, except LEN Pulses and Mute (index = track)
    ModLane,   // the stage values of a MOD lane (index = lane)
};

struct RandScope
{
    RandTarget target = RandTarget::StageLane;
    uint8_t index = 0;
    Lane lane = Lane::Slide; // StageLane only
    bool operator==(const RandScope& o) const
    {
        return target == o.target && index == o.index && (target != RandTarget::StageLane || lane == o.lane);
    }
};

// One value: random in lo..hi, or morphed from `current` (rules above).
int randomValue(int current, int lo, int hi, bool morph, Rng& rng);

void randomize(Preset& p, GlobalSettings& g, const RandScope& scope, Rng& rng, bool morph);

// Undo: the state of the scope before the first randomize / morph.
struct UndoBuf
{
    bool valid = false;
    RandScope scope;
    Panel panel;
    TrackData track;
    ModLaneData lane;
};
void undoSave(UndoBuf& u, const Preset& p, const RandScope& scope);
void undoRestore(const UndoBuf& u, Preset& p);

// Copy / paste.
void copyStageLane(Preset& p, int track, int from, int to, Lane lane); // one stage's value in a lane
void copyModStage(Preset& p, int lane, int from, int to);
void copyModLane(Preset& p, int from, int to);       // everything of a MOD lane
void copyTrackSettings(Preset& p, int from, int to); // Track page (not the stages, not Mute)
void copyTrackStages(Preset& p, int from, int to);   // all EDIT lanes of all stages

} // namespace polix
