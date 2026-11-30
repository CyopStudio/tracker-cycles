#include "polix_scale.h"

#include <initializer_list>
#include <math.h>

namespace polix
{

namespace
{

constexpr uint16_t m(std::initializer_list<int> notes)
{
    uint16_t v = 0;
    for (int n : notes)
        v |= static_cast<uint16_t>(1u << n);
    return v;
}

struct FactoryScale
{
    uint16_t mask;
    const char* name;
};

// Order: the manual's banks (p.62-64).
constexpr FactoryScale kScales[kFactoryScales] = {
    // Major scales (modes)
    { m({ 0, 2, 4, 5, 7, 9, 11 }), "Major (Ionian)" },
    { m({ 0, 2, 3, 5, 7, 9, 10 }), "Dorian" },
    { m({ 0, 1, 3, 5, 7, 8, 10 }), "Phrygian" },
    { m({ 0, 2, 4, 6, 7, 9, 11 }), "Lydian" },
    { m({ 0, 2, 4, 5, 7, 9, 10 }), "Mixolydian" },
    { m({ 0, 2, 3, 5, 7, 8, 10 }), "Minor (Aeolian)" },
    { m({ 0, 1, 3, 5, 6, 8, 10 }), "Locrian" },
    // Melodic minor scales
    { m({ 0, 2, 3, 5, 7, 9, 11 }), "Melodic Minor" },
    { m({ 0, 1, 3, 5, 7, 9, 10 }), "Dorian b2" },
    { m({ 0, 2, 4, 6, 8, 9, 11 }), "Lydian Augmented" },
    { m({ 0, 2, 4, 6, 7, 9, 10 }), "Lydian Dominant" },
    { m({ 0, 2, 4, 5, 7, 8, 10 }), "Mixolydian b6" },
    { m({ 0, 2, 3, 5, 6, 8, 10 }), "Aeolian b5" },
    { m({ 0, 1, 3, 4, 6, 8, 10 }), "Super Locrian" },
    // Harmonic minor scales
    { m({ 0, 2, 3, 5, 7, 8, 11 }), "Harmonic Minor" },
    { m({ 0, 1, 3, 5, 6, 9, 10 }), "Locrian nat6" },
    { m({ 0, 2, 4, 5, 8, 9, 11 }), "Ionian #5" },
    { m({ 0, 2, 3, 6, 7, 9, 10 }), "Dorian #4" },
    { m({ 0, 1, 4, 5, 7, 8, 10 }), "Phrygian Dominant" },
    { m({ 0, 3, 4, 6, 7, 9, 11 }), "Lydian #2" },
    { m({ 0, 1, 3, 4, 6, 8, 9 }), "Altered" },
    // Miscellaneous
    { m({ 0, 2, 4, 7, 9 }), "Major Pentatonic" },
    { m({ 0, 3, 5, 7, 10 }), "Minor Pentatonic" },
    { m({ 0, 2, 4, 6, 8, 10 }), "Whole Tone" },
    { m({ 0, 2, 3, 5, 6, 8, 9, 11 }), "Whole Half Dim" },
    { m({ 0, 1, 3, 4, 6, 7, 9, 10 }), "Half Whole Dim" },
    { m({ 0, 3, 5, 6, 7, 10 }), "Minor Blues" },
    { m({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }), "Chromatic" },
    // World
    { m({ 0, 1, 4, 5, 7, 8, 11 }), "Bhairav / Arabic" },
    { m({ 0, 2, 3, 6, 7, 8, 11 }), "Hungarian Minor" },
    { m({ 0, 4, 6, 7, 11 }), "Chinese" },
    { m({ 0, 2, 3, 7, 8 }), "Hirajoshi" },
    { m({ 0, 1, 5, 7, 10 }), "In-Sen" },
    { m({ 0, 2, 3, 7, 9 }), "Kumoi" },
    { m({ 0, 1, 3, 7, 8 }), "Pelog" },
    // Major chords
    { m({ 0, 4, 7 }), "Major" },
    { m({ 0, 4, 7, 9 }), "Major 6th" },
    { m({ 0, 4, 7, 11 }), "Major 7th" },
    { m({ 0, 4, 6, 11 }), "Major 7th b5" },
    { m({ 0, 4, 8, 11 }), "Major 7th #5" },
    { m({ 0, 4, 7, 10 }), "Dominant 7th" },
    { m({ 0, 2, 4, 7, 11 }), "Major 9th" },
    // Minor chords
    { m({ 0, 3, 7 }), "Minor" },
    { m({ 0, 3, 7, 9 }), "Minor 6th" },
    { m({ 0, 3, 7, 10 }), "Minor 7th" },
    { m({ 0, 3, 6, 10 }), "Minor 7th b5" },
    { m({ 0, 3, 6, 9 }), "Diminished 7th" },
    { m({ 0, 2, 3, 7, 10 }), "Minor 9th" },
    { m({ 0, 2, 3, 5, 7, 10 }), "Minor 11th" },
};

int pcOf(int semis)
{
    return ((semis % 12) + 12) % 12;
}

} // namespace

uint16_t factoryScaleMask(int index)
{
    return (index >= 0 && index < kFactoryScales) ? kScales[index].mask : 0x0FFF;
}

const char* factoryScaleName(int index)
{
    return (index >= 0 && index < kFactoryScales) ? kScales[index].name : "";
}

uint16_t absoluteMask(const ScaleRef& s)
{
    const uint16_t rel = (s.mask & 0x0FFF) ? (s.mask & 0x0FFF) : 0x0FFF;
    const int r = s.root % 12;
    return static_cast<uint16_t>(((rel << r) | (rel >> (12 - r))) & 0x0FFF);
}

bool inScale(const ScaleRef& s, int semis)
{
    return (absoluteMask(s) >> pcOf(semis)) & 1u;
}

int notesPerOctave(const ScaleRef& s)
{
    int n = 0;
    for (uint16_t v = absoluteMask(s); v; v &= v - 1)
        n++;
    return n;
}

int quantizeUp(const ScaleRef& s, int semis)
{
    const uint16_t abs = absoluteMask(s);
    for (int i = 0; i < 12; i++)
        if ((abs >> pcOf(semis + i)) & 1u)
            return semis + i;
    return semis;
}

int quantizeNearest(const ScaleRef& s, float semis)
{
    const int base = static_cast<int>(floorf(semis));
    const uint16_t abs = absoluteMask(s);
    int best = base;
    float bestDist = 1e9f;
    for (int i = -12; i <= 12; i++)
    {
        const int c = base + i;
        if (!((abs >> pcOf(c)) & 1u))
            continue;
        const float d = fabsf(static_cast<float>(c) - semis);
        if (d < bestDist - 1e-6f || (fabsf(d - bestDist) <= 1e-6f && c > best))
        {
            best = c;
            bestDist = d;
        }
    }
    return best;
}

int stepDegrees(const ScaleRef& s, int inScalePitch, int degrees)
{
    const int n = notesPerOctave(s);
    if (n <= 0)
        return inScalePitch + degrees;
    // Whole octaves first, then single steps.
    int octaves = degrees / n;
    int rest = degrees % n;
    int p = inScalePitch + octaves * 12;
    const uint16_t abs = absoluteMask(s);
    while (rest > 0)
    {
        do
            p++;
        while (!((abs >> pcOf(p)) & 1u));
        rest--;
    }
    while (rest < 0)
    {
        do
            p--;
        while (!((abs >> pcOf(p)) & 1u));
        rest++;
    }
    return p;
}

} // namespace polix
