#pragma once
/**
 * The sound of the DX7 engine, without the SDK so that it also builds on a PC.
 *
 * Based on msfa, the "Music Synthesizer for Android", as it is in Dexed (source/msfa):
 *   https://github.com/google/music-synthesizer-for-android
 *   https://github.com/asb2m10/dexed
 *
 * Copyright 2012-2013 Google Inc.
 * Copyright 2016-2025 Pascal Gauthier.
 *
 * Licensed under the Apache License, Version 2.0 (the "License"); you may not use this file except in
 * compliance with the License. You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software distributed under the License is
 * distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or
 * implied. See the License for the specific language governing permissions and limitations under the
 * License.
 *
 * Changes: rewritten as one voice for a synth plugin, with tables made by the compiler. Settings can
 * change while a note sounds. Algorithms 4 and 6 have their whole feedback loop. New: an algorithm where
 * each operator modulates any other, and the FM, Attack, Decay and Release settings. Without portamento, microtuning
 * and the other engine types.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace dx7
{

constexpr int kOps = 6;
constexpr int kLgN = 6;
constexpr int kN = 1 << kLgN; // the envelopes and LFO go in steps of this many samples
constexpr int kRate = 44100;

// ---- the settings, in the order of the DX7's own voice data: operator 6 first, then 5 to 1

enum OpSetting : int
{
    kRate1 = 0, // to kRate1 + 3
    kLevel1 = 4, // to kLevel1 + 3
    kBreakPoint = 8,
    kLeftDepth,
    kRightDepth,
    kLeftCurve,
    kRightCurve,
    kRateScaling,
    kAmpModSens,
    kVelocitySens,
    kOutputLevel,
    kFixed,
    kCoarse,
    kFine,
    kDetune, // 7 = none
    kOpSettings
};

enum Setting : int
{
    kPitchRate1 = kOps * kOpSettings, // to + 3
    kPitchLevel1 = kPitchRate1 + 4, // to + 3
    kAlgorithm = kPitchLevel1 + 4, // 0 to 31, or kFree
    kFeedback,
    kOscSync,
    kLfoSpeed,
    kLfoDelay,
    kLfoPitch,
    kLfoAmp,
    kLfoSync,
    kLfoWave,
    kPitchModSens,
    kTranspose, // 24 = none
    kVoiceSettings // the end of the DX7's
};
constexpr int kFree = 32; // each operator modulates any other
static_assert(kVoiceSettings == 145);

struct Params
{
    // The DX7's "INIT VOICE".
    std::array<uint8_t, kVoiceSettings> voice = []
    {
        std::array<uint8_t, kVoiceSettings> v{};
        for (int op = 0; op < kOps; op++)
        {
            for (int i = 0; i < 4; i++)
            {
                v[op * kOpSettings + kRate1 + i] = 99;
                v[op * kOpSettings + kLevel1 + i] = i < 3 ? 99 : 0;
            }
            v[op * kOpSettings + kBreakPoint] = 39;
            v[op * kOpSettings + kOutputLevel] = op == kOps - 1 ? 99 : 0;
            v[op * kOpSettings + kCoarse] = 1;
            v[op * kOpSettings + kDetune] = 7;
        }
        for (int i = 0; i < 4; i++)
        {
            v[kPitchRate1 + i] = 99;
            v[kPitchLevel1 + i] = 50;
        }
        v[kOscSync] = 1;
        v[kLfoSpeed] = 35;
        v[kLfoSync] = 1;
        v[kPitchModSens] = 3;
        v[kTranspose] = 24;
        return v;
    }();

    float volume = 1;
    float fm = 1; // how much the modulators do
    // Added to the envelopes' rates, without the pitch envelope's.
    int attack = 0;
    int decay = 0;
    int release = 0;

    // For kFree, by the operators' own numbers from 0: how much [to][from], in radians, and how loud.
    float modulation[kOps][kOps] = {};
    float out[kOps] = { 1, 0, 0, 0, 0, 0 };
};

// ---- tables

namespace detail
{

constexpr int kSineBits = 10;

constexpr std::array<int32_t, (1 << kSineBits) + 1> kSine = []
{
    constexpr int kSize = 1 << kSineBits;
    constexpr int32_t kHalf = 1 << 29;
    constexpr int32_t c = 1073721611; // of 2 pi / 1024
    constexpr int32_t s = 6588356;
    std::array<int32_t, kSize + 1> table{};
    int32_t u = 1 << 30;
    int32_t v = 0;
    for (int i = 0; i < kSize / 2; i++)
    {
        table[i] = (v + 32) >> 6;
        table[i + kSize / 2] = -((v + 32) >> 6);
        const auto t = static_cast<int32_t>((int64_t{ u } * s + int64_t{ v } * c + kHalf) >> 30);
        u = static_cast<int32_t>((int64_t{ u } * c - int64_t{ v } * s + kHalf) >> 30);
        v = t;
    }
    return table;
}();

// Powers of two, `first` to twice that.
constexpr std::array<int32_t, 1025> octave(double first)
{
    std::array<int32_t, 1025> table{};
    const auto step = static_cast<double>(1.000677130693066356580L); // 2 ^ (1 / 1024)
    double y = first;
    for (auto& entry : table)
    {
        const double rounded = y + static_cast<double>(0.5L);
        entry = rounded >= 2147483647.0 ? 2147483647 : static_cast<int32_t>(rounded);
        y *= step;
    }
    return table;
}
constexpr auto kExp2 = octave(1 << 30);
constexpr auto kFrequency = octave(static_cast<double>(1LL << 44) / kRate);

inline int32_t between(const std::array<int32_t, 1025>& table, int32_t x)
{
    const int i = (x >> 14) & 1023;
    return table[i] + static_cast<int32_t>((int64_t{ table[i + 1] - table[i] } * (x & 16383)) >> 14);
}

// 2^24 is one octave or doubling in both.
inline int32_t exp2(int32_t x)
{
    const int shift = 6 - (x >> 24);
    return shift > 31 ? 0 : between(kExp2, x) >> std::max(shift, 0);
}
inline int32_t frequency(int32_t x)
{
    return between(kFrequency, x) >> std::clamp(static_cast<int>(20 - (x >> 24)), 0, 31);
}

// One turn is 2^24, and so is the result at 1.
inline int32_t sine(uint32_t phase)
{
    const uint32_t i = (phase >> (24 - kSineBits)) & ((1 << kSineBits) - 1);
    const auto rest = static_cast<int32_t>(phase & 16383);
    const int32_t y = kSine[i];
    // Neighbours are less than 2^17 apart.
    return y + (((kSine[i + 1] - y) * rest) >> 14);
}

inline int32_t scaled(int32_t y, int32_t gain)
{
    return static_cast<int32_t>((int64_t{ y } * gain) >> 24);
}

constexpr uint8_t kLowLevels[] = { 0, 5, 9, 13, 17, 20, 23, 25, 27, 29, 31, 33, 35, 37, 39, 41, 42, 43, 45, 46 };
constexpr int levelOf(int setting) { return setting >= 20 ? 28 + setting : kLowLevels[setting]; }

// How long a stage of the envelope lasts that goes nowhere, in samples, by its rate.
constexpr int32_t kStill[] = {
    1764000, 1764000, 1411200, 1411200, 1190700, 1014300, 992250, 882000, 705600, 705600, 584325,
    507150,  502740,  441000,  418950,  352800,  308700,  286650, 253575, 220500, 220500, 176400,
    145530,  145530,  125685,  110250,  110250,  88200,   88200,  74970,  61740,  61740,  55125,
    48510,   44100,   37485,   31311,   30870,   27562,   27562,  22050,  18522,  17640,  15435,
    14112,   13230,   11025,   9261,    9261,    7717,    6615,   6615,   5512,   5512,   4410,
    3969,    3969,    3439,    2866,    2690,    2249,    1984,   1896,   1808,   1411,   1367,
    1234,    1146,    926,     837,     837,     705,     573,    573,    529,    441,    441,
};

constexpr uint8_t kVelocity[64] = {
    0,   70,  86,  97,  106, 114, 121, 126, 132, 138, 142, 148, 152, 156, 160, 163,
    166, 170, 173, 174, 178, 181, 184, 186, 189, 190, 194, 196, 198, 200, 202, 205,
    206, 209, 211, 214, 216, 218, 220, 222, 224, 225, 227, 229, 230, 232, 233, 235,
    237, 238, 240, 241, 242, 243, 244, 246, 246, 248, 249, 250, 251, 252, 253, 254
};

constexpr uint8_t kExponential[] = { 0,  1,  2,  3,  4,  5,  6,   7,   8,   9,   11,  14,  16,  19,  23,  27, 33,
                                     39, 47, 56, 66, 80, 94, 110, 126, 142, 158, 174, 190, 206, 222, 238, 250 };

constexpr int32_t kRatios[32] = { -16777216, 0,        16777216, 26591258, 33554432, 38955489, 43368474, 47099600,
                                  50331648,  53182516, 55732705, 58039632, 60145690, 62083076, 63876816, 65546747,
                                  67108864,  68576247, 69959732, 71268397, 72509921, 73690858, 74816848, 75892776,
                                  76922906,  77910978, 78860292, 79773775, 80654032, 81503396, 82323963, 83117622 };

constexpr uint8_t kPitchSens[] = { 0, 10, 20, 33, 55, 92, 153, 255 };
constexpr uint32_t kAmpSens[] = { 0, 4342338, 7171437, 16777216 };

constexpr uint8_t kPitchRates[] = {
    1,   2,   3,   3,   4,   4,   5,   5,   6,   6,   7,   7,   8,   8,   9,   9,   10,  10,  11,  11,
    12,  12,  13,  13,  14,  14,  15,  16,  16,  17,  18,  18,  19,  20,  21,  22,  23,  24,  25,  26,
    27,  28,  30,  31,  33,  34,  36,  37,  38,  39,  41,  42,  44,  46,  47,  49,  51,  53,  54,  56,
    58,  60,  62,  64,  66,  68,  70,  72,  74,  76,  79,  82,  85,  88,  91,  94,  98,  102, 106, 110,
    115, 120, 125, 130, 135, 141, 147, 153, 159, 165, 171, 178, 185, 193, 202, 211, 232, 243, 254, 255
};
constexpr int8_t kPitchLevels[] = {
    -128, -116, -104, -95, -85, -76, -68, -61, -56, -52, -49, -46, -43, -41, -39, -37, -35, -33, -32, -31,
    -30,  -29,  -28,  -27, -26, -25, -24, -23, -22, -21, -20, -19, -18, -17, -16, -15, -14, -13, -12, -11,
    -10,  -9,   -8,   -7,  -6,  -5,  -4,  -3,  -2,  -1,  0,   1,   2,   3,   4,   5,   6,   7,   8,   9,
    10,   11,   12,   13,  14,  15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  26,  27,  28,  29,
    30,   31,   32,   33,  34,  35,  38,  40,  43,  46,  49,  53,  58,  65,  73,  82,  92,  103, 115, 127
};

// In millionths of a Hz, measured; for 4437500000 steps of the phase
constexpr uint32_t kLfoRates[] = {
    62541, 125031, 312393, 437120, 624610, 750694, 936330, 1125302, 1249609, 1436782,
    1560915, 1752081, 1875117, 2062494, 2247191, 2374451, 2560492, 2686728, 2873976, 2998950,
    3188013, 3369840, 3500175, 3682224, 3812065, 4000800, 4186202, 4310716, 4501260, 4623209,
    4814636, 4930480, 5121901, 5315191, 5434783, 5617346, 5750431, 5946717, 6062811, 6248438,
    6431695, 6564264, 6749460, 6868132, 7052186, 7250580, 7375719, 7556294, 7687577, 7877738,
    7993605, 8181967, 8372405, 8504848, 8685079, 8810573, 8986341, 9122423, 9300595, 9500285,
    9607994, 9798158, 9950249, 10117361, 11251125, 11384335, 12562814, 13676149, 13904338, 15092062,
    16366612, 16638935, 17869907, 19193858, 19425019, 20833333, 21034918, 22502250, 24003841, 24260068,
    25746653, 27173913, 27578599, 29052876, 30693677, 31191516, 32658393, 34317090, 34674064, 36416606,
    38197097, 38550501, 40387722, 40749796, 42625746, 44326241, 44883303, 46772685, 48590865, 49261084,
};

// What an operator reads and writes. The first is operator 6.
enum Bus : uint8_t
{
    kOutOne = 1,
    kOutTwo = 2,
    kAdd = 4,
    kInShift = 4,
    kSelf = 0xc0, // it has the feedback
};
constexpr uint8_t kAlgorithms[32][kOps] = {
    { 0xc1, 0x11, 0x11, 0x14, 0x01, 0x14 }, // 1
    { 0x01, 0x11, 0x11, 0x14, 0xc1, 0x14 },
    { 0xc1, 0x11, 0x14, 0x01, 0x11, 0x14 },
    { 0x01, 0x11, 0x14, 0x01, 0x11, 0x14 }, // 4: from operator 4 to 6, see loopEnd()
    { 0xc1, 0x14, 0x01, 0x14, 0x01, 0x14 },
    { 0x01, 0x14, 0x01, 0x14, 0x01, 0x14 }, // 6: from operator 5 to 6
    { 0xc1, 0x11, 0x05, 0x14, 0x01, 0x14 },
    { 0x01, 0x11, 0xc5, 0x14, 0x01, 0x14 },
    { 0x01, 0x11, 0x05, 0x14, 0xc1, 0x14 },
    { 0x01, 0x05, 0x14, 0xc1, 0x11, 0x14 }, // 10
    { 0xc1, 0x05, 0x14, 0x01, 0x11, 0x14 },
    { 0x01, 0x05, 0x05, 0x14, 0xc1, 0x14 },
    { 0xc1, 0x05, 0x05, 0x14, 0x01, 0x14 },
    { 0xc1, 0x05, 0x11, 0x14, 0x01, 0x14 },
    { 0x01, 0x05, 0x11, 0x14, 0xc1, 0x14 }, // 15
    { 0xc1, 0x11, 0x02, 0x25, 0x05, 0x14 },
    { 0x01, 0x11, 0x02, 0x25, 0xc5, 0x14 },
    { 0x01, 0x11, 0x11, 0xc5, 0x05, 0x14 },
    { 0xc1, 0x14, 0x14, 0x01, 0x11, 0x14 },
    { 0x01, 0x05, 0x14, 0xc1, 0x14, 0x14 }, // 20
    { 0x01, 0x14, 0x14, 0xc1, 0x14, 0x14 },
    { 0xc1, 0x14, 0x14, 0x14, 0x01, 0x14 },
    { 0xc1, 0x14, 0x14, 0x01, 0x14, 0x04 },
    { 0xc1, 0x14, 0x14, 0x14, 0x04, 0x04 },
    { 0xc1, 0x14, 0x14, 0x04, 0x04, 0x04 }, // 25
    { 0xc1, 0x05, 0x14, 0x01, 0x14, 0x04 },
    { 0x01, 0x05, 0x14, 0xc1, 0x14, 0x04 },
    { 0x04, 0xc1, 0x11, 0x14, 0x01, 0x14 },
    { 0xc1, 0x14, 0x01, 0x14, 0x04, 0x04 },
    { 0x04, 0xc1, 0x11, 0x14, 0x04, 0x04 }, // 30
    { 0xc1, 0x14, 0x04, 0x04, 0x04, 0x04 },
    { 0xc4, 0x04, 0x04, 0x04, 0x04, 0x04 },
};
// How many operators, from 6 down, are in a loop of more than one.
constexpr int loopLength(int algorithm) { return algorithm == 3 ? 3 : algorithm == 5 ? 2 : 0; }

constexpr bool isCarrier(int algorithm, int op)
{
    return algorithm < 32 && (kAlgorithms[algorithm][op] & 7) == kAdd;
}

} // namespace detail

// ---- an operator's envelope: levels where 2^24 is a doubling, one for each kN samples

class Envelope
{
  public:
    void start(const Params& params, const uint8_t* settings, int newOutLevel, int newScaling)
    {
        read(params, settings, newScaling);
        outLevel = startLevel = newOutLevel;
        level = 0;
        down = true;
        advance(0);
    }

    // New settings for a note that sounds.
    void change(const Params& params, const uint8_t* settings, int newOutLevel, int newScaling)
    {
        outLevel = newOutLevel;
        const auto wasRates = rates;
        const auto wasLevels = levels;
        const int wasScaling = scaling;
        read(params, settings, newScaling);
        if (wasRates == rates && wasLevels == levels && wasScaling == scaling)
        {
            return;
        }
        if (stage == 3 && down && wasLevels[2] != levels[2])
        {
            advance(2);
        }
        else if (stage < 4 && (stage != 3 || !down))
        {
            advance(stage);
        }
    }

    void release()
    {
        if (down)
        {
            down = false;
            advance(3);
        }
    }

    [[nodiscard]] bool ended() const { return stage == 4; }

    int32_t next()
    {
        if (still > 0)
        {
            still -= kN;
            if (still <= 0)
            {
                still = 0;
                advance(stage + 1);
            }
        }
        if (still == 0 && (stage < 3 || (stage == 3 && !down)))
        {
            if (rising)
            {
                level = std::max(level, int32_t{ 1716 << 16 });
                level += (((17 << 24) - level) >> 24) * step;
                if (level >= target)
                {
                    level = target;
                    advance(stage + 1);
                }
            }
            else
            {
                level -= step;
                if (level <= target)
                {
                    level = target;
                    advance(stage + 1);
                }
            }
        }
        return level + (outLevel - startLevel) * 65536;
    }

  private:
    void read(const Params& params, const uint8_t* settings, int newScaling)
    {
        const int faster[] = { params.attack, params.decay, params.decay, params.release };
        for (int i = 0; i < 4; i++)
        {
            rates[i] = static_cast<uint8_t>(std::clamp(settings[kRate1 + i] + faster[i], 0, 99));
            levels[i] = settings[kLevel1 + i];
        }
        scaling = newScaling;
    }

    void advance(int to)
    {
        stage = to;
        still = 0;
        if (stage > 3)
        {
            return;
        }
        const int setting = levels[stage];
        target = std::max(((detail::levelOf(setting) >> 1) << 6) + startLevel - 4256, 16) << 16;
        rising = target > level;
        const int rate = std::min(((rates[stage] * 41) >> 6) + scaling, 63);
        if (target == level || (stage == 0 && setting == 0))
        {
            const int stillRate = std::min(rates[stage] + scaling, 99);
            still = stillRate < 77 ? detail::kStill[stillRate] : 20 * (99 - stillRate);
            if (stillRate < 77 && stage == 0 && setting == 0)
            {
                still /= 20;
            }
        }
        step = (4 + (rate & 3)) << (2 + kLgN + (rate >> 2));
    }

    std::array<uint8_t, 4> rates{};
    std::array<uint8_t, 4> levels{};
    int scaling = 0;
    int outLevel = 0;
    int startLevel = 0; // outLevel when the note started
    int32_t level = 0;
    int32_t target = 0;
    int32_t step = 0;
    int32_t still = 0; // samples until the next stage
    int stage = 4;
    bool rising = false;
    bool down = false;
};

class PitchEnvelope
{
  public:
    void start(const uint8_t* settings)
    {
        read(settings);
        level = detail::kPitchLevels[levels[3]] * (1 << 19);
        down = true;
        advance(0);
    }

    void change(const uint8_t* settings)
    {
        const auto wasRates = rates;
        const auto wasLevels = levels;
        read(settings);
        if (wasRates != rates || wasLevels != levels)
        {
            advance(stage == 3 && down ? 2 : stage);
        }
    }

    void release()
    {
        down = false;
        advance(3);
    }

    int32_t next()
    {
        if (stage < 3 || (stage == 3 && !down))
        {
            level += rising ? step : -step;
            if (rising ? level >= target : level <= target)
            {
                level = target;
                advance(stage + 1);
            }
        }
        return level;
    }

  private:
    static constexpr int32_t kUnit = 1143; // 2^24 * kN / (21.3 * kRate)

    void read(const uint8_t* settings)
    {
        for (int i = 0; i < 4; i++)
        {
            rates[i] = settings[i];
            levels[i] = settings[4 + i];
        }
    }

    void advance(int to)
    {
        stage = to;
        if (stage < 4)
        {
            target = detail::kPitchLevels[levels[stage]] * (1 << 19);
            rising = target > level;
            step = detail::kPitchRates[rates[stage]] * kUnit;
        }
    }

    std::array<uint8_t, 4> rates{};
    std::array<uint8_t, 4> levels{};
    int32_t level = 0;
    int32_t target = 0;
    int32_t step = 0;
    int stage = 4;
    bool rising = false;
    bool down = false;
};

class Lfo
{
  public:
    void set(const uint8_t* voice)
    {
        constexpr uint64_t kHertz = 4437500000ull * kN / kRate;
        step = static_cast<uint32_t>(detail::kLfoRates[voice[kLfoSpeed]] * kHertz / 1000000);
        const int a = 99 - voice[kLfoDelay];
        if (a == 99)
        {
            delayStep = fadeStep = ~0u;
        }
        else
        {
            const int b = (16 + (a & 15)) << (1 + (a >> 4));
            delayStep = kUnit * static_cast<uint32_t>(b);
            fadeStep = kUnit * static_cast<uint32_t>(std::max(b & 0xff80, 0x80));
        }
        wave = voice[kLfoWave];
        sync = voice[kLfoSync] != 0;
    }

    void start()
    {
        if (sync)
        {
            phase = (1u << 31) - 1;
        }
        delay = 0;
    }

    int32_t next() // 0 to 2^24
    {
        phase += step;
        switch (wave)
        {
            case 0: // triangle
                return static_cast<int32_t>(((phase >> 7) ^ (0u - (phase >> 31))) & 0xffffff);
            case 1: // down
                return static_cast<int32_t>((~phase ^ (1u << 31)) >> 8);
            case 2: // up
                return static_cast<int32_t>((phase ^ (1u << 31)) >> 8);
            case 3: // square
                return static_cast<int32_t>((~phase >> 7) & (1u << 24));
            case 4: return (1 << 23) + (detail::sine(phase >> 8) >> 1);
            default: // sample and hold
                if (phase < step)
                {
                    random = static_cast<uint8_t>(random * 179 + 17);
                }
                return ((random ^ 0x80) + 1) << 16;
        }
    }

    int32_t nextDelay() // how much of it, 0 to 2^24
    {
        const uint32_t to = delay + (delay < (1u << 31) ? delayStep : fadeStep);
        if (to < delay || delayStep == ~0u)
        {
            return 1 << 24;
        }
        delay = to;
        return to < (1u << 31) ? 0 : static_cast<int32_t>((to >> 7) & 0xffffff);
    }

  private:
    static constexpr uint32_t kUnit = 36558; // 2^32 / 15.5 s / 11 * kN / kRate

    uint32_t phase = 0;
    uint32_t step = 0;
    uint32_t delay = 0;
    uint32_t delayStep = 0;
    uint32_t fadeStep = 0;
    int wave = 0;
    uint8_t random = 0;
    bool sync = false;
};

// ---- a voice, which is one note

class Voice
{
  public:
    Params params;
    bool changed = true; // set this with params
    float pitchBend = 0; // semitones

    [[nodiscard]] bool active() const { return playing; }

    void noteOn(int newKey, float newVelocity) // 0..127
    {
        key = newKey;
        velocity = std::clamp(static_cast<int>(std::lround(newVelocity)), 0, 127);
        settle(true);
        lfo.start();
        if (params.voice[kOscSync] != 0)
        {
            for (auto& op : ops)
            {
                op.phase = 0;
            }
            std::fill_n(feedback, 2, 0);
            std::fill_n(last, kOps, 0);
        }
        playing = true;
        ending = false;
    }

    void noteOff()
    {
        for (auto& op : ops)
        {
            op.envelope.release();
        }
        pitch.release();
    }

    // `count` is a multiple of kN.
    void render(float* out, size_t count)
    {
        if (!playing)
        {
            std::fill_n(out, count, 0.0f);
            return;
        }
        if (changed)
        {
            settle(false);
        }
        for (size_t at = 0; at < count; at += kN)
        {
            alignas(8) int32_t mix[kN];
            renderPart(mix);
            // Six carriers at the most, each 2^25 at its loudest.
            const float level = params.volume * (1.0f / (1 << 27));
            for (int i = 0; i < kN; i++)
            {
                out[at + i] = level * static_cast<float>(mix[i]);
            }
        }
    }

  private:
    struct Operator
    {
        Envelope envelope;
        int32_t logFrequency = 0;
        uint32_t ampSens = 0;
        bool fixed = false;
        bool carrier = false;

        uint32_t phase = 0;
        int32_t step = 0;
        int32_t gain = 0; // now
        int32_t nextGain = 0; // after these kN samples
    };
    struct Route
    {
        uint8_t from;
        uint8_t to;
        int32_t amount; // 2^16 is 1
    };

    static int scaleLevel(int key, const uint8_t* s)
    {
        const int off = key - s[kBreakPoint] - 17;
        const bool right = off >= 0;
        const int group = right ? (off + 1) / 3 : -(off - 1) / 3;
        const int depth = right ? s[kRightDepth] : s[kLeftDepth];
        const int curve = right ? s[kRightCurve] : s[kLeftCurve];
        const int size =
          curve == 0 || curve == 3
            ? (group * depth * 329) >> 12
            : (detail::kExponential[std::min(group, static_cast<int>(std::size(detail::kExponential)) - 1)] * depth *
               329) >>
                15;
        return curve < 2 ? -size : size;
    }

    static int32_t logFrequencyOf(int key, const uint8_t* s)
    {
        const int detune = s[kDetune] - 7;
        if (s[kFixed] != 0)
        {
            return ((4458616 * ((s[kCoarse] & 3) * 100 + s[kFine])) >> 3) + (detune > 0 ? 13457 * detune : 0);
        }
        // 440 Hz is key 69
        int32_t log = 50857777 + (1 << 24) / 12 * key;
        const float octaves = static_cast<float>(log) / (1 << 24);
        log += static_cast<int32_t>(0.0209f / 7 * std::exp(-0.396f * octaves) * static_cast<float>(log) *
                                    static_cast<float>(detune));
        log += detail::kRatios[s[kCoarse] & 31];
        if (s[kFine] != 0)
        {
            log += static_cast<int32_t>(
              std::floor(24204406.323123f * std::log(1.0f + 0.01f * static_cast<float>(s[kFine])) + 0.5f));
        }
        return log;
    }

    // Reads the settings, for a new note or one that sounds.
    void settle(bool start)
    {
        changed = false;
        const auto& v = params.voice;
        const int note = std::clamp(key + v[kTranspose] - 24, 0, 127);
        algorithm = std::min(static_cast<int>(v[kAlgorithm]), kFree);
        // As a level: 2^24 is a doubling.
        const auto fm = static_cast<int32_t>(
          params.fm > 0.001f ? std::log2(params.fm) * (1 << 24) : -10.0f * (1 << 24));
        for (int o = 0; o < kOps; o++)
        {
            const uint8_t* s = &v[o * kOpSettings];
            auto& op = ops[o];
            int level = std::min(detail::levelOf(s[kOutputLevel]) + scaleLevel(note, s), 127) * 32;
            level += ((s[kVelocitySens] * (detail::kVelocity[velocity >> 1] - 239) + 7) >> 3) * 16;
            level = std::max(level, 0);
            const int scaling = (s[kRateScaling] * std::clamp(note / 3 - 7, 0, 31)) >> 3;
            if (start)
            {
                op.envelope.start(params, s, level, scaling);
            }
            else
            {
                op.envelope.change(params, s, level, scaling);
            }
            op.logFrequency = logFrequencyOf(note, s);
            op.fixed = s[kFixed] != 0;
            op.ampSens = detail::kAmpSens[s[kAmpModSens] & 3];
            op.carrier = detail::isCarrier(algorithm, o);
            fmLevel[o] = op.carrier || algorithm == kFree ? 0 : fm;
        }
        if (start)
        {
            pitch.start(&v[kPitchRate1]);
        }
        else
        {
            pitch.change(&v[kPitchRate1]);
        }
        lfo.set(v.data());
        feedbackShift = v[kFeedback] != 0 ? 8 - v[kFeedback] : 16;
        pitchDepth = (v[kLfoPitch] * 165) >> 6;
        pitchSens = detail::kPitchSens[v[kPitchModSens] & 7];
        ampDepth = (v[kLfoAmp] * 165) >> 6;

        routeCount = 0;
        for (int to = 0; algorithm == kFree && to < kOps; to++)
        {
            outs[to] = 0;
            const int o = kOps - 1 - to;
            for (int from = 0; from < kOps; from++)
            {
                // At level 99 an operator reaches 2^25.
                const float amount = params.modulation[to][from] * params.fm * (65536.0f / 2 / 6.2831853f);
                if (std::fabs(amount) >= 1)
                {
                    routes[routeCount++] = { static_cast<uint8_t>(kOps - 1 - from), static_cast<uint8_t>(o),
                                             static_cast<int32_t>(amount) };
                }
            }
        }
        for (int o = 0; o < kOps; o++)
        {
            outs[o] = static_cast<int32_t>(params.out[kOps - 1 - o] * 65536.0f);
            ops[o].carrier = algorithm == kFree ? outs[o] != 0 : ops[o].carrier;
        }
    }

    void renderPart(int32_t* mix)
    {
        const int32_t wave = lfo.next();
        const int32_t delay = lfo.nextDelay();

        const auto depth = static_cast<int64_t>(static_cast<uint32_t>(pitchDepth) * static_cast<uint32_t>(delay));
        const int64_t swing = pitchSens * (wave - (1 << 23));
        const auto bend = static_cast<int32_t>(pitchBend * ((1 << 24) / 12.0f));
        const int32_t moved = pitch.next() + static_cast<int32_t>((depth * swing) / (int64_t{ 1 } << 39)) + bend;

        auto quieter = static_cast<uint32_t>((int64_t{ ampDepth } * delay) >> 8);
        quieter = static_cast<uint32_t>((int64_t{ quieter } * ((1 << 24) - wave)) >> 24);

        bool sounding = false;
        for (int o = 0; o < kOps; o++)
        {
            auto& op = ops[o];
            int32_t level = op.envelope.next();
            if (op.ampSens != 0) // a little quieter even without the LFO, as in Dexed
            {
                const auto sens = static_cast<uint32_t>((uint64_t{ quieter } * op.ampSens) >> 24);
                const auto part = static_cast<uint32_t>(std::exp(static_cast<float>(sens) / 262144 * 0.07f + 12.2f));
                level -= static_cast<int32_t>((static_cast<uint64_t>(std::max(level, int32_t{ 0 })) * (uint64_t{ part } << 4)) >> 28);
            }
            level += fmLevel[o];
            op.nextGain = detail::exp2(level - 14 * (1 << 24));
            op.step = detail::frequency(op.logFrequency + (op.fixed ? bend : moved));
            // A carrier may have an end level above 0. The DX7 plays on then, but here a voice has to end.
            sounding = sounding || (op.carrier && !op.envelope.ended());
        }
        if (!sounding)
        {
            if (ending)
            {
                playing = false;
            }
            for (auto& op : ops)
            {
                op.nextGain = 0;
            }
            ending = true;
        }

        if (algorithm == kFree)
        {
            renderFree(mix);
        }
        else
        {
            renderAlgorithm(mix);
        }
        for (auto& op : ops)
        {
            op.gain = op.nextGain;
            op.phase += static_cast<uint32_t>(op.step) << kLgN;
        }
    }

    static int32_t slope(const Operator& op) { return (op.nextGain - op.gain + kN / 2) >> kLgN; }

    void renderAlgorithm(int32_t* mix)
    {
        constexpr int32_t kSilent = 1120;
        alignas(8) int32_t buses[2][kN];
        int32_t* const targets[] = { mix, buses[0], buses[1] };
        bool filled[3] = {};
        int o = 0;
        if (const int loop = detail::loopLength(algorithm); loop > 0 && feedbackShift < 16)
        {
            renderLoop(mix, loop);
            filled[0] = true;
            o = loop;
        }
        for (; o < kOps; o++)
        {
            auto& op = ops[o];
            const int flags = detail::kAlgorithms[algorithm][o];
            const int from = (flags >> detail::kInShift) & 3;
            const int to = flags & 3;
            const bool add = (flags & detail::kAdd) != 0 && filled[to];
            if (op.gain < kSilent && op.nextGain < kSilent)
            {
                filled[to] = filled[to] && (flags & detail::kAdd) != 0;
                continue;
            }
            const int32_t* in = from != 0 && filled[from] ? buses[from - 1] : nullptr;
            const bool self = (flags & detail::kSelf) == detail::kSelf && feedbackShift < 16;
            if (add)
            {
                self ? renderSelf<true>(op, targets[to])
                : in ? renderOne<true, true>(op, targets[to], in)
                     : renderOne<true, false>(op, targets[to], in);
            }
            else
            {
                self ? renderSelf<false>(op, targets[to])
                : in ? renderOne<false, true>(op, targets[to], in)
                     : renderOne<false, false>(op, targets[to], in);
            }
            filled[to] = true;
        }
        if (!filled[0])
        {
            std::fill_n(mix, kN, 0);
        }
    }

    template<bool add, bool modulated>
    static void renderOne(const Operator& op, int32_t* to, const int32_t* in)
    {
        const int32_t change = slope(op);
        int32_t gain = op.gain;
        uint32_t phase = op.phase;
        for (int i = 0; i < kN; i++)
        {
            gain += change;
            const uint32_t at = modulated ? phase + static_cast<uint32_t>(in[i]) : phase;
            const int32_t y = detail::scaled(detail::sine(at), gain);
            to[i] = add ? to[i] + y : y;
            phase += static_cast<uint32_t>(op.step);
        }
    }

    template<bool add>
    void renderSelf(const Operator& op, int32_t* to)
    {
        const int32_t change = slope(op);
        int32_t gain = op.gain;
        uint32_t phase = op.phase;
        int32_t before = feedback[0];
        int32_t y = feedback[1];
        for (int i = 0; i < kN; i++)
        {
            gain += change;
            const int32_t back = (before + y) >> (feedbackShift + 1);
            before = y;
            y = detail::scaled(detail::sine(phase + static_cast<uint32_t>(back)), gain);
            to[i] = add ? to[i] + y : y;
            phase += static_cast<uint32_t>(op.step);
        }
        feedback[0] = before;
        feedback[1] = y;
    }

    // Operator 6 into 5 (into 4) and back into 6.
    void renderLoop(int32_t* mix, int length)
    {
        int32_t change[3], gain[3];
        uint32_t phase[3];
        for (int o = 0; o < length; o++)
        {
            change[o] = slope(ops[o]);
            gain[o] = ops[o].gain;
            phase[o] = ops[o].phase;
        }
        for (int i = 0; i < kN; i++)
        {
            int32_t y = (feedback[0] + feedback[1]) >> (feedbackShift + 1);
            for (int o = 0; o < length; o++)
            {
                gain[o] += change[o];
                y = detail::scaled(detail::sine(phase[o] + static_cast<uint32_t>(y)), gain[o]);
                phase[o] += static_cast<uint32_t>(ops[o].step);
            }
            feedback[0] = feedback[1];
            feedback[1] = y;
            mix[i] = y;
        }
    }

    // Everything goes by what the operators had a sample ago.
    void renderFree(int32_t* mix)
    {
        int32_t change[kOps], gain[kOps];
        uint32_t phase[kOps];
        for (int o = 0; o < kOps; o++)
        {
            change[o] = slope(ops[o]);
            gain[o] = ops[o].gain;
            phase[o] = ops[o].phase;
        }
        for (int i = 0; i < kN; i++)
        {
            int32_t in[kOps] = {};
            for (int r = 0; r < routeCount; r++)
            {
                const auto& route = routes[r];
                in[route.to] += static_cast<int32_t>((int64_t{ last[route.from] } * route.amount) >> 16);
            }
            int64_t sum = 0;
            for (int o = 0; o < kOps; o++)
            {
                gain[o] += change[o];
                last[o] = detail::scaled(detail::sine(phase[o] + static_cast<uint32_t>(in[o])), gain[o]);
                phase[o] += static_cast<uint32_t>(ops[o].step);
                sum += int64_t{ last[o] } * outs[o];
            }
            mix[i] = static_cast<int32_t>(sum >> 16);
        }
    }

    int key = 60;
    int velocity = 100;
    bool playing = false;
    bool ending = false;

    std::array<Operator, kOps> ops; // the first is operator 6
    std::array<int32_t, kOps> fmLevel{};
    PitchEnvelope pitch;
    Lfo lfo;
    int algorithm = 0;
    int feedbackShift = 16;
    int32_t feedback[2] = {};
    int32_t pitchDepth = 0;
    int32_t pitchSens = 0;
    int32_t ampDepth = 0;

    std::array<Route, kOps * kOps> routes{};
    int routeCount = 0;
    int32_t last[kOps] = {};
    int32_t outs[kOps] = {};
};

} // namespace dx7
