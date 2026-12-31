// Runs the TB303 part on a PC: make -C core/tb303/tests [PATCHES=<folder with TB303 .patch files>]
#include "../tb303_part.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace tb303;

static int failed = 0;
#define CHECK(what)                                                                                \
    do                                                                                             \
    {                                                                                              \
        if (!(what))                                                                               \
        {                                                                                          \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #what);                                      \
            failed++;                                                                              \
        }                                                                                          \
    } while (0)

static constexpr float kRate = 44117.647f;

static float loudness(Part& part, int blocks)
{
    float sum = 0.0f;
    float buffer[128];
    for (int b = 0; b < blocks; b++)
    {
        part.render(buffer, 128);
        for (float x : buffer)
        {
            CHECK(std::isfinite(x) && std::fabs(x) < 4.0f);
            sum += x * x;
        }
    }
    return std::sqrt(sum / (128.0f * blocks));
}

// The pitch in Hz, from the rising zero crossings of a second.
static float pitch(Part& part)
{
    int crossings = 0;
    float last = 0.0f;
    float buffer[128];
    for (int b = 0; b < 344; b++)
    {
        part.render(buffer, 128);
        for (float x : buffer)
        {
            crossings += last < 0.0f && x >= 0.0f;
            last = x;
        }
    }
    return static_cast<float>(crossings) * kRate / (344.0f * 128.0f);
}

static void dull(Part& part) // a plain tone, so that crossings are cycles
{
    part.setParam(kCutoff, 300.0f);
    part.setParam(kResonance, 0.0f);
    part.setParam(kEnvMod, 0.0f);
    part.setParam(kAccent, 0.0f);
    part.setParam(kDrift, 0.0f);
    part.setParam(kQuirk, 0.0f);
    part.setParam(kSlideTime, 0.01f);
}

static void testParams()
{
    char text[24];
    for (int id = 0; id < kParamCount; id++)
    {
        const ParamInfo& p = paramInfo(id);
        CHECK(std::fabs(fromKnob(id, toKnob(id, p.init)) - p.init) < (p.max - p.min) * 2e-4f);
        CHECK(std::fabs(fromKnob(id, -1.0f) - p.min) < 1e-4f);
        CHECK(std::fabs(fromKnob(id, 2.0f) - p.max) < (p.max - p.min) * 1e-4f);
        for (int other = 0; other < id; other++)
        {
            CHECK(paramInfo(other).cc != p.cc);
        }
        for (float v : { p.min, p.init, p.max })
        {
            formatParam(id, v, text, sizeof(text));
            CHECK(strlen(text) > 0 && strlen(text) < 12);
        }
    }
    formatParam(kAttack, 0.004f, text, sizeof(text));
    CHECK(!strcmp(text, "4.0 ms"));
    formatParam(kDecay, 0.9f, text, sizeof(text));
    CHECK(!strcmp(text, "0.90 s"));
    formatParam(kSquareBias, -0.05f, text, sizeof(text));
    CHECK(!strcmp(text, "-5 %"));
    formatParam(kStepOctave, -2.0f, text, sizeof(text));
    CHECK(!strcmp(text, "-2 oct"));
    CHECK(std::fabs(dbToAmplitude(-6.0f) - 0.501187f) < 1e-4f);
    CHECK(dbToAmplitude(-96.0f) == 0.0f);

    Part part(kRate);
    part.setParam(kCutoff, NAN);
    CHECK(part.param(kCutoff) == 20.0f);
    part.setParam(kUnit, 3.6f);
    CHECK(part.param(kUnit) == 4.0f);
    part.setParam(99, 1.0f);
}

static void testPatches(const char* folder)
{
    CHECK(kPresetCount == 11);
    uint8_t data[kPatchMaxSize];
    for (int i = 0; i < kPresetCount; i++)
    {
        Patch patch;
        memcpy(patch.values, kPresets[i].values, sizeof(patch.values));
        const size_t size = writePatch(patch, data, sizeof(data));
        CHECK(size > 400);
        Patch back;
        CHECK(readPatch(data, size, back));
        CHECK(!memcmp(back.values, patch.values, sizeof(patch.values)));
        if (folder)
        {
            std::ifstream file(std::string(folder) + "/" + kPresets[i].name + ".patch", std::ios::binary);
            const std::vector<char> theirs((std::istreambuf_iterator<char>(file)), {});
            CHECK(theirs.size() == size && !memcmp(theirs.data(), data, size));
        }
    }
    if (folder)
    {
        printf("the same files as in %s\n", folder);
    }

    Patch patch;
    memcpy(patch.values, kPresets[0].values, sizeof(patch.values));
    patch.typeId = 300;
    const size_t size = writePatch(patch, data, sizeof(data));
    Patch back;
    CHECK(readPatch(data, size, back) && back.typeId == 300);
    CHECK(writePatch(patch, data, 100) == 0);
    // Cut off or damaged anywhere: refused or read, but never out of range.
    writePatch(patch, data, sizeof(data));
    for (size_t n = 0; n < size; n++)
    {
        Patch part;
        if (readPatch(data, n, part))
        {
            CHECK(!memcmp(part.values, patch.values, sizeof(part.values)) || n >= 7 * kOldParamCount);
        }
        std::vector<uint8_t> bad(data, data + size);
        bad[n] ^= 0x55;
        Patch from;
        if (readPatch(bad.data(), size, from))
        {
            for (int id = 0; id < kParamCount; id++)
            {
                CHECK(from.values[id] >= paramInfo(id).min && from.values[id] <= paramInfo(id).max);
            }
        }
    }
    CHECK(!readPatch(nullptr, 0, back));
}

static void testNotes()
{
    Part part(kRate);
    dull(part);
    CHECK(!part.active());
    part.noteOn(57, 100); // 220 Hz
    CHECK(std::fabs(pitch(part) - 220.0f) < 2.0f);
    part.noteOn(69, 100); // slides up
    loudness(part, 40);
    CHECK(std::fabs(pitch(part) - 440.0f) < 2.0f);
    part.noteOff(69); // and back to the one still held
    loudness(part, 40);
    CHECK(std::fabs(pitch(part) - 220.0f) < 2.0f);
    part.pitchBend(8191);
    CHECK(std::fabs(pitch(part) - 246.9f) < 2.0f);
    part.pitchBend(0);
    part.noteOff(57);
    loudness(part, 7); // a note ends in 16 ms
    CHECK(loudness(part, 4) == 0.0f);

    // Releasing a lower one in a stack changes nothing; more notes than fit don't hang.
    for (int n = 40; n < 60; n++)
    {
        part.noteOn(static_cast<uint8_t>(n), 100);
    }
    for (int n = 40; n < 60; n++)
    {
        CHECK(loudness(part, 1) > 0.0f);
        part.noteOff(static_cast<uint8_t>(n));
    }
    loudness(part, 7);
    CHECK(loudness(part, 2) == 0.0f);
    part.noteOn(50, 100);
    part.noteOn(52, 100);
    part.controlChange(123, 0);
    loudness(part, 7);
    CHECK(loudness(part, 2) == 0.0f);
    part.noteOn(50, 100);
    part.noteOn(50, 0); // a note off
    loudness(part, 7);
    CHECK(loudness(part, 2) == 0.0f);
}

static void testAccent()
{
    const auto play = [](uint8_t velocity, int macroCc, uint8_t value)
    {
        Part part(kRate);
        part.setParam(kDrift, 0.0f);
        part.noteOn(45, velocity);
        if (macroCc)
        {
            part.controlChange(static_cast<uint8_t>(macroCc), value); // just after, as the Tracker does
        }
        const float level = loudness(part, 12);
        return level;
    };
    const float plain = play(100, 0, 0);
    CHECK(play(101, 0, 0) > plain * 1.05f);
    CHECK(play(100, kMacroCc + 4, 127) == play(127, 0, 0));
    CHECK(play(100, kMacroCc + 4, 63) == plain);
    CHECK(play(100, kMacroCc + 0, 63) == plain && play(100, kMacroCc + 0, 64) == plain);
    CHECK(play(100, kMacroCc + 0, 127) != plain);
}

static void testMacros()
{
    Part part(kRate);
    dull(part);
    const struct { uint8_t value; float hz; } octaves[] = {
        { 0, 55.0f }, { 32, 110.0f }, { 63, 220.0f }, { 64, 220.0f }, { 96, 440.0f }, { 127, 880.0f }
    };
    for (const auto& o : octaves)
    {
        part.controlChange(kMacroCc + 5, o.value);
        part.noteOn(57, 100);
        loudness(part, 20);
        CHECK(std::fabs(pitch(part) - o.hz) < 2.0f);
        part.noteOff(57);
        loudness(part, 200);
    }
    // A macro doesn't change what is saved.
    CHECK(part.param(kStepOctave) == 0.0f);
    part.controlChange(74, 127);
    CHECK(std::fabs(part.param(kCutoff) - 10000.0f) < 5.0f);
    part.controlChange(20, 127);
    CHECK(part.param(kWave) == 1.0f);
}

// A slide after a gap, from a sequencer: the old note and the new one at the same time.
void testSlideFromReleased()
{
    Part part(kRate);
    part.setParam(kSlideTime, 0.3f);
    part.noteOn(45, 90);
    loudness(part, 100);
    part.noteOff(45);
    loudness(part, 200);
    part.noteOn(45, 90);
    part.noteOn(57, 90);
    part.noteOff(45);
    const float early = pitch(part);
    loudness(part, 1500);
    const float late = pitch(part);
    CHECK(early < 212.0f);
    CHECK(std::fabs(late - 220.0f) < 2.0f);
    part.noteOff(57);
    loudness(part, 300);
    CHECK(loudness(part, 100) < 0.001f);
}

// A step with slide, accent and octave, then one without: the effects are taken off just after its
// note starts, and it has to sound like a plain note.
void testStepEffectsEnd()
{
    Part plain(kRate), after(kRate);
    for (Part* part : { &plain, &after })
    {
        dull(*part);
        part->noteOn(45, 90);
        if (part == &after)
        {
            part->controlChange(kMacroCc + 3, 127);
            part->controlChange(kMacroCc + 4, 127);
            part->controlChange(kMacroCc + 5, 127);
        }
        loudness(*part, 20);
        part->noteOff(45);
        loudness(*part, 700); // 2 s: also the charge of the accent is gone
        part->noteOn(57, 90);
        loudness(*part, 1);
        part->controlChange(kMacroCc + 3, 0);
        part->controlChange(kMacroCc + 4, 0);
        part->controlChange(kMacroCc + 5, 63);
    }
    const float loud[2] = { loudness(plain, 40), loudness(after, 40) };
    CHECK(std::fabs(loud[0] - loud[1]) < 0.02f * loud[0]);
    CHECK(std::fabs(pitch(after) - 220.0f) < 2.0f);
}

// A held note dies away. A slide goes on with that, also as a step effect, which comes just after its
// note, and a new note is loud again.
void testHeldNote()
{
    Part legato(kRate), effect(kRate);
    float slid[2];
    for (Part* part : { &legato, &effect })
    {
        dull(*part);
        part->noteOn(45, 90);
        loudness(*part, 4);
        const float held = loudness(*part, 40);
        loudness(*part, 645); // to 2 s
        if (part == &effect)
        {
            part->noteOff(45);
        }
        part->noteOn(57, 90);
        if (part == &effect)
        {
            part->controlChange(kMacroCc + 3, 127);
        }
        else
        {
            part->noteOff(45);
        }
        loudness(*part, 4);
        const float later = loudness(*part, 40);
        slid[part == &effect] = later;
        CHECK(later < held * 0.4f && later > held * 0.1f);
        part->controlChange(kMacroCc + 3, 0);
        part->noteOff(57);
        loudness(*part, 200);
        part->noteOn(45, 90);
        loudness(*part, 4);
        CHECK(std::fabs(loudness(*part, 40) / held - 1.0f) < 0.05f);
    }
    CHECK(std::fabs(slid[0] / slid[1] - 1.0f) < 0.05f);
}

// A note ends like on a TB-303: 8 ms as loud as before, then 8 ms down to nothing.
void testNoteEnd()
{
    Part part(kRate);
    dull(part);
    part.noteOn(69, 90); // 440 Hz: a few cycles in 6 ms
    loudness(part, 100);
    const float held = loudness(part, 2);
    part.noteOff(69);
    CHECK(std::fabs(loudness(part, 2) / held - 1.0f) < 0.15f); // to 5.8 ms
    loudness(part, 2);
    const float falling = loudness(part, 1); // 11.6 to 14.5 ms
    CHECK(falling > held * 0.1f && falling < held * 0.7f);
    loudness(part, 1);
    CHECK(loudness(part, 1) == 0.0f); // from 17.4 ms
}

// The slide effect's values: slides from 64 on, and a tie around 32 and around 96.
void testStepTies()
{
    for (int value : { 0, 15, 64, 79, 112, 127 })
    {
        CHECK(!stepTies(value));
    }
    for (int value : { 16, 32, 63, 80, 96, 111 })
    {
        CHECK(stepTies(value));
    }
}

int main(int argc, char** argv)
{
    testParams();
    testPatches(argc > 1 ? argv[1] : nullptr);
    testNotes();
    testAccent();
    testMacros();
    testSlideFromReleased();
    testStepEffectsEnd();
    testHeldNote();
    testNoteEnd();
    testStepTies();
    printf(failed ? "%d checks failed\n" : "all checks passed\n", failed);
    return failed != 0;
}
