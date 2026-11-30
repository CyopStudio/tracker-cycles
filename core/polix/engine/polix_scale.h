// tracker-polix engine: scales and the quantizer (SCALE screen, manual p.62-68).
//
// Pitches are semitones above C0 (C0 = 0 V on the Metropolix). A scale is a 12-bit mask of
// pitch classes relative to its root (bit 0 = root). The 49 factory scales were checked against
// the keyboard diagrams on p.63-64.
#pragma once
#include <stdint.h>

namespace polix
{

static constexpr int kFactoryScales = 49;
static constexpr int kUserScaleBanks = 10;
static constexpr int kUserScalesPerBank = 10;
static constexpr int kUserScales = kUserScaleBanks * kUserScalesPerBank;
static constexpr int kTotalScales = kFactoryScales + kUserScales;

uint16_t factoryScaleMask(int index);
const char* factoryScaleName(int index);

struct ScaleRef
{
    uint16_t mask = 0x0FFF; // relative to root; 0 is treated as chromatic
    uint8_t root = 0;       // pitch class 0..11
};

// Absolute pitch-class mask (bit pc = C..B) of a scale.
uint16_t absoluteMask(const ScaleRef& s);
bool inScale(const ScaleRef& s, int semis);
int notesPerOctave(const ScaleRef& s);
// First in-scale pitch >= semis.
int quantizeUp(const ScaleRef& s, int semis);
// Nearest in-scale pitch to a fractional pitch (ties go up).
int quantizeNearest(const ScaleRef& s, float semis);
// Moves `degrees` scale steps from an in-scale pitch (negative = down).
int stepDegrees(const ScaleRef& s, int inScalePitch, int degrees);

} // namespace polix
