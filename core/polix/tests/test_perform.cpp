// Host tests: phase 6 performance features - Loopy (manual p.39-45) and the Stage Player.
#include <string>
#include <vector>

#include "../engine/polix_engine.h"
#include "../io/polix_midi_out.h"
#include "test_util.h"

using namespace polix;

namespace
{

class NoteLog : public MidiWriter
{
  public:
    std::string s;
    void noteOn(uint8_t, uint8_t note, uint8_t) override { s += (s.empty() ? "" : " ") + std::string("on") + std::to_string(note); }
    void noteOff(uint8_t, uint8_t note) override { s += (s.empty() ? "" : " ") + std::string("off") + std::to_string(note); }
    void controlChange(uint8_t, uint8_t, uint8_t) override {}
    void pitchBend(uint8_t, int) override {}
};

// Chromatic, sliders at C0, TRK 2 muted, 8 stages of 1 pulse each.
struct PRig
{
    Preset preset;
    GlobalSettings settings;
    NoteLog log;
    MidiOut out;
    Engine engine;

    PRig()
    {
        preset.scaleIndex = 27; // Chromatic
        settings.bottomPitch = 0;
        preset.track[0].sliderOctaves = 1;
        preset.track[1].muted = true;
        for (int s = 0; s < kStages; s++)
            preset.panel.slider[s] = static_cast<uint16_t>(s * kSliderMax / 12); // stage s = semitone s
        out.setWriter(&log);
    }
    void begin(bool run = true)
    {
        engine.init(&preset, &settings, &out, 1);
        if (run)
            engine.start();
    }
    // Stage (1-based) of TRK 1 after each of `n` pulses.
    std::string stages(int n)
    {
        std::vector<int> v;
        for (int i = 0; i < n; i++)
        {
            for (int k = 0; k < kTicksPerPulse; k++)
                engine.tick();
            v.push_back(engine.currentStage(0) + 1);
        }
        return join(v);
    }
};

void testLoopyManualExamples()
{
    {
        PRig r; // 1-finger, Auto: the held stage repeats
        r.begin();
        r.engine.setLoopy(0, 2, -1);
        CHECK_EQ_STR(r.stages(3), "3 3 3", "1-finger auto repeats the stage");
    }
    {
        PRig r; // 1-finger, LOOP PULSES 3 from stage 6
        r.preset.loopy.pulses = 3;
        r.begin();
        r.engine.setLoopy(0, 5, -1);
        CHECK_EQ_STR(r.stages(6), "6 7 8 6 7 8", "1-finger 3 pulses");
    }
    {
        PRig r; // 2-finger 1 & 4, Auto (p.42)
        r.begin();
        r.engine.setLoopy(0, 3, 0); // finger order doesn't matter
        CHECK_EQ_STR(r.stages(6), "1 2 3 4 1 2", "2-finger auto forward");
    }
    {
        PRig r; // ... Reverse
        r.preset.track[0].direction = Direction::Reverse;
        r.begin();
        r.engine.setLoopy(0, 0, 3);
        CHECK_EQ_STR(r.stages(5), "4 3 2 1 4", "2-finger auto reverse");
    }
    {
        PRig r; // LOOP PULSES 3 < span (p.43)
        r.preset.loopy.pulses = 3;
        r.begin();
        r.engine.setLoopy(0, 0, 3);
        CHECK_EQ_STR(r.stages(6), "1 2 3 1 2 3", "2-finger 3 pulses forward");
    }
    {
        PRig r;
        r.preset.loopy.pulses = 3;
        r.preset.track[0].direction = Direction::Reverse;
        r.begin();
        r.engine.setLoopy(0, 0, 3);
        CHECK_EQ_STR(r.stages(6), "4 3 2 4 3 2", "2-finger 3 pulses reverse");
    }
    {
        PRig r; // LOOP PULSES 5 > span (p.43)
        r.preset.loopy.pulses = 5;
        r.begin();
        r.engine.setLoopy(0, 0, 3);
        CHECK_EQ_STR(r.stages(10), "1 2 3 4 1 1 2 3 4 1", "2-finger 5 pulses forward");
    }
    {
        PRig r;
        r.preset.loopy.pulses = 5;
        r.preset.track[0].direction = Direction::Reverse;
        r.begin();
        r.engine.setLoopy(0, 0, 3);
        CHECK_EQ_STR(r.stages(10), "4 3 2 1 4 4 3 2 1 4", "2-finger 5 pulses reverse");
    }
}

void testLoopyBehaviour()
{
    {
        PRig r; // release: playback resumes where the sequence would have been
        r.begin();
        std::string s = r.stages(2);
        r.engine.setLoopy(0, 6, -1);
        s += " " + r.stages(3);
        r.engine.setLoopy(0, -1, -1);
        s += " " + r.stages(2);
        CHECK_EQ_STR(s, "1 2 7 7 7 6 7", "loopy resumes in the background position");
    }
    {
        PRig r; // skips are ignored inside the loop
        r.preset.track[0].stage[1].skip = true;
        r.begin();
        r.engine.setLoopy(0, 0, 2);
        CHECK_EQ_STR(r.stages(4), "1 2 3 1", "loopy ignores skips");
    }
    {
        PRig r; // pulse counts are honoured (Auto = every looped stage plays all its pulses)
        r.preset.panel.pulseCount[1] = 2;
        r.begin();
        r.engine.setLoopy(0, 0, 1);
        CHECK_EQ_STR(r.stages(6), "1 2 2 1 2 2", "loopy pulse counts");
    }
    {
        PRig r; // a new region starts on the next pulse
        r.begin();
        r.engine.setLoopy(0, 0, 1);
        std::string s = r.stages(3);
        r.engine.setLoopy(0, 4, 5);
        s += " " + r.stages(3);
        CHECK_EQ_STR(s, "1 2 1 5 6 5", "loopy region change");
    }
    {
        PRig r; // CLOCK DIV still applies
        r.preset.track[0].clockDiv = 2;
        r.begin();
        r.engine.setLoopy(0, 0, 1);
        CHECK_EQ_STR(r.stages(6), "1 1 2 2 1 1", "loopy at clock div 2");
    }
    {
        PRig r; // Loopy gate (AUX) loops from stage 1; Loopy Offset shifts it; Loopy Pulses adds pulses
        r.preset.aux[0] = { Dest::Loopy, 0x1, 100 };
        r.preset.aux[1] = { Dest::LoopyOffset, 0x1, 100 };
        r.preset.aux[2] = { Dest::LoopyPulses, 0x1, 100 };
        r.engine.setAuxInput(0, 5.0f);
        r.engine.setAuxInput(1, 5.0f * 2 / 7); // +2 stages
        r.engine.setAuxInput(2, 5.0f * 1 / 63); // Auto (1 pulse) + 1 = 2 pulses
        r.begin();
        CHECK_EQ_STR(r.stages(4), "3 4 3 4", "loopy gate with offset and pulses");
        CHECK(r.engine.loopyActive(0) && !r.engine.loopyActive(1), "loopy active on the assigned track");
    }
}

void testStagePlayer()
{
    PRig r;
    r.begin(false); // stopped
    r.engine.audition(0, 4, true);
    r.out.update(0.003f, r.engine, r.preset);
    r.engine.audition(0, 4, false);
    CHECK_EQ_STR(r.log.s, "on28 off28", "stage player plays stage 5 (E0 = note 28) while held");
    r.log.s.clear();
    r.preset.track[0].stage[2].pitchOverride = 12;
    r.engine.audition(0, 2, true);
    r.engine.audition(0, 1, false); // releasing another pad doesn't stop it
    CHECK_EQ_STR(r.log.s, "on36", "stage player honours the pitch override");
    r.engine.start();
    CHECK_EQ_STR(r.log.s, "on36 off36", "transport start ends the held note");
    r.log.s.clear();
    r.engine.audition(0, 0, true);
    CHECK_EQ_STR(r.log.s, "", "no stage player while running");
}

} // namespace

void runPerformTests()
{
    testLoopyManualExamples();
    testLoopyBehaviour();
    testStagePlayer();
}
