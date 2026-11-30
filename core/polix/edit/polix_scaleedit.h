// tracker-polix: editing user scales (SCALE screen, manual p.62-68; portable, host-tested).
// User scales (100, in GlobalSettings) store a mask relative to their own root. The Scale page
// keyboard toggles absolute pitch classes; factory scales are read-only (copy one into a user
// slot to edit it).
#pragma once
#include <stdint.h>

#include "../engine/polix_preset.h"

namespace polix
{

bool scaleIsUser(const Preset& p);
int userScaleIndex(const Preset& p); // 0..99, or -1 for a factory scale
// Absolute pitch-class mask (bit 0 = C) and root of the scale in use.
uint16_t scaleAbsoluteMask(const Preset& p, const GlobalSettings& g);
int scaleRoot(const Preset& p, const GlobalSettings& g);
// Toggles pitch class pc (0..11) in the current user scale. False for a factory scale, or if
// it would leave the scale empty.
bool toggleScaleNote(Preset& p, GlobalSettings& g, int pc);
// Copies the scale in use (notes and root) into user scale `dst` (0..99) and selects it.
void copyScaleToUser(Preset& p, GlobalSettings& g, int dst);

} // namespace polix
