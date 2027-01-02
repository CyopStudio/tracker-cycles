// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Sample files in (WAV, AIFF), Tracker instruments and project.mt out.
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

namespace conv {

constexpr int kRate = 44100;
constexpr int kMaxSlices = 48;

// The whole file as mono 16-bit at 44.1 kHz. false + err if it can't be read.
bool readSample(const std::string& path, std::vector<int16_t>& pcm, std::string& err);
// Takes the silence off its start and end (quieter than its peak by 60 dB or
// more), not out of its middle. Returns how many frames went.
size_t trimSilence(std::vector<int16_t>& pcm);
// Its length in seconds, from the header alone (0: can't be read).
double sampleSeconds(const std::string& path);

// One instrument: a single clip plays as One-Shot, or several as slices (an
// empty clip is a silent slice, which keeps the others' numbers).
struct Instrument {
    std::string name;  // what code calls it
    bool sliced = false;
    std::vector<std::vector<int16_t>> clips;
};
// Bytes of sample memory it takes on an Original Tracker
uint32_t memoryOf(const Instrument& in);
bool writePti(const std::string& path, const Instrument& in, std::string& err);
// true: the file is this instrument, as writePti() makes it
bool samePti(const std::string& path, const Instrument& in);
bool writeProjectFile(const std::string& path, const std::string& name, double bpm);

}  // namespace conv
