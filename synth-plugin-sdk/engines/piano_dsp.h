#pragma once
/**
 * The sound of the CPiano engine, without the SDK so that it also builds on a PC.
 *
 * It is mda Piano by Paul Kellett, which SuperDirt's `superpiano` plays: 15 looped samples with an
 * envelope, a low-pass filter and a comb filter for the width. One Voice here is one note.
 *
 * Written from the version for JUCE by M.I. Hollemans, https://github.com/hollance/mda-plugins-juce:
 *
 *   Copyright (c) 2008 Paul Kellett
 *   Copyright (c) 2021-2025 M.I. Hollemans (JUCE version)
 *
 *   Permission is hereby granted, free of charge, to any person obtaining a copy of this software
 *   and associated documentation files (the "Software"), to deal in the Software without
 *   restriction, including without limitation the rights to use, copy, modify, merge, publish,
 *   distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
 *   Software is furnished to do so, subject to the following conditions:
 *
 *   The above copyright notice and this permission notice shall be included in all copies or
 *   substantial portions of the Software.
 *
 *   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
 *   BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 *   NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
 *   DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 *   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace piano
{

// ---- the samples: 22,050 Hz, packed by tests/piano/pack_samples.cpp

constexpr int kBlock = 16;

struct Group
{
    int root; // the note of the sample
    int high; // the highest note that plays it
    int source; // where it is in mdaPianoData.h
    int length;
    int loop; // from its end, this far back
    unsigned offset; // where it is in piano_samples.bin
    int last; // the two samples before the loop
    int beforeLast;
};

constexpr Group kGroups[] = {
    { 36, 37, 0, 36275, 14774, 0, 3839, 2400 },
    { 40, 41, 36278, 46857, 16268, 38556, -5331, -5140 },
    { 43, 45, 83137, 63619, 33541, 88349, -2882, -2903 },
    { 48, 49, 146758, 58239, 21156, 155958, -1457, -2292 },
    { 52, 53, 204999, 39909, 17191, 217855, 7314, 7325 },
    { 55, 57, 244910, 46068, 23286, 260270, 6820, 7116 },
    { 60, 61, 290980, 51968, 18002, 309230, 1030, 1908 },
    { 64, 65, 342950, 48800, 19746, 364463, -3340, -3672 },
    { 67, 69, 391752, 45163, 22253, 416330, -7563, -7198 },
    { 72, 73, 436917, 31890, 8852, 464321, -12260, -11078 },
    { 76, 77, 468809, 23963, 9693, 498219, 10225, 10937 },
    { 79, 81, 492774, 39519, 10596, 523685, 1864, 2499 },
    { 84, 85, 532295, 27897, 6011, 565692, -315, -1511 },
    { 88, 89, 560194, 13927, 3414, 595340, -970, -1352 },
    { 93, 999, 574123, 12220, 2399, 610147, 5214, 6153 },
};

// What the next sample should be after `a`, and `b` before that.
inline int predict(int filter, int a, int b)
{
    constexpr int kFilters[8][2] = { { 0, 0 },     { 60, 0 },    { 115, -52 }, { 98, -55 },
                                     { 122, -60 }, { 126, -63 }, { 90, -40 },  { 127, -64 } };
    return (a * kFilters[filter][0] + b * kFilters[filter][1]) >> 6;
}

// ---- the piano

// The defaults are what SuperDirt sets for `superpiano` with a sustain of one second.
struct Params
{
    float tune = 0; // semitones
    float fine = 0; // -0.5 .. 0.5 semitones
    float dynamics = 0.8f; // how much quieter low velocities are
    float volume = 1;

    float hardness = 0.8f; // plays the sample of a lower key (above 0.5) or of a higher one
    float hardnessVelocity = 0.8f;
    float tone = 0.8f; // 0 = muffled
    float toneVelocity = 0.8f;

    float decay = 0.1f;
    float release = 0;
    bool pedal = false;

    float width = 0.2f;
    float random = 0.05f;
    float stretch = 0.1f; // of the tuning, 0.5 = none

    bool operator==(const Params&) const = default;
};

class Voice
{
  public:
    Voice(float sampleRate, const uint8_t* packedSamples)
      : rate(sampleRate)
      , samples(packedSamples)
    {
    }

    Params params;
    float pitchBend = 0; // semitones

    [[nodiscard]] bool active() const { return playing; }

    void noteOn(int newKey, float newVelocity) // 0..127
    {
        key = newKey;
        velocity = newVelocity;
        strike();
        std::fill_n(delay, kDelay, 0.0f);
        age = 0;
    }

    void noteOff() { held = false; }

    // Without the note's own end.
    void stop()
    {
        playing = held = false;
        y1 = x1 = 0;
        restLeft = restRight = lastLeft = lastRight = 0;
    }

    void render(float* outLeft, float* outRight, size_t count)
    {
        if (!playing)
        {
            std::fill_n(outLeft, count, 0.0f);
            std::fill_n(outRight, count, 0.0f);
            return;
        }
        if (!(params == used))
        {
            // The Tracker sends the macros of a step just after its note.
            if (age < kSettle)
            {
                strike();
            }
            else
            {
                shape();
            }
        }
        age = std::min(age + static_cast<int>(count), kSettle);
        if (!held && !released && !params.pedal)
        {
            released = true;
            shape();
        }
        const uint32_t step = static_cast<uint32_t>(
          std::min(65536.0f * 22050.0f / rate * std::exp(0.05776226505f * (semitones + params.fine + pitchBend)),
                   16.0f * 65536.0f));
        for (size_t i = 0; i < count; i++)
        {
            fraction += step;
            while (fraction >= 65536)
            {
                fraction -= 65536;
                now = next;
                next = decode();
            }
            const float x = envelope * (now + (next - now) * static_cast<float>(fraction) * (1.0f / 65536.0f));
            envelope *= fade;
            y1 += filter * (x + x1 - y1);
            x1 = x;
            const float l = left * y1;
            const float r = right * y1;
            delay[position] = l + r;
            position = (position + 1) % kDelay;
            const float wide = comb * delay[position];
            lastLeft = l + wide + restLeft;
            lastRight = r - wide + restRight;
            restLeft *= kRest;
            restRight *= kRest;
            outLeft[i] = params.volume * lastLeft;
            outRight[i] = params.volume * lastRight;
        }
        if (envelope < kSilence)
        {
            stop();
        }
    }

  private:
    static constexpr int kSettle = 384;
    static constexpr size_t kDelay = 128;
    static constexpr float kRest = 0.98f; // about a millisecond
    static constexpr float kSilence = 0.0001f / 32768.0f;

    // Starts the note, with the settings that only count from here on.
    void strike()
    {
        // What still sounds goes on from where it is and fades, or it would click.
        restLeft = lastLeft;
        restRight = lastRight;

        note = std::clamp(key + static_cast<int>(std::lround(params.tune)), 0, 127);
        const int away = (note - 60) * (note - 60);

        int harder = static_cast<int>(12.0f * params.hardness - 6.0f);
        if (velocity > 40.0f)
        {
            harder += static_cast<int>(0.12f * params.hardnessVelocity * (velocity - 40.0f));
        }
        group = kGroups;
        while (note > group->high + harder)
        {
            group++;
        }

        // The random tuning always is the same for a key.
        semitones = 0.077f * params.random * params.random * (static_cast<float>(away % 13) - 6.5f);
        if (note > 60)
        {
            semitones += 0.000434f * (params.stretch - 0.5f) * static_cast<float>(away);
        }
        semitones += static_cast<float>(note - group->root);

        const float sensitivity = 1.0f + 2.0f * params.dynamics - std::max(0.75f - 3.0f * params.dynamics, 0.0f);
        envelope = (0.5f + sensitivity) * std::pow(0.0078f * velocity, sensitivity) / 32768.0f;

        y1 = x1 = 0;
        fraction = 0;
        index = 0;
        last = beforeLast = 0;
        now = decode();
        next = decode();
        held = playing = true;
        released = false;
        shape();
    }

    // The settings that can also change while it sounds.
    void shape()
    {
        used = params;
        const float n = static_cast<float>(note);
        float f = 50.0f + params.tone * params.tone * 160.0f +
                  5.0f * params.toneVelocity * params.toneVelocity * (velocity - 64.0f);
        f = std::clamp(f, 55.0f + 0.25f * n, 210.0f);
        filter = std::min(f * f / rate, 1.0f);

        const float limited = std::clamp(n, 12.0f, 108.0f);
        const float width = std::min(0.04f * params.width, 0.03f) * (limited - 60.0f);
        comb = params.width * params.width;
        const float level = 0.2f * (1.5f - 0.79f * comb);
        left = level * (1.0f - width);
        right = level * (1.0f + width);

        // How fast it fades. The highest strings have no dampers.
        const float length = params.decay < 0.5f ? 0.25f + 1.5f * params.decay : 2.0f * params.decay;
        const float speed = released && note < 94 ? 2.0f + 0.017f * n - 2.0f * params.release
                                                  : -0.6f + 0.033f * std::max(limited, 44.0f) - length;
        fade = std::exp(-std::exp(speed) / rate);
    }

    float decode()
    {
        if (index > group->length)
        {
            index -= group->loop;
            last = group->last;
            beforeLast = group->beforeLast;
            header = samples[group->offset + index / kBlock * (kBlock + 1)];
        }
        const uint8_t* block = samples + group->offset + index / kBlock * (kBlock + 1);
        if (index % kBlock == 0)
        {
            header = block[0];
        }
        const int value = predict(header >> 4, last, beforeLast) +
                          static_cast<int8_t>(block[1 + index % kBlock]) * (1 << (header & 15));
        beforeLast = last;
        last = value;
        index++;
        return static_cast<float>(value);
    }

    float rate;
    const uint8_t* samples;
    const Group* group = kGroups;
    int index = 0; // of the next sample to decode
    int last = 0;
    int beforeLast = 0;
    uint8_t header = 0;
    uint32_t fraction = 0;
    float now = 0;
    float next = 0;

    Params used; // what this note goes by
    int key = 60;
    int note = 60; // the key with the tuning
    float velocity = 100;
    int age = 0; // up to kSettle
    float semitones = 0; // from the sample's own pitch
    float envelope = 0;
    float fade = 0;
    float filter = 1;
    float x1 = 0;
    float y1 = 0;
    float left = 0;
    float right = 0;
    float comb = 0;
    float delay[kDelay] = {};
    size_t position = 0;
    float lastLeft = 0;
    float lastRight = 0;
    float restLeft = 0;
    float restRight = 0;
    bool held = false;
    bool playing = false;
    bool released = false;
};

} // namespace piano
