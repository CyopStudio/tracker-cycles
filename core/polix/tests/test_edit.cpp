// Host tests: editing logic behind the Polix screen (core/polix/edit).
#include <string>

#include "../edit/polix_edit.h"
#include "../engine/polix_engine.h"
#include "test_util.h"

using namespace polix;

namespace
{

std::string text(const Preset& p, const GlobalSettings& g, int stage, Lane lane, int track = 0)
{
    char b[16] = {};
    laneValueText(p, g, track, stage, lane, b, sizeof b);
    return b;
}

void testNames()
{
    char b[8];
    noteName(0, b, sizeof b);
    CHECK_EQ_STR(b, "C0", "note 0");
    noteName(13, b, sizeof b);
    CHECK_EQ_STR(b, "C#1", "note 13");
    noteName(-1, b, sizeof b);
    CHECK_EQ_STR(b, "B-1", "note -1");
    CHECK_EQ_STR(laneName(Lane::Prob), "Probability", "lane name");
    CHECK(laneIsPanel(Lane::GateType) && !laneIsPanel(Lane::Gate), "panel lanes");
}

void testSlider()
{
    Preset p; // C major, Slider Octaves 2 = 14 degrees over the slider
    GlobalSettings g;
    stepLane(p, g, 0, 0, Lane::Slider, 1, false);
    CHECK_EQ_STR(text(p, g, 0, Lane::Slider), "D0", "slider +1 degree");
    stepLane(p, g, 0, 0, Lane::Slider, 7, false);
    CHECK_EQ_STR(text(p, g, 0, Lane::Slider), "D1", "slider +7 degrees");
    stepLane(p, g, 0, 0, Lane::Slider, 1, true);
    CHECK_EQ_STR(text(p, g, 0, Lane::Slider), "C2", "slider coarse = an octave, clamped at the top");
    stepLane(p, g, 0, 0, Lane::Slider, 50, false);
    CHECK_EQ_STR(text(p, g, 0, Lane::Slider), "C2", "slider stops at the top");
    CHECK(p.panel.slider[0] == kSliderMax, "slider top is 1023");
    stepLane(p, g, 0, 0, Lane::Slider, -50, false);
    CHECK(p.panel.slider[0] == 0, "slider bottom is 0");
    p.track[0].transpose = 12;
    CHECK_EQ_STR(text(p, g, 0, Lane::Slider), "C1", "transpose shows in the note");
}

void testLanes()
{
    Preset p;
    GlobalSettings g;
    // Pitch override: the first detent takes the stage's current pitch.
    stepLane(p, g, 0, 2, Lane::Pitch, 1, false);
    CHECK_EQ_STR(text(p, g, 2, Lane::Pitch), "C0", "pitch override starts at the current pitch");
    stepLane(p, g, 0, 2, Lane::Pitch, 2, false);
    CHECK_EQ_STR(text(p, g, 2, Lane::Pitch), "E0", "pitch override in scale degrees");
    stepLane(p, g, 0, 2, Lane::Pitch, -5, false);
    CHECK_EQ_STR(text(p, g, 2, Lane::Pitch), "--", "below C0 clears the override");

    CHECK_EQ_STR(text(p, g, 1, Lane::Gate), "--", "gate default");
    stepLane(p, g, 0, 1, Lane::Gate, 1, false);
    CHECK_EQ_STR(text(p, g, 1, Lane::Gate), "Rest", "gate -> rest");
    stepLane(p, g, 0, 1, Lane::Gate, 1, false);
    stepLane(p, g, 0, 1, Lane::Gate, 1, true);
    CHECK_EQ_STR(text(p, g, 1, Lane::Gate), "11%", "gate percent, coarse");

    tapLane(p, 0, 3, Lane::GateType);
    CHECK_EQ_STR(text(p, g, 3, Lane::GateType), "Single", "tap cycles gate type");
    tapLane(p, 0, 3, Lane::GateType);
    tapLane(p, 0, 3, Lane::GateType);
    CHECK_EQ_STR(text(p, g, 3, Lane::GateType), "Hold", "gate type wraps to Hold");
    CHECK(laneLevel(p, 0, 3, Lane::GateType) == 3, "hold = full brightness");

    for (int i = 0; i < 8; i++)
        tapLane(p, 0, 4, Lane::PulseCount);
    CHECK_EQ_STR(text(p, g, 4, Lane::PulseCount), "1", "pulse count wraps 8 -> 1");

    tapLane(p, 1, 5, Lane::Skip);
    CHECK(p.track[1].stage[5].skip && !p.track[0].stage[5].skip, "edit lanes are per track");
    CHECK(laneLevel(p, 1, 5, Lane::Skip) == 3, "skip lit");

    stepLane(p, g, 0, 6, Lane::Cv, -15, false);
    CHECK_EQ_STR(text(p, g, 6, Lane::Cv), "-1.5V", "cv in volts");
    stepLane(p, g, 0, 6, Lane::Cv, 4, true);
    CHECK_EQ_STR(text(p, g, 6, Lane::Cv), "2.5V", "cv coarse 1 V");
    stepLane(p, g, 0, 6, Lane::Cv, 100, true);
    CHECK_EQ_STR(text(p, g, 6, Lane::Cv), "5.0V", "cv clamps at 5 V");

    stepLane(p, g, 0, 7, Lane::Prob, -3, true);
    CHECK_EQ_STR(text(p, g, 7, Lane::Prob), "70%", "probability coarse");
    clearLane(p, 0, 7, Lane::Prob);
    CHECK_EQ_STR(text(p, g, 7, Lane::Prob), "100%", "clear restores the default");

    stepLane(p, g, 0, 0, Lane::Accum, -2, false);
    CHECK_EQ_STR(text(p, g, 0, Lane::Accum), "-2", "accum signed");

    CHECK_EQ_STR(text(p, g, 1, Lane::Velocity), "--", "velocity default: track setting");
    CHECK(laneLevel(p, 0, 1, Lane::Velocity) == 0, "velocity -- unlit");
    stepLane(p, g, 0, 1, Lane::Velocity, 1, false);
    CHECK_EQ_STR(text(p, g, 1, Lane::Velocity), "100", "first detent from -- starts at 100");
    stepLane(p, g, 0, 1, Lane::Velocity, 3, true);
    CHECK_EQ_STR(text(p, g, 1, Lane::Velocity), "127", "coarse, clamped at 127");
    CHECK(laneLevel(p, 0, 1, Lane::Velocity) == 3, "loud = bright");
    stepLane(p, g, 0, 1, Lane::Velocity, -200, false);
    CHECK_EQ_STR(text(p, g, 1, Lane::Velocity), "1", "never below 1 by jog");
    stepLane(p, g, 0, 2, Lane::Velocity, -1, false);
    CHECK_EQ_STR(text(p, g, 2, Lane::Velocity), "100", "first detent down from -- also lands on 100");
    clearLane(p, 0, 1, Lane::Velocity);
    CHECK_EQ_STR(text(p, g, 1, Lane::Velocity), "--", "delete clears to --");
}

} // namespace

namespace
{
void testOrder()
{
    Preset p;
    CHECK_EQ_STR(orderName(p.track[0].order), "Linear", "default order");
    stepOrder(p, 0, 2);
    CHECK_EQ_STR(orderName(p.track[0].order), "Pendulum", "order +2");
    stepOrder(p, 0, -3);
    CHECK_EQ_STR(orderName(p.track[0].order), "Random", "order wraps backwards");
    CHECK(p.track[1].order == Order::Linear, "order is per track");
    toggleDirection(p, 1);
    CHECK(p.track[1].direction == Direction::Reverse, "direction toggles");
}

} // namespace

void runEditTests()
{
    testOrder();
    testNames();
    testSlider();
    testLanes();
}
