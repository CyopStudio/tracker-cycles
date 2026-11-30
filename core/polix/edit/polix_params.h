// tracker-polix: parameter lists for the Polix screen's Track and Global pages (Phase 4).
// Track page = the Metropolix TRACK SETTINGS buttons (ORDER, LEN, DIV, SWING, SLIDE TIME, GATE,
// manual p.69-84), the Track Menu (p.34-37), LIM accumulator options (p.126-135) and CV TYPE
// (p.136). Global page = SCALE / ROOT (p.62), Bottom Pitch (p.49) and Total Pulses (p.51).
// Portable and host-tested; the screen only lists rows and forwards jog / Delete.
#pragma once
#include <stdint.h>

#include "../engine/polix_preset.h"

namespace polix
{

enum class Page : uint8_t
{
    Track,
    Global,
};

int paramCount(Page page);
const char* paramGroup(Page page, int index); // e.g. "LEN"
const char* paramName(Page page, int index);  // e.g. "Pulses"
// Jog: delta detents (coarse = Shift: bigger steps where the range is large).
void paramStep(Preset& p, GlobalSettings& g, Page page, int track, int index, int delta, bool coarse);
// Delete: back to the default value.
void paramReset(Preset& p, GlobalSettings& g, Page page, int track, int index);
// Current value as text.
void paramText(const Preset& p, const GlobalSettings& g, Page page, int track, int index, char* out, int cap);

} // namespace polix
