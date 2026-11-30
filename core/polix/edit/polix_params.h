// tracker-polix: parameter lists for the Polix screen's Track and Global pages (Phase 4).
// Track page = the Metropolix TRACK SETTINGS buttons (ORDER, LEN, DIV, SWING, SLIDE TIME, GATE,
// manual p.69-84), the Track Menu (p.34-37), LIM accumulator options (p.126-135) and CV TYPE
// (p.136). Global page = SCALE / ROOT (p.62), Bottom Pitch (p.49), Total Pulses (p.51) and the
// modulation matrix: CTRL 1/2 (p.146), AUX X/Y/Z routing (p.154), OUT A/B (p.115).
// Mod page = one MOD lane's settings (p.137-145); `track` is the lane index there.
// Portable and host-tested; the screen only lists rows and forwards jog / Delete.
#pragma once
#include <stdint.h>

#include "../engine/polix_preset.h"
#include "../engine/polix_rng.h"

namespace polix
{

enum class Page : uint8_t
{
    Track,
    Global,
    Mod,
    Presets, // LOAD DELAY and Queue Pulses (global settings, manual p.108 / SETUP)
    Scale,   // Scale page: scale, root (user scales: their own root), lock for Scale (User)
};

int paramCount(Page page);
const char* paramGroup(Page page, int index); // e.g. "LEN"
const char* paramName(Page page, int index);  // e.g. "Pulses"
// Jog: delta detents (coarse = Shift: bigger steps where the range is large).
void paramStep(Preset& p, GlobalSettings& g, Page page, int track, int index, int delta, bool coarse);
// Delete: back to the default value.
void paramReset(Preset& p, GlobalSettings& g, Page page, int track, int index);
// Randomize / morph every row of a page (polix_perform rules). Track page: except LEN Pulses
// and Mute (the Metropolix never randomizes LEN Pulses).
void paramRandomize(Preset& p, GlobalSettings& g, Page page, int track, Rng& rng, bool morph);
// Current value as text.
void paramText(const Preset& p, const GlobalSettings& g, Page page, int track, int index, char* out, int cap);

} // namespace polix
