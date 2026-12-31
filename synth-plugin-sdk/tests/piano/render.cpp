// Plays one note on the CPiano engine's sound code on a PC, for compare.py.
//   render <piano_samples.bin> <seconds> <second of the note's end> <note> <velocity> [name=value ...]
// stdout: 32-bit float samples at 44.1 kHz, stereo.
#include "../../engines/piano_dsp.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

int main(int count, char** args)
{
    if (count < 6)
    {
        return 1;
    }
    std::vector<uint8_t> samples(1 << 20);
    FILE* f = fopen(args[1], "rb");
    samples.resize(f != nullptr ? fread(samples.data(), 1, samples.size(), f) : 0);
    if (samples.empty())
    {
        fprintf(stderr, "no samples\n");
        return 1;
    }
    piano::Voice voice(44100.0f, samples.data());
    auto& p = voice.params;
    const std::map<std::string, float*> names = {
        { "tune", &p.tune },         { "fine", &p.fine },
        { "velcurve", &p.dynamics }, { "volume", &p.volume },
        { "hard", &p.hardness },     { "velhard", &p.hardnessVelocity },
        { "muffle", &p.tone },     { "velmuff", &p.toneVelocity },
        { "decay", &p.decay },       { "release", &p.release },
        { "stereo", &p.width },      { "random", &p.random },
        { "stretch", &p.stretch },
    };
    for (int i = 6; i < count; i++)
    {
        const std::string arg = args[i];
        const size_t equals = arg.find('=');
        const auto it = names.find(arg.substr(0, equals));
        if (it == names.end() || equals == std::string::npos)
        {
            fprintf(stderr, "no parameter %s\n", args[i]);
            return 1;
        }
        *it->second = static_cast<float>(atof(args[i] + equals + 1));
    }
    constexpr int kFrames = 128;
    const int blocks = static_cast<int>(atof(args[2]) * 44100 / kFrames);
    const int end = static_cast<int>(atof(args[3]) * 44100 / kFrames);
    voice.noteOn(atoi(args[4]), static_cast<float>(atof(args[5])));
    for (int b = 0; b < blocks; b++)
    {
        if (b == end)
        {
            voice.noteOff();
        }
        float left[kFrames], right[kFrames], both[2 * kFrames];
        voice.render(left, right, kFrames);
        for (int i = 0; i < kFrames; i++)
        {
            both[2 * i] = left[i];
            both[2 * i + 1] = right[i];
        }
        fwrite(both, sizeof(both), 1, stdout);
    }
}
