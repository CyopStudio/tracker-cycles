// Makes engines/piano_samples.bin from the samples of mda Piano, for piano_dsp.h.
//
//   g++ -O2 -w -include mdaPianoData.h -o pack pack_samples.cpp && ./pack piano_samples.bin
//
// mdaPianoData.h is in Piano/Source of https://github.com/hollance/mda-plugins-juce (MIT license).
//
// The samples are 1.17 MB and all plugins share 1.9 MB, so they are packed to about half: blocks of
// 16 samples in 17 bytes, which hold how far each sample is from what the two before it predict.
// The error is about 70 dB below the sound.
#include "../../engines/piano_dsp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

int main(int count, char** args)
{
    if (count != 2)
    {
        return 1;
    }
    std::vector<uint8_t> packed;
    double error = 0;
    double sound = 0;
    for (const auto& group : piano::kGroups)
    {
        const short* in = pianoData + group.source;
        const int length = group.length + 2; // two more, to interpolate and for the decoder
        std::vector<int> out(length);
        int a = 0, b = 0;
        if (group.offset != packed.size())
        {
            printf("root %d is at %zu\n", group.root, packed.size());
        }
        for (int at = 0; at < length; at += piano::kBlock)
        {
            const int n = std::min(piano::kBlock, length - at);
            double best = 1e30;
            uint8_t block[1 + piano::kBlock] = {};
            int bestA = 0, bestB = 0;
            for (int filter = 0; filter < 8; filter++)
            {
                for (int shift = 0; shift < 10; shift++)
                {
                    int x = a, y = b;
                    double wrong = 0;
                    uint8_t trial[1 + piano::kBlock] = { uint8_t(filter << 4 | shift) };
                    std::vector<int> result(n);
                    for (int i = 0; i < n; i++)
                    {
                        const int off = in[at + i] - piano::predict(filter, x, y);
                        const int code = std::clamp((off + ((1 << shift) >> 1)) >> shift, -128, 127);
                        trial[1 + i] = uint8_t(code);
                        const int next = piano::predict(filter, x, y) + code * (1 << shift);
                        wrong += double(next - in[at + i]) * (next - in[at + i]) + (std::abs(next) > 32767 ? 1e20 : 0);
                        y = x;
                        x = next;
                        result[i] = next;
                    }
                    if (wrong < best)
                    {
                        best = wrong;
                        std::copy_n(trial, sizeof(trial), block);
                        std::copy(result.begin(), result.end(), out.begin() + at);
                        bestA = x;
                        bestB = y;
                    }
                }
            }
            a = bestA;
            b = bestB;
            error += best;
            packed.insert(packed.end(), block, block + sizeof(block));
        }
        for (int i = 0; i < length; i++)
        {
            sound += double(in[i]) * in[i];
        }
        // Where the loop starts, the decoder goes on from these.
        const int start = group.length + 1 - group.loop;
        if (group.last != out[start - 1] || group.beforeLast != out[start - 2])
        {
            printf("root %d has %d, %d before its loop\n", group.root, out[start - 1], out[start - 2]);
        }
    }
    FILE* f = fopen(args[1], "wb");
    fwrite(packed.data(), 1, packed.size(), f);
    fclose(f);
    printf("%zu bytes, error %.1f dB below the sound\n", packed.size(), 10 * std::log10(sound / error));
}
