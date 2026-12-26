#pragma once
// The synth load test on the Mini / Tracker+ (test images only). See SynthLoadTest.h.
#if defined(SYNTH_LOAD_TEST) && defined(FEATURE_SYNTH)
#include "PolySynth/Core.h"

// Main loop: starts the test once the project has loaded, then runs it.
void synthLoadTestUpdate();
// Audio interrupt, instead of the stock synth parts. False until the test has started.
bool synthLoadTestRender(polysynth::AudioBufferStereoRef out);
#endif
