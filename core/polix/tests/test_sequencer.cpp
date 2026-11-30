// Host tests: scales, pitch pipeline, modulation mapping, clock and the full engine.
#include <cstdio>
#include <string>
#include <vector>

#include "../engine/polix_clock.h"
#include "../engine/polix_engine.h"
#include "../engine/polix_mod.h"
#include "../engine/polix_pitch.h"
#include "../engine/polix_scale.h"
#include "test_util.h"

using namespace polix;

namespace
{

constexpr int kMajor = 0;
constexpr int kChromatic = 27;

// ---------------------------------------------------------------- scales and pitch

void testScales()
{
    CHECK(kFactoryScales == 49, "49 factory scales (35 scales + 14 chords)");
    CHECK_EQ_STR(factoryScaleName(kChromatic), "Chromatic", "chromatic index");
    CHECK_EQ_STR(factoryScaleName(20), "Altered", "altered index");
    CHECK_EQ_STR(factoryScaleName(48), "Minor 11th", "last chord");

    ScaleRef cmaj{ factoryScaleMask(kMajor), 0 };
    CHECK(notesPerOctave(cmaj) == 7, "major has 7 notes");
    CHECK(quantizeUp(cmaj, 1) == 2, "quantize up C# -> D");
    CHECK(quantizeNearest(cmaj, 1.4f) == 2, "nearest 1.4 -> D");
    CHECK(quantizeNearest(cmaj, 0.4f) == 0, "nearest 0.4 -> C");
    CHECK(quantizeNearest(cmaj, 1.0f) == 2, "tie goes up");
    CHECK(stepDegrees(cmaj, 0, 1) == 2, "C +1 degree = D");
    CHECK(stepDegrees(cmaj, 0, 7) == 12, "C +7 degrees = C1");
    CHECK(stepDegrees(cmaj, 0, -1) == -1, "C -1 degree = B-1");
    CHECK(stepDegrees(cmaj, 4, 3) == 9, "E +3 = A");

    ScaleRef dmaj{ factoryScaleMask(kMajor), 2 };
    CHECK(inScale(dmaj, 1) && !inScale(dmaj, 0), "D major has C#, not C");

    // Slider: C major, 2 octaves = 14 steps, bottom C0.
    PitchSettings ps;
    ps.scale = cmaj;
    ps.bottomPitch = 0;
    ps.sliderOctaves = 2;
    PitchInput in;
    in.slider = 0;
    CHECK(stageBasePitch(in, ps) == 0, "slider bottom = C0");
    in.slider = kSliderMax;
    CHECK(stageBasePitch(in, ps) == 24, "slider top = C2 over 2 octaves");
    ps.sliderInverted = true;
    CHECK(stageBasePitch(in, ps) == 0, "inverted slider top = bottom note");
    ps.sliderInverted = false;
    ps.bottomPitch = 1; // C# is not in C major: the first in-scale note above (p.49)
    in.slider = 0;
    CHECK(stageBasePitch(in, ps) == 2, "bottom pitch quantized up");
    ps.bottomPitch = 0;

    // Override + accumulator + mods.
    in.pitchOverride = 4; // E0
    in.accumDegrees = 2;
    CHECK(stageBasePitch(in, ps) == 7, "override E + 2 degrees = G");
    PitchMods m;
    m.preSemis = 1.0f; // G + 1 st -> G# -> nearest in C major (tie up) = A
    CHECK(outputPitch(in, ps, m) == 9.0f, "pitch pre is re-quantized");
    m = PitchMods{};
    m.postSemis = 1;
    m.octave = 1;
    m.offsetSemis = 0.25f;
    ps.transpose = -2;
    CHECK(outputPitch(in, ps, m) == 7.0f - 2 + 12 + 1 + 0.25f, "transpose, octave, post, offset");

    // Slides (assumed curves).
    CHECK(slideSeconds(SlideType::Analog, 0, 7, 0.125f) == 0.0f, "slide amount 0 = jump");
    CHECK(slideSeconds(SlideType::Analog, 100, 4, 0.125f) == 1.0f, "analog: constant rate");
    CHECK(slideSeconds(SlideType::Tempo, 50, 12, 0.125f) == 0.25f, "tempo: half a beat at 50");
    CHECK(slideSeconds(SlideType::Acid, 100, 1, 0.125f) == slideSeconds(SlideType::Acid, 100, 12, 0.125f),
          "acid: constant time");
}

void testModMapping()
{
    CHECK(continuousOffset(Dest::PulseCount, 5.0f) == 7, "+5 V spans pulse count 1..8");
    CHECK(continuousOffset(Dest::PulseCount, -5.0f) == -7, "-5 V spans pulse count down");
    CHECK(continuousOffset(Dest::Probability, 2.5f) == 50, "2.5 V = +50 %");
    CHECK(continuousOffset(Dest::Swing, 5.0f) == 28, "swing 50..78");
    CHECK(continuousOffset(Dest::Mute, 5.0f) == 0, "gate destinations have no offset");
    CHECK(octaveSteps(0.9f) == 0 && octaveSteps(1.0f) == 1 && octaveSteps(-1.0f) == -1, "octave per whole volt");
    CHECK(rootShift(1.0f) == 12 && rootShift(3.0f) == 12 && rootShift(-2.0f) == -12, "root folds beyond an octave");
    CHECK(rootShift(7.0f / 12.0f) == 7, "root 1V/oct");
    CHECK(gateHigh(1.5f) && !gateHigh(1.4f), "gate threshold 1.5 V");
}

void testClock()
{
    TickClock c;
    CHECK(c.advance(1.0f, 120.0f) == 768, "120 BPM = 768 ticks per second");
    c.reset();
    uint32_t total = 0;
    for (int i = 0; i < 1000; i++)
        total += c.advance(128.0f / 44100.0f, 120.0f);
    CHECK(total == 2229, "1000 audio blocks at 120 BPM (2229.0 ticks)");
    CHECK(TickClock::midiClockTicks() * 6 == static_cast<uint32_t>(kTicksPerPulse), "6 MIDI clocks per pulse");
}

void testWalkerContinuity()
{
    Rng rng;
    OrderWalker w;
    w.configure(Order::Linear, Direction::Forward, 8, rng);
    w.next(rng);
    w.next(rng);
    const int at = w.next(rng); // stage 3
    w.reconfigure(Order::Linear, Direction::Reverse, 8, rng, at);
    std::vector<int> v;
    for (int i = 0; i < 4; i++)
        v.push_back(w.next(rng) + 1);
    CHECK_EQ_STR(join(v), "2 1 8 7", "direction flip walks back from the current stage");
}

// ---------------------------------------------------------------- engine

class RecSink : public EngineSink
{
  public:
    uint32_t tick = 0;
    std::vector<std::string> log;
    std::vector<int> notes;
    int globalResets = 0;

    void noteOn(int track, const NoteOut& n) override
    {
        std::string s = std::to_string(tick) + (track ? " T2" : "") + " on " + fmt(n.pitch);
        if (n.legato)
            s += " L";
        if (n.slideSeconds > 0.0f)
            s += " s" + std::to_string(static_cast<int>(n.slideSeconds * 1000.0f + 0.5f));
        log.push_back(s);
        notes.push_back(static_cast<int>(n.pitch));
    }
    void noteOff(int track) override { log.push_back(std::to_string(tick) + (track ? " T2" : "") + " off"); }
    void pitchChange(int track, float pitch, float) override
    {
        log.push_back(std::to_string(tick) + (track ? " T2" : "") + " pc " + fmt(pitch));
    }
    void trigger(Trig t, int) override
    {
        if (t == Trig::GlobalReset)
            globalResets++;
    }
    std::string str() const
    {
        std::string s;
        for (size_t i = 0; i < log.size(); i++)
            s += (i ? "|" : "") + log[i];
        return s;
    }

  private:
    static std::string fmt(float v)
    {
        char b[16];
        if (v == static_cast<float>(static_cast<int>(v)))
            std::snprintf(b, sizeof b, "%d", static_cast<int>(v));
        else
            std::snprintf(b, sizeof b, "%.2f", v);
        return b;
    }
};

struct Rig
{
    Preset preset;
    GlobalSettings settings;
    RecSink sink;
    Engine engine;

    Rig()
    {
        preset.scaleIndex = kChromatic;
        settings.bottomPitch = 0;
        for (TrackData& t : preset.track)
            t.sliderOctaves = 1;
        preset.track[1].muted = true;
        // chromatic, 1 octave: stage k plays semitone k (0, 1, 2 ...)
        setSemis({ 0, 7, 2, 3, 4, 5, 6, 7 });
    }
    void setSemis(std::vector<int> semis)
    {
        for (size_t s = 0; s < semis.size(); s++)
            preset.panel.slider[s] = static_cast<uint16_t>(semis[s] * kSliderMax / 12);
    }
    // Major scale, 1 octave: stage k plays degree d.
    void setDegrees(std::vector<int> degrees)
    {
        preset.scaleIndex = kMajor;
        for (size_t s = 0; s < degrees.size(); s++)
            preset.panel.slider[s] = static_cast<uint16_t>(degrees[s] * kSliderMax / 7);
    }
    void begin()
    {
        engine.init(&preset, &settings, &sink, 1);
        engine.start();
    }
    void run(int ticks)
    {
        for (int i = 0; i < ticks; i++)
        {
            engine.tick();
            sink.tick++;
        }
    }
    std::string stagesPerPulse(int pulses, int track = 0)
    {
        std::vector<int> v;
        for (int i = 0; i < pulses; i++)
        {
            run(kTicksPerPulse);
            v.push_back(engine.currentStage(track) + 1);
        }
        return join(v);
    }
};

// RecSink logs ticks after the engine tick; events of tick N are logged with tick N.
void testEngineBasics()
{
    {
        Rig r;
        r.preset.track[0].stages = 2;
        r.begin();
        r.run(384);
        CHECK_EQ_STR(r.sink.str(), "0 on 0|48 off|96 on 7|144 off|192 on 0|240 off|288 on 7|336 off", "basic gates");
    }
    {
        Rig r; // SWING 75 %: every second pulse 48 ticks late, its gate squeezed (p.79)
        r.preset.track[0].stages = 2;
        r.preset.track[0].swing = 75;
        r.begin();
        r.run(384);
        CHECK_EQ_STR(r.sink.str(), "0 on 0|72 off|144 on 7|168 off|192 on 0|264 off|336 on 7|360 off", "swing 75");
    }
    {
        Rig r; // HOLD ties into the next stage
        r.preset.track[0].stages = 2;
        r.preset.panel.gateType[0] = GateType::Hold;
        r.begin();
        r.run(384);
        CHECK_EQ_STR(r.sink.str(), "0 on 0|96 on 7 L|144 off|192 on 0|288 on 7 L|336 off", "hold ties");
    }
    {
        Rig r; // Acid: the slid stage holds, the slide happens at the next stage (p.80-81)
        r.preset.track[0].stages = 2;
        r.preset.track[0].stage[0].slide = true;
        r.preset.track[0].slideType = SlideType::Acid;
        r.preset.track[0].slideAmount = 100;
        r.begin();
        r.run(200);
        CHECK_EQ_STR(r.sink.str(), "0 on 0|96 on 7 L s500|144 off|192 on 0", "acid slide");
    }
    {
        Rig r; // Analog slide into the slid stage
        r.preset.track[0].stages = 2;
        r.preset.track[0].stage[1].slide = true;
        r.preset.track[0].slideAmount = 100;
        r.begin();
        r.run(200);
        CHECK_EQ_STR(r.sink.str(), "0 on 0|48 off|96 on 7 s1750|144 off|192 on 0", "analog slide");
    }
    {
        Rig r; // probability 0 on stage 1
        r.preset.track[0].stages = 2;
        r.preset.track[0].stage[0].probability = 0;
        r.begin();
        r.run(384);
        CHECK_EQ_STR(r.sink.str(), "96 on 7|144 off|288 on 7|336 off", "probability 0");
    }
    {
        Rig r; // REST stage, Rest Pitch = Update (p.36)
        r.preset.track[0].stages = 2;
        r.preset.panel.gateType[1] = GateType::Rest;
        r.preset.track[0].restPitchUpdate = true;
        r.begin();
        r.run(384);
        CHECK_EQ_STR(r.sink.str(), "0 on 0|48 off|96 pc 7|192 on 0|240 off|288 pc 7", "rest pitch update");
        Rig h;
        h.preset.track[0].stages = 2;
        h.preset.panel.gateType[1] = GateType::Rest;
        h.begin();
        h.run(384);
        CHECK_EQ_STR(h.sink.str(), "0 on 0|48 off|192 on 0|240 off", "rest pitch hold");
    }
    {
        Rig r; // ratchets 2, stretch off: two gates in the pulse
        r.preset.track[0].stages = 1;
        r.preset.track[0].stage[0].ratchets = 2;
        r.begin();
        r.run(96);
        CHECK_EQ_STR(r.sink.str(), "0 on 0|24 off|48 on 0|72 off", "ratchets in the engine");
    }
    {
        Rig r; // muted track: nothing
        r.preset.track[0].muted = true;
        r.begin();
        r.run(384);
        CHECK_EQ_STR(r.sink.str(), "", "muted track");
    }
    {
        Rig r; // a reset request lands on the next pulse
        r.begin();
        std::string a = r.stagesPerPulse(3);
        r.engine.requestReset(0x1, true);
        a += " / " + r.stagesPerPulse(3);
        CHECK_EQ_STR(a, "1 2 3 / 1 2 3", "reset on next pulse");
    }
    {
        Rig r; // Global Reset = Off ignores the global reset
        r.preset.track[0].globalReset = false;
        r.begin();
        std::string a = r.stagesPerPulse(3);
        r.engine.requestReset(0x1, true);
        a += " / " + r.stagesPerPulse(2);
        CHECK_EQ_STR(a, "1 2 3 / 4 5", "global reset off");
    }
    {
        Rig r; // Total Pulses = 3 (p.51)
        r.preset.totalPulses = 3;
        r.begin();
        CHECK_EQ_STR(r.stagesPerPulse(7), "1 2 3 1 2 3 1", "total pulses");
        CHECK(r.sink.globalResets == 2, "total pulses fires global resets");
    }
}

void testEngineAccumulator()
{
    {
        Rig r; // p.126 Stage mode in the engine: C D E F | D D E F | E D E F
        r.setDegrees({ 0, 1, 2, 3 });
        r.preset.track[0].stages = 4;
        r.preset.track[0].stage[0].accumAmount = 1;
        r.begin();
        r.run(12 * kTicksPerPulse);
        CHECK_EQ_STR(join(r.sink.notes), "0 2 4 5 2 2 4 5 4 2 4 5", "engine stage-mode accumulation");
    }
    {
        Rig r; // p.127 Track mode: C D E F | D E F G | E F G A
        r.setDegrees({ 0, 1, 2, 3 });
        r.preset.track[0].stages = 4;
        r.preset.track[0].stage[0].accumAmount = 1;
        r.preset.track[0].accumMode = AccumMode::Track;
        r.begin();
        r.run(12 * kTicksPerPulse);
        CHECK_EQ_STR(join(r.sink.notes), "0 2 4 5 2 4 5 7 4 5 7 9", "engine track-mode accumulation");
    }
    {
        Rig r; // Accum Reverse held high: the p.127 example mirrored (offset +1 plays as -1)
        r.setDegrees({ 0, 1, 2, 3 });
        r.preset.track[0].stages = 4;
        r.preset.track[0].transpose = 12;
        r.preset.track[0].stage[0].accumAmount = 1;
        r.preset.track[0].accumMode = AccumMode::Track;
        r.preset.aux[0] = { Dest::AccumReverse, 0x1, 100 };
        r.engine.setAuxInput(0, 5.0f);
        r.begin();
        r.run(12 * kTicksPerPulse);
        CHECK_EQ_STR(join(r.sink.notes), "12 14 16 17 11 12 14 16 9 11 12 14", "accum reverse mirrors the offset");
    }
    {
        Rig r; // Pulse trigger on a 2-pulse MULTI stage: every pulse moves (p.102)
        r.setDegrees({ 0 });
        r.preset.track[0].stages = 1;
        r.preset.panel.pulseCount[0] = 2;
        r.preset.track[0].stage[0].accumAmount = 1;
        r.preset.track[0].stage[0].accumTrigger = AccumTrigger::Pulse;
        r.begin();
        r.run(4 * kTicksPerPulse);
        CHECK_EQ_STR(join(r.sink.notes), "0 2 4 5", "accumulate per pulse");
    }
    {
        Rig r; // Ratchet trigger, 2 ratchets: every ratchet moves
        r.setDegrees({ 0 });
        r.preset.track[0].stages = 1;
        r.preset.track[0].stage[0].ratchets = 2;
        r.preset.track[0].stage[0].accumAmount = 1;
        r.preset.track[0].stage[0].accumTrigger = AccumTrigger::Ratchet;
        r.begin();
        r.run(2 * kTicksPerPulse);
        CHECK_EQ_STR(join(r.sink.notes), "0 2 4 5", "accumulate per ratchet");
    }
    {
        Rig r; // Accum Reset = Manual: a PULSES-length reset keeps accumulating
        r.setDegrees({ 0, 1 });
        r.preset.track[0].stages = 2;
        r.preset.track[0].pulses = 2;
        r.preset.track[0].stage[0].accumAmount = 1;
        r.preset.track[0].accumReset = AccumReset::Manual;
        r.begin();
        r.run(6 * kTicksPerPulse);
        CHECK_EQ_STR(join(r.sink.notes), "0 2 2 2 4 2", "accum reset manual");
        Rig a; // Auto: every PULSES-length reset restarts the accumulator
        a.setDegrees({ 0, 1 });
        a.preset.track[0].stages = 2;
        a.preset.track[0].pulses = 2;
        a.preset.track[0].stage[0].accumAmount = 1;
        a.begin();
        a.run(6 * kTicksPerPulse);
        CHECK_EQ_STR(join(a.sink.notes), "0 2 0 2 0 2", "accum reset auto");
    }
}

void testEngineModulation()
{
    {
        Rig r; // MOD lane 1 -> Direction (gate) on TRK 1: plays in reverse
        r.preset.lane[0].dest = Dest::Direction;
        r.preset.lane[0].assign = 0x1;
        r.preset.lane[0].stages = 1;
        r.preset.lane[0].gateMask = 0x1;
        r.begin();
        CHECK_EQ_STR(r.stagesPerPulse(3), "8 7 6", "mod lane direction gate");
    }
    {
        Rig r; // MOD lane continuous -> Pulse Count: +5 V = 8 pulses per stage
        r.preset.lane[1].dest = Dest::PulseCount;
        r.preset.lane[1].assign = 0x1;
        r.preset.lane[1].stages = 1;
        r.preset.lane[1].millivolts[0] = 5000;
        r.begin();
        CHECK_EQ_STR(r.stagesPerPulse(9), "1 1 1 1 1 1 1 1 2", "mod lane pulse count");
    }
    {
        Rig r; // MOD lane values and ramps (polled)
        r.preset.lane[2].stages = 2;
        r.preset.lane[2].millivolts[0] = 1000;
        r.preset.lane[2].millivolts[1] = 3000;
        r.preset.lane[2].rampMask = 0x2;
        r.begin();
        r.run(1);
        const float a = r.engine.laneVolts(2);
        r.run(96 + 47);
        const float b = r.engine.laneVolts(2); // halfway through the ramp from 1 V to 3 V
        CHECK(a == 1.0f && b > 1.95f && b < 2.05f, "mod lane step and ramp");
    }
    {
        Rig r; // AUX Pitch Post +1 V = +12 st, Pitch Pre on a major scale
        r.setDegrees({ 0 });
        r.preset.track[0].stages = 1;
        r.preset.aux[0] = { Dest::PitchPost, 0x1, 100 };
        r.engine.setAuxInput(0, 1.0f);
        r.begin();
        r.run(1);
        r.preset.aux[0].dest = Dest::None;
        CHECK_EQ_STR(join(r.sink.notes), "12", "aux pitch post");
    }
    {
        Rig r; // Skip Invert: only the skipped stage plays (and the track resets)
        r.preset.track[0].stage[1].skip = true;
        r.preset.aux[1] = { Dest::SkipInvert, 0x1, 100 };
        r.engine.setAuxInput(1, 5.0f);
        r.begin();
        CHECK_EQ_STR(r.stagesPerPulse(3), "2 2 2", "skip invert");
    }
    {
        Rig r; // Mute gate toggles the programmed mute
        r.preset.aux[2] = { Dest::Mute, 0x1, 100 };
        r.engine.setAuxInput(2, 5.0f);
        r.begin();
        r.run(384);
        CHECK_EQ_STR(r.sink.str(), "", "mute gate");
    }
    {
        Rig r; // CV lane with sRamp over a 2-pulse stage (polled)
        r.preset.track[0].stages = 2;
        r.preset.panel.pulseCount[1] = 2;
        r.preset.track[0].stage[0].cvMillivolts = 0;
        r.preset.track[0].stage[1].cvMillivolts = 4000;
        r.preset.track[0].stage[1].cvRamp = Ramp::SRamp;
        r.begin();
        r.run(96 + 97); // one pulse into the 2-pulse stage
        const float v = r.engine.trackCv(0);
        CHECK(v > 1.95f && v < 2.05f, "cv lane sRamp");
    }
}

} // namespace

void runSequencerTests()
{
    testScales();
    testModMapping();
    testClock();
    testWalkerContinuity();
    testEngineBasics();
    testEngineAccumulator();
    testEngineModulation();
}
