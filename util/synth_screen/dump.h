#pragma once
// What the emulator writes for the pictures. The same layout on both sides: no pointers in it.
#include "SynthPatchView.h"
#include "SynthScope.h"

struct Dump
{
    char engine[12] = {};
    char patch[40] = {};
    SynthPatchView view;
    std::array<int8_t, SynthScope::kPoints> wave{};
    bool hasWave = false;
};
