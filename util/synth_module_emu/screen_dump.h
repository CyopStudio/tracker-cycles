#pragma once
// What test 6 writes for the pictures of the screens (screens/). The same layout on both sides:
// no pointers in it.
#include "SynthModuleView.h"

struct ScreenDump
{
    char engine[12] = {};
    char patch[40] = {};
    SynthModuleView view;
    std::array<int8_t, SynthModule::kScopePoints> wave{};
    float peak = 0;
    float meter = 0;
    int level = 0;
};
