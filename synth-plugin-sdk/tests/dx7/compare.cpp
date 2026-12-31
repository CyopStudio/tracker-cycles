// Plays the same notes on the CX7 engine and on Dexed's msfa, and prints how far apart they are.
//
//   git clone https://github.com/asb2m10/dexed
//   compare.sh dexed/source/msfa [bank.syx]
#include "../../engines/dx7_dsp.h"

#include "controllers.h"
#include "dx7note.h"
#include "exp2.h"
#include "freqlut.h"
#include "lfo.h"
#include "sin.h"
#undef N

#include <cstdio>
#include <random>

struct StandardTuning : TuningState
{
};

namespace
{
constexpr int kBlock = 64;

std::vector<float> reference(const uint8_t (&patch)[156], int key, int velocity, int blocks, int off)
{
    FmCore core;
    Controllers controllers{};
    controllers.core = &core;
    controllers.pitch_cc = 0x2000;
    controllers.mod.eg = 127;
    controllers.mod.amp = controllers.mod.pitch = 0;
    Lfo lfo{};
    lfo.reset(patch + 137);
    lfo.keydown();
    Dx7Note note(std::make_shared<StandardTuning>(), nullptr);
    note.init(patch, key + patch[144] - 24, velocity, 1, &controllers);
    note.oscSync();
    std::vector<float> out;
    for (int b = 0; b < blocks; b++)
    {
        if (b == off)
        {
            note.keyup();
        }
        AlignedBuf<int32_t, kBlock> buffer;
        std::fill_n(buffer.get(), kBlock, 0);
        const int32_t wave = lfo.getsample();
        note.compute(buffer.get(), wave, lfo.getdelay(), &controllers);
        for (int i = 0; i < kBlock; i++)
        {
            out.push_back(static_cast<float>(buffer.get()[i]) / (1 << 27));
        }
    }
    return out;
}

std::vector<float> engine(const uint8_t (&patch)[156], int key, int velocity, int blocks, int off)
{
    dx7::Voice voice;
    std::copy_n(patch, dx7::kVoiceSettings, voice.params.voice.begin());
    voice.noteOn(key, static_cast<float>(velocity));
    std::vector<float> out(blocks * kBlock);
    for (int b = 0; b < blocks; b++)
    {
        if (b == off)
        {
            voice.noteOff();
        }
        voice.render(&out[b * kBlock], kBlock);
    }
    return out;
}

void unpack(const uint8_t* bulk, uint8_t (&patch)[156])
{
    for (int op = 0; op < 6; op++)
    {
        const uint8_t* from = bulk + op * 17;
        uint8_t* to = patch + op * 21;
        std::copy_n(from, 11, to);
        const uint8_t rest[] = { uint8_t(from[11] & 3),      uint8_t(from[11] >> 2 & 3), uint8_t(from[12] & 7),
                                 uint8_t(from[13] & 3),      uint8_t(from[13] >> 2 & 7), from[14],
                                 uint8_t(from[15] & 1),      uint8_t(from[15] >> 1 & 31), from[16],
                                 uint8_t(from[12] >> 3 & 15) };
        std::copy_n(rest, 10, to + 11);
    }
    std::copy_n(bulk + 102, 8, patch + 126);
    const uint8_t rest[] = { uint8_t(bulk[110] & 31), uint8_t(bulk[111] & 7),       uint8_t(bulk[111] >> 3 & 1),
                             bulk[112],               bulk[113],                    bulk[114],
                             bulk[115],               uint8_t(bulk[116] & 1),       uint8_t(bulk[116] >> 1 & 7),
                             uint8_t(bulk[116] >> 4 & 7), bulk[117] };
    std::copy_n(rest, 11, patch + 134);
}
} // namespace

int main(int count, char** args)
{
    Sin::init();
    Exp2::init();
    Freqlut::init(44100);
    Lfo::init(44100);
    PitchEnv::init(44100);
    Env::init_sr(44100);

    std::vector<std::array<uint8_t, 156>> patches;
    if (count > 1)
    {
        FILE* f = fopen(args[1], "rb");
        uint8_t data[4104] = {};
        if (f == nullptr || fread(data, sizeof(data), 1, f) != 1)
        {
            fprintf(stderr, "not a bank of 32 voices\n");
            return 1;
        }
        for (int i = 0; i < 32; i++)
        {
            uint8_t patch[156] = {};
            unpack(data + 6 + i * 128, patch);
            patch[155] = 63;
            std::copy_n(patch, 156, patches.emplace_back().begin());
        }
    }
    std::mt19937 random(7);
    const auto upTo = [&](int n) { return static_cast<uint8_t>(random() % (n + 1)); };
    for (int p = 0; p < 640; p++)
    {
        auto& patch = patches.emplace_back();
        for (int op = 0; op < 6; op++)
        {
            uint8_t* s = &patch[op * 21];
            for (int i = 0; i < 4; i++)
            {
                s[i] = static_cast<uint8_t>(20 + upTo(79));
                s[4 + i] = upTo(3) == 0 ? 0 : static_cast<uint8_t>(40 + upTo(59));
            }
            s[7] = 0;
            const uint8_t most[] = { 99, 99, 99, 3, 3, 7, 3, 7 };
            for (int i = 0; i < 8; i++)
            {
                s[8 + i] = upTo(most[i]) / (i < 3 ? 2 : 1);
            }
            s[16] = static_cast<uint8_t>(60 + upTo(39));
            s[17] = upTo(9) == 0;
            s[18] = upTo(8);
            s[19] = upTo(2) == 0 ? upTo(99) : 0;
            s[20] = upTo(14);
        }
        for (int i = 0; i < 8; i++)
        {
            patch[126 + i] = i < 4 ? upTo(99) : p % 4 == 0 ? static_cast<uint8_t>(40 + upTo(20)) : 50;
        }
        const uint8_t rest[] = { uint8_t(p % 32), upTo(7), 1, upTo(99), upTo(60), upTo(40), upTo(99), 1,
                                 upTo(5), upTo(7), uint8_t(12 + upTo(24)), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 63 };
        std::copy_n(rest, 22, &patch[134]);
    }

    double worst = -200, sum = 0;
    int compared = 0, loops = 0;
    for (size_t p = 0; p < patches.size(); p++)
    {
        uint8_t patch[156];
        std::copy_n(patches[p].begin(), 156, patch);
        if ((patch[134] == 3 || patch[134] == 5) && patch[135] != 0)
        {
            loops++; // msfa doesn't have these loops
            continue;
        }
        const int key = 30 + static_cast<int>(p * 7 % 60);
        const int velocity = 40 + static_cast<int>(p * 13 % 88);
        const auto x = reference(patch, key, velocity, 1000, 600);
        const auto y = engine(patch, key, velocity, 1000, 600);
        double signal = 1e-12, error = 1e-14;
        for (size_t i = 0; i < 44100 / 4; i++) // the pitch may be a millionth off, which adds up
        {
            signal += x[i] * x[i];
            error += (x[i] - y[i]) * (x[i] - y[i]);
        }
        double levels[2] = {};
        for (size_t i = 0; i < x.size(); i++)
        {
            levels[0] += x[i] * x[i];
            levels[1] += y[i] * y[i];
        }
        const double db = 10 * std::log10(error / signal);
        const double level = 10 * std::log10((levels[1] + 1e-9) / (levels[0] + 1e-9));
        if (db > -40 || std::fabs(level) > 0.1)
        {
            printf("patch %zu, algorithm %d, wave %d: difference %.1f dB, level %+.2f dB\n", p, patch[134] + 1,
                   patch[142], db, level);
        }
        worst = std::max(worst, db);
        sum += db;
        compared++;
    }
    printf("%d patches: difference %.1f dB on average, %.1f at worst. %d with a loop of operators left out.\n",
           compared, sum / compared, worst, loops);
}
