#pragma once
// The pictures of the synth module's screen, each for a cCanvas. They only know what is in their
// structs, so that util/synth_module_emu can draw them on a computer.
#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "SynthModuleView.h"
#include "Themes.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace synthModuleDraw
{
// What the bars of the mixer show.
enum class Bar : uint8_t
{
    kLevel,
    kReverb,
    kDelay,
};

struct Strip
{
    int index = 0; // which strip, from the left
    bool selected = false;
    bool playable = false; // the engine has loaded, and has voices
    const char* status = nullptr; // instead of the patch name
    char engine[12] = {};
    char patch[40] = {};
    bool edited = false;
    bool muted = false;
    bool soloed = false;
    bool audible = true;
    Bar bar = Bar::kLevel;
    int level = 0;
    float meter = 0; // 0..1, the peak
    int note = -1;
    bool noteOn = false;
    bool drums = false;
    int reverb = 0;
    int delay = 0;

    bool operator==(const Strip&) const = default;
};

struct Buttons
{
    struct Button
    {
        const char* name = "";
        char value[16] = {};
        bool selected = false;
        bool enabled = true;

        bool operator==(const Button&) const = default;
    };
    std::array<Button, 8> buttons;

    bool operator==(const Buttons&) const = default;
};

struct Synth
{
    SynthModuleView view;
    int spot = SynthModuleView::kNoSpot; // the cursor's
    std::array<int8_t, SynthModule::kScopePoints> wave{};
    bool hasWave = false;
    bool muted = false;
    bool soloed = false;
    int note = -1;
    bool noteOn = false;
    int reverb = 0;
    int delay = 0;
    int level = 0;
    float meter = 0;
    // The list of engines, instead of the LFOs.
    static constexpr int kEngines = 11;
    bool showEngines = false;
    int engineCount = 0;
    int engine = 0;
    char engines[kEngines][12] = {}; // from firstEngine() on

    [[nodiscard]] int firstEngine() const
    {
        return std::clamp(engine - kEngines / 2, 0, std::max(0, engineCount - kEngines));
    }
};

void setTheme(const Theme& theme);

// `view` is a Strip, a Buttons, or a Synth for the others.
void strip(const void* view);
void buttons(const void* view);
void wave(const void* view);
void filter(const void* view);
void sends(const void* view);
void envelopes(const void* view); // or the drums
void lfos(const void* view);      // or the engines

struct Rect
{
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};
// Where a SynthModuleView::Spot is. Empty when this engine doesn't have it.
Rect spotRect(const Synth& synth, int spot);
// The button's frame, for going up from it.
Rect buttonRect(int button);
// From `from` one spot to the right (x = 1), left (-1), up (y = 1) or down (-1); or kNoSpot.
int nextSpot(const Synth& synth, const Rect& from, int x, int y);

// "C-4", as in the pattern editor: 60 is C-5.
void noteName(char (&text)[5], int note);
}
#endif
