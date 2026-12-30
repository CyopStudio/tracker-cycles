// The patches of sd-card/System/Synths/Patches/TB303 on the Tracker Mini and Tracker+, built in here,
// so that nothing has to be copied to the SD card.
#include "tb303_part.h"

namespace tb303
{

// wave tune sawcurve sqbias sqslope | filter cutoff res drive limit | env decay attack |
// accent build from slide | drive asym | drift quirk unit volume | step slide, accent, octave
const Preset kPresets[] = {
    { "Cyop 303",
      { 0.0f, 0.0f, 0.3f, 0.2f, 0.25f, 0.0f, 200.0f, 0.8f, 1.2f, 0.1f,
        0.2f, 0.9f, 0.004f, 0.8f, 0.7f, 101.0f, 0.06f, 1.8f, 0.6f,
        0.5f, 0.8f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
    { "Acid Cycles",
      { 0.0f, 0.0f, 0.3f, 0.2f, 0.25f, 0.0f, 320.0f, 0.25f, 1.2f, 0.1f,
        0.5f, 0.5f, 0.004f, 0.8f, 0.7f, 101.0f, 0.06f, 1.8f, 0.6f,
        0.5f, 0.8f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
    { "Am En",
      { 1.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.0f, 500.0f, 0.5f, 1.2f, 0.1f,
        0.5f, 0.5f, 0.004f, 0.8f, 0.7f, 101.0f, 0.06f, 1.5f, 0.6f,
        0.5f, 0.7f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
    { "Clarkey Kat",
      { 1.0f, 0.0f, 0.3f, 0.5f, 0.5f, 0.0f, 600.0f, 0.5f, 1.2f, 0.1f,
        0.5f, 0.5f, 0.004f, 0.8f, 0.7f, 101.0f, 0.06f, 2.0f, 0.6f,
        0.5f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
    { "Fast Bel",
      { 0.0f, 0.0f, 0.3f, 0.2f, 0.25f, 0.0f, 300.0f, 0.65f, 1.2f, 0.1f,
        0.2f, 0.9f, 0.004f, 0.4f, 0.7f, 101.0f, 0.06f, 8.0f, 0.6f,
        0.5f, 0.8f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
    { "Take Care",
      { 0.0f, 0.0f, 0.3f, 0.2f, 0.25f, 0.0f, 900.0f, 0.5f, 1.2f, 0.1f,
        0.5f, 0.5f, 0.004f, 0.8f, 0.7f, 101.0f, 0.06f, 1.8f, 0.6f,
        0.5f, 0.8f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
    { "TB Fair",
      { 0.0f, 0.0f, 0.5f, 0.5f, 0.5f, 1.0f, 800.0f, 0.8f, 7.0f, 0.1f,
        0.1f, 0.1f, 0.004f, 0.5f, 0.7f, 101.0f, 0.06f, 2.0f, 0.6f,
        0.1f, 0.8f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
    { "Diode Howl",
      { 0.0f, 0.0f, 0.3f, 0.2f, 0.25f, 1.0f, 300.0f, 0.95f, 1.2f, 0.06f,
        0.5f, 0.4f, 0.004f, 0.8f, 0.7f, 101.0f, 0.06f, 2.5f, 0.6f,
        0.5f, 0.8f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
    { "Diode Square",
      { 1.0f, 0.0f, 0.3f, 0.0f, 0.25f, 1.0f, 260.0f, 0.75f, 1.2f, 0.1f,
        0.55f, 0.3f, 0.004f, 0.8f, 0.7f, 101.0f, 0.06f, 1.8f, 0.2f,
        0.5f, 0.8f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
    { "Rubber",
      { 0.0f, 0.0f, 0.3f, 0.2f, 0.25f, 0.0f, 150.0f, 0.4f, 1.2f, 0.1f,
        0.4f, 0.25f, 0.004f, 0.5f, 0.7f, 101.0f, 0.06f, 1.5f, 0.15f,
        0.5f, 0.3f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
    { "Clean Unit",
      { 0.0f, 0.0f, 0.3f, 0.2f, 0.25f, 0.0f, 400.0f, 0.7f, 1.2f, 0.1f,
        0.5f, 0.3f, 0.004f, 0.8f, 0.7f, 101.0f, 0.06f, 1.2f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f } },
};
const int kPresetCount = sizeof(kPresets) / sizeof(kPresets[0]);

} // namespace tb303
