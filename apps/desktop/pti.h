// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The Tracker's .pti instrument files: the 372-byte strInstrument of
// core/source/mtStructs.h behind a 16-byte header, a CRC, then 16-bit PCM
// (stereo: all of the left channel, then all of the right).
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

namespace desk {

enum PtiMode : uint8_t { kOneShot, kLoopForward, kLoopBackward, kPingpong, kSlice, kBeatSlice, kWavetable, kGranular };

struct Pti {
    std::string name;   // the sample's name as shown on the Tracker
    std::string token;  // the name code uses (tc::sampleToken): s "token"
    PtiMode mode = kOneShot;
    bool streamed = false;  // the Tracker plays it from the card
    int channels = 1;
    uint32_t frames = 0;
    // points in frames; loop1 / loop2 only for the loop modes
    uint32_t start = 0, loop1 = 0, loop2 = 0, end = 0;
    std::vector<uint32_t> slices;  // where each one starts (Slice / Beat Slice)
    bool sliceThrough = false;     // a slice plays on to the sample's end
    float tune = 0;                // semitones, fine tune included
    float gain = 1;                // amplitude of the volume setting (1 = the default, 50)
    float pan = 0.5f;              // 0..1
    // volume envelope (seconds); off: the note just starts and stops
    bool env = true;
    float delay = 0, attack = 0.01f, hold = 0, decay = 0, sustain = 1, release = 1;
    int filter = 0;  // 0 off, 1 low-pass, 2 high-pass, 3 band-pass
    float cutoff = 20000, q = 0.7f;
    // the PCM, one channel after the other (only with audio = true)
    std::vector<int16_t> pcm;

    bool playable() const { return mode != kWavetable && mode != kGranular; }
    // sample memory it takes on an Original Tracker (mono; the start of a streamed one)
    uint32_t trackerBytes() const;
};

// false + err if it isn't a Tracker instrument with audio
bool readPti(const std::string& path, Pti& out, std::string& err, bool audio);
// the samples as a 16-bit WAV
bool writeWav(const std::string& path, const Pti& p);

}  // namespace desk
