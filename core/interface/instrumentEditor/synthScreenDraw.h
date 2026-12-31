#pragma once
// The pictures of the synth screen, each for a cCanvas. They only know what is in the struct, so
// that util/synth_screen can draw them on a computer.
#ifdef FEATURE_SYNTH
#include "SynthPatchView.h"
#include "SynthScope.h"
#include "Themes.h"

#include <array>
#include <cstdint>

namespace synthScreenDraw
{
struct Screen
{
    SynthPatchView view;
    int spot = SynthPatchView::kNoSpot; // the cursor's
    std::array<int8_t, SynthScope::kPoints> wave{};
    bool hasWave = false;
    int reverb = 0; // 0..100
    int delay = 0;
    float gainDb = 0;
    float gain = 0; // 0..1, as its bar
};

void setTheme(const Theme& theme);

// `screen` is a Screen.
void wave(const void* screen);
void filter(const void* screen);
void sends(const void* screen);
void envelopes(const void* screen); // or the drums
void lfos(const void* screen);

struct Rect
{
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};
// Where a SynthPatchView::Spot is. Empty when this engine doesn't have it.
Rect spotRect(const Screen& screen, int spot);
// From `from` one spot to the right (x = 1), left (-1), up (y = 1) or down (-1); or kNoSpot.
int nextSpot(const Screen& screen, const Rect& from, int x, int y);
}
#endif
