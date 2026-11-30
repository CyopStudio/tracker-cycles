// Host tests: Track and Global parameter pages (core/polix/edit/polix_params).
#include <string>

#include "../edit/polix_params.h"
#include "../edit/polix_scaleedit.h"
#include "test_util.h"

using namespace polix;

namespace
{

int find(Page page, const char* name)
{
    for (int i = 0; i < paramCount(page); i++)
        if (std::string(paramName(page, i)) == name)
            return i;
    return -1;
}

std::string txt(const Preset& p, const GlobalSettings& g, Page page, int track, const char* name)
{
    char b[24] = {};
    paramText(p, g, page, track, find(page, name), b, sizeof b);
    return b;
}

void testTrackPage()
{
    Preset p;
    GlobalSettings g;
    const Page T = Page::Track;
    CHECK(paramCount(T) == 30, "track page has 30 rows");
    CHECK_EQ_STR(paramGroup(T, find(T, "Pulses")), "LEN", "group");
    CHECK(find(T, "Swing") >= 0 && find(T, "CV type") >= 0 && find(T, "Positive limit") >= 0, "rows present");

    CHECK_EQ_STR(txt(p, g, T, 0, "Play order"), "Linear", "order default");
    paramStep(p, g, T, 0, find(T, "Play order"), 2, false);
    CHECK_EQ_STR(txt(p, g, T, 0, "Play order"), "Pendulum", "order step");
    CHECK_EQ_STR(txt(p, g, T, 1, "Play order"), "Linear", "pages are per track");

    CHECK_EQ_STR(txt(p, g, T, 0, "Pulses"), "Auto", "pulses auto");
    paramStep(p, g, T, 0, find(T, "Pulses"), 1, false);
    CHECK_EQ_STR(txt(p, g, T, 0, "Pulses"), "1", "pulses 1");
    paramStep(p, g, T, 0, find(T, "Pulses"), 1, true);
    CHECK_EQ_STR(txt(p, g, T, 0, "Pulses"), "9", "pulses coarse +8");
    paramReset(p, g, T, 0, find(T, "Pulses"));
    CHECK_EQ_STR(txt(p, g, T, 0, "Pulses"), "Auto", "reset to Auto");

    paramStep(p, g, T, 0, find(T, "Clock div"), 3, false);
    CHECK_EQ_STR(txt(p, g, T, 0, "Clock div"), "/4", "clock div");
    paramStep(p, g, T, 0, find(T, "Gate length"), 100, false);
    CHECK_EQ_STR(txt(p, g, T, 0, "Gate length"), "Hold", "gate length 100 = Hold");
    paramStep(p, g, T, 0, find(T, "Transpose"), -1, true);
    CHECK_EQ_STR(txt(p, g, T, 0, "Transpose"), "-12 st", "transpose coarse = octave");
    paramStep(p, g, T, 0, find(T, "Swing"), 99, false);
    CHECK_EQ_STR(txt(p, g, T, 0, "Swing"), "78%", "swing clamps at 78");

    CHECK_EQ_STR(txt(p, g, T, 0, "Velocity"), "100", "velocity default");
    paramStep(p, g, T, 0, find(T, "Velocity"), 5, false);
    CHECK_EQ_STR(txt(p, g, T, 0, "Velocity"), "Track CV", "enum clamps at the end");
    CHECK_EQ_STR(txt(p, g, T, 0, "Ratchets"), "Pulse", "ratchet mode default");
    CHECK_EQ_STR(txt(p, g, T, 0, "Pulse count"), "Switch", "pulse count source default");
    paramStep(p, g, T, 0, find(T, "Gate type"), 2, false);
    CHECK_EQ_STR(txt(p, g, T, 0, "Gate type"), "Sngl+Rst", "gate type source");
    CHECK(p.track[0].gateTypeSource == GateTypeSource::SingleRest, "gate type source stored");
    CHECK_EQ_STR(txt(p, g, T, 0, "Negative limit"), "-7", "negative limit shown negative");
}

void testGlobalPage()
{
    Preset p;
    GlobalSettings g;
    const Page G = Page::Global;
    CHECK(paramCount(G) == 25, "global page rows (4 + CTRL 6 + AUX 9 + OUT 4 + LOOPY 2)");
    CHECK_EQ_STR(txt(p, g, G, 0, "Scale"), "Major (Ionian)", "scale default");
    paramStep(p, g, G, 0, find(G, "Scale"), 27, false);
    CHECK_EQ_STR(txt(p, g, G, 0, "Scale"), "Chromatic", "scale step");
    paramStep(p, g, G, 0, find(G, "Scale"), 22, false);
    CHECK_EQ_STR(txt(p, g, G, 0, "Scale"), "User 1-1", "user scales after the factory ones");
    paramStep(p, g, G, 0, find(G, "Root"), 9, false);
    CHECK_EQ_STR(txt(p, g, G, 0, "Root"), "A", "root");
    CHECK_EQ_STR(txt(p, g, G, 0, "Bottom pitch"), "Root", "bottom pitch default");
    paramStep(p, g, G, 0, find(G, "Bottom pitch"), 1, false);
    CHECK_EQ_STR(txt(p, g, G, 0, "Bottom pitch"), "C", "bottom pitch C");
    CHECK(g.bottomPitch == 0, "bottom pitch is a global setting");
    paramStep(p, g, G, 0, find(G, "Total pulses"), 2, true);
    CHECK_EQ_STR(txt(p, g, G, 0, "Total pulses"), "32", "total pulses coarse 16");
}

void testPresetsPage()
{
    Preset p;
    GlobalSettings g;
    const Page P = Page::Presets;
    CHECK(paramCount(P) == 2, "presets page rows");
    CHECK_EQ_STR(txt(p, g, P, 0, "Load delay"), "Instant", "load delay default");
    paramStep(p, g, P, 0, find(P, "Load delay"), 2, false);
    CHECK(g.loadDelay == 2, "load delay is a global setting");
    CHECK_EQ_STR(txt(p, g, P, 0, "Queue pulses"), "16", "queue pulses default");
    paramStep(p, g, P, 0, find(P, "Queue pulses"), -1, true);
    CHECK_EQ_STR(txt(p, g, P, 0, "Queue pulses"), "--", "queue pulses -- (manual reset only)");
}

void testScaleEdit()
{
    Preset p;
    GlobalSettings g;
    CHECK(!scaleIsUser(p) && !toggleScaleNote(p, g, 1), "factory scales are read-only");
    CHECK(scaleAbsoluteMask(p, g) == 0x0AB5, "C major absolute mask");
    p.root = 2; // D major
    copyScaleToUser(p, g, 4);
    CHECK(userScaleIndex(p) == 4 && g.userScale[4].root == 2 && scaleAbsoluteMask(p, g) == ((0x0AB5 << 2 | 0x0AB5 >> 10) & 0xFFF),
          "copy D major into user 1-5 and select it");
    CHECK(toggleScaleNote(p, g, 0) && ((scaleAbsoluteMask(p, g) >> 0) & 1), "add C to the user scale (absolute)");
    CHECK(toggleScaleNote(p, g, 0) && !((scaleAbsoluteMask(p, g) >> 0) & 1), "remove it again");
    g.userScale[4].mask = 0x1;
    CHECK(!toggleScaleNote(p, g, 2), "can't empty a scale");

    const Page S = Page::Scale;
    CHECK(paramCount(S) == 3, "scale page rows");
    CHECK_EQ_STR(txt(p, g, S, 0, "Scale"), "User 1-5", "scale row");
    paramStep(p, g, S, 0, find(S, "Root"), 3, false);
    CHECK(g.userScale[4].root == 5 && p.root == 2, "root row edits the user scale's own root");
    paramStep(p, g, S, 0, find(S, "Lock (User mod)"), 1, false);
    CHECK(g.lockedUserScale == 4, "lock row");
    paramStep(p, g, S, 0, find(S, "Scale"), -20, false);
    paramStep(p, g, S, 0, find(S, "Root"), 1, false);
    CHECK(p.root == 3, "factory scale: root row edits the preset root");
    CHECK_EQ_STR(txt(p, g, S, 0, "Lock (User mod)"), "Off", "lock shows off for factory scales");
}

} // namespace

void runParamTests()
{
    testTrackPage();
    testGlobalPage();
    testPresetsPage();
    testScaleEdit();
}
