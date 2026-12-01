// Host tests: phase 5 modulation matrix - CTRL knobs, AUX routing, OUT A/B over MIDI,
// MOD lane stage editing and the MOD / matrix parameter rows.
#include <string>
#include <vector>

#include "../edit/polix_modedit.h"
#include "../edit/polix_params.h"
#include "../engine/polix_engine.h"
#include "../io/polix_midi_out.h"
#include "test_util.h"

using namespace polix;

namespace
{

constexpr int kChromaticScale = 27;

class LogWriter : public MidiWriter
{
  public:
    std::vector<std::string> log;
    void noteOn(uint8_t ch, uint8_t note, uint8_t vel) override
    {
        log.push_back("on" + std::to_string(ch) + ":" + std::to_string(note) + ":" + std::to_string(vel));
    }
    void noteOff(uint8_t ch, uint8_t note) override
    {
        log.push_back("off" + std::to_string(ch) + ":" + std::to_string(note));
    }
    void controlChange(uint8_t ch, uint8_t cc, uint8_t v) override
    {
        log.push_back("cc" + std::to_string(ch) + ":" + std::to_string(cc) + "=" + std::to_string(v));
    }
    void pitchBend(uint8_t, int) override {}
    std::string take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); i++)
            s += (i ? " " : "") + log[i];
        log.clear();
        return s;
    }
    // Only messages on one channel.
    std::string takeCh(int ch)
    {
        std::string s;
        const std::string a = "on" + std::to_string(ch) + ":", b = "off" + std::to_string(ch) + ":",
                          c = "cc" + std::to_string(ch) + ":";
        for (const std::string& m : log)
            if (m.rfind(a, 0) == 0 || m.rfind(b, 0) == 0 || m.rfind(c, 0) == 0)
                s += (s.empty() ? "" : " ") + m;
        log.clear();
        return s;
    }
};

// Engine + MIDI mirror: chromatic, all sliders at C0 (MIDI note 24), TRK 2 muted.
struct MRig
{
    Preset preset;
    GlobalSettings settings;
    LogWriter w;
    MidiOut out;
    Engine engine;
    MidiOutSettings ms;

    MRig()
    {
        preset.scaleIndex = kChromaticScale;
        settings.bottomPitch = 0;
        preset.track[1].muted = true;
        out.setWriter(&w);
    }
    void begin()
    {
        out.setSettings(ms);
        engine.init(&preset, &settings, &out, 1);
        engine.start();
    }
    // One "audio block" = `ticks` engine ticks, then the MIDI update.
    void block(int ticks)
    {
        for (int i = 0; i < ticks; i++)
            engine.tick();
        out.update(0.003f, engine, preset);
    }
};

void testCtrl()
{
    CHECK(ctrlVolts(0) == -5.0f && ctrlVolts(kCtrlNoon) == 0.0f && ctrlVolts(127) == 5.0f, "ctrl volts");
    CHECK(ctrlZone(0) == -1 && ctrlZone(64) == 0 && ctrlZone(127) == 1, "ctrl zones");
    CHECK(ctrlKind(CtrlParam::GateLength) == CtrlKind::Unipolar && ctrlKind(CtrlParam::OctavePm) == CtrlKind::Bipolar,
          "ctrl kinds");

    Preset p;
    p.ctrl[0] = { CtrlParam::GateLength, 0x3, 127 };
    applyCtrl(p, 0);
    CHECK(p.track[0].gateLength == 100 && p.track[1].gateLength == 100, "unipolar ctrl sets the parameter (CW = max)");
    p.ctrl[1] = { CtrlParam::StagesLen, 0x2, 0 };
    applyCtrl(p, 1);
    CHECK(p.track[0].stages == 8 && p.track[1].stages == 1, "ctrl only on assigned tracks (CCW = min)");
    p.ctrl[1] = { CtrlParam::Swing, 0x1, kCtrlNoon };
    applyCtrl(p, 1);
    CHECK(p.track[0].swing == 64, "swing at noon is mid-range");
    p.ctrl[0] = { CtrlParam::AccumPolar, 0x1, 0 };
    applyCtrl(p, 0);
    CHECK(p.track[0].accum.polarity == AccumPolarity::Unipolar, "accum polar CCW = unipolar");
    p.ctrl[0].value = kCtrlNoon;
    applyCtrl(p, 0);
    CHECK(p.track[0].accum.polarity == AccumPolarity::Bipolar, "accum polar noon = bipolar");

    {
        MRig r; // Octave +- a little past +1 V: one octave up
        r.preset.track[0].stages = 1;
        r.preset.ctrl[0] = { CtrlParam::OctavePm, 0x1, 77 };
        r.begin();
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(1), "on1:36:127", "ctrl octave +1");
    }
    {
        MRig r; // Octave +- on TRK 2 only: TRK 1 unchanged
        r.preset.track[0].stages = 1;
        r.preset.ctrl[0] = { CtrlParam::OctavePm, 0x2, 127 };
        r.begin();
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(1), "on1:24:127", "ctrl assign respected");
    }
    {
        MRig r; // Direction +-: CCW plays reverse
        r.preset.ctrl[0] = { CtrlParam::DirectionPm, 0x1, 0 };
        r.begin();
        std::vector<int> st;
        for (int i = 0; i < 3; i++)
        {
            r.block(kTicksPerPulse);
            st.push_back(r.engine.currentStage(0) + 1);
        }
        CHECK_EQ_STR(join(st), "8 7 6", "ctrl direction CCW = reverse");
    }
}

void testAux()
{
    MRig r; // AUX amount -50 % of +2 V on Pitch Post = -12 st
    r.preset.track[0].stages = 1;
    r.preset.panel.slider[0] = kSliderMax; // top of a 1-octave slider = C1 (note 36)
    r.preset.track[0].sliderOctaves = 1;
    r.preset.aux[0] = { Dest::PitchPost, 0x1, -50 };
    r.engine.setAuxInput(0, 2.0f);
    r.begin();
    r.block(1);
    CHECK_EQ_STR(r.w.takeCh(1), "on1:24:127", "aux attenuverter -50 %");
}

void testOuts()
{
    {
        MRig r; // OUT A = New Stage (TRK 1) as note 60 on ch 5: a one-block trigger
        r.preset.track[0].stages = 2;
        r.preset.out[0] = { OutType::NewStage, 0 };
        r.ms.outChannel[0] = 5;
        r.ms.outNote[0] = 60;
        r.begin();
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(5), "on5:60:127", "new stage trigger on");
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(5), "off5:60", "trigger off after one block");
        r.block(kTicksPerPulse - 2);
        CHECK_EQ_STR(r.w.takeCh(5), "", "no trigger inside the stage");
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(5), "on5:60:127", "next stage trigger");
    }
    {
        MRig r; // OUT B = Ctrl 1 +- as CC 7 on ch 6; trigger types without a note use the CC
        r.preset.ctrl[0].value = 127;
        r.preset.out[1] = { OutType::Ctrl1Bi, 0 };
        r.ms.outChannel[1] = 6;
        r.ms.outCc[1] = 7;
        r.begin();
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(6), "cc6:7=127", "ctrl 1 +- full CW");
        r.preset.ctrl[0].value = kCtrlNoon;
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(6), "", "rate limited (10 ms)");
        r.block(1);
        r.block(1);
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(6), "cc6:7=64", "noon = 64");
    }
    {
        MRig r; // MOD Clock of lane 2 at /2, sent as CC
        r.preset.lane[1].clockDiv = 2;
        r.preset.out[0] = { OutType::ModClock, 1 };
        r.ms.outChannel[0] = 7;
        r.ms.outCc[0] = 20;
        r.begin();
        std::string s;
        for (int i = 0; i < 4; i++)
        {
            r.block(1);
            s += r.w.takeCh(7) + "|";
            r.block(kTicksPerPulse - 1);
            s += r.w.takeCh(7) + "|";
        }
        CHECK_EQ_STR(s, "cc7:20=127|cc7:20=0|||cc7:20=127|cc7:20=0|||", "mod clock /2");
    }
    {
        MRig r; // Run gate; Trk Out Swap moves track sources (Slider 0-5V of TRK 1 -> TRK 2)
        r.preset.out[0] = { OutType::Run, 0 };
        r.ms.outChannel[0] = 8;
        r.ms.outNote[0] = 50;
        r.begin();
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(8), "on8:50:127", "run gate high");
        r.out.allNotesOff();
        CHECK_EQ_STR(r.w.takeCh(8), "off8:50", "all notes off releases the gate");
    }
}

void testVelocityLane()
{
    MRig r; // stage 1 = 40, stage 2 = -- (track Velocity 75 -> 95), CTRL Velocity +- adds
    r.preset.track[0].stages = 2;
    r.preset.track[0].velocity = VelocitySource::Fixed75;
    r.preset.track[0].stage[0].velocity = 40;
    r.begin();
    r.block(1);
    CHECK_EQ_STR(r.w.takeCh(1), "on1:24:40", "stage velocity overrides the track");
    r.block(kTicksPerPulse);
    CHECK_EQ_STR(r.w.takeCh(1), "off1:24 on1:24:95", "-- falls back to the track velocity");
    r.preset.ctrl[0] = { CtrlParam::VelocityPm, 0x1, kCtrlNoon };
    r.preset.ctrl[0].value = 77;                             // +1.03 V = +21 %
    r.block(kTicksPerPulse);
    CHECK_EQ_STR(r.w.takeCh(1), "off1:24 on1:24:67", "velocity +- offsets the stage value (40/127 + 21 %)");
}

void testMxAndClk()
{
    {
        MRig r; // MX Transport A as notes 35-42 on ch 9
        r.ms.mxChannel = 9;
        r.begin();
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(9), "on9:35:127 on9:37:127 on9:38:127 on9:39:127 on9:41:127 on9:42:127",
                     "mx transport A pulse 0: run gate + /1 /2 /4 /8 /16");
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(9), "off9:37 off9:38 off9:39 off9:41 off9:42", "mx triggers last one block");
        r.block(95);
        CHECK_EQ_STR(r.w.takeCh(9), "on9:37:127", "pulse 1: /1 only");
        r.block(96);
        CHECK_EQ_STR(r.w.takeCh(9), "off9:37 on9:37:127 on9:38:127 on9:40:127", "pulse 2: /1 retriggers, /2, /4 offset 2");
        r.out.allNotesOff();
        CHECK_EQ_STR(r.w.takeCh(9), "off9:35 off9:37 off9:38 off9:40", "all notes off releases the MX gates");
    }
    {
        MRig r; // MX Stage Num on TRK 1
        r.ms.mxChannel = 9;
        r.ms.mxMode = MxMode::StageNum;
        r.begin();
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(9), "on9:35:127", "stage num: stage 1 high");
        r.block(kTicksPerPulse);
        CHECK_EQ_STR(r.w.takeCh(9), "off9:35 on9:36:127", "stage num follows the stage");
    }
    {
        MRig r; // MX Mod Gate as CC: lane 3 at +2.5 V -> CC 104 = 64
        r.ms.mxChannel = 11;
        r.ms.mxNotes = false;
        r.ms.mxMode = MxMode::ModGate;
        for (int s = 0; s < kStages; s++)
            r.preset.lane[2].millivolts[s] = 2500;
        r.begin();
        r.block(1);
        CHECK_EQ_STR(r.w.takeCh(11), "cc11:104=64", "mx mod gate value as the CC value");
    }
    {
        MRig r; // CLK OUT /3 offset 1 as CC 7 on ch 10
        r.ms.clkChannel = 10;
        r.ms.clkCc = 7;
        r.ms.clkDiv = 3;
        r.ms.clkOffset = 1;
        r.begin();
        std::string s;
        for (int i = 0; i < 6; i++)
        {
            r.block(kTicksPerPulse);
            s += r.w.takeCh(10) + "|";
        }
        CHECK_EQ_STR(s, "|cc10:7=127|cc10:7=0||cc10:7=127|cc10:7=0|", "clk out /3 offset 1");
    }
}

void testModEdit()
{
    Preset p;
    ModLaneData& l = p.lane[0];
    char b[16];
    l.dest = Dest::PitchPre;
    stepModStage(p, 0, 0, 3, false);
    modStageText(p, 0, 0, b, sizeof b);
    CHECK_EQ_STR(b, "+3st", "pitch pre in semitones");
    CHECK(l.millivolts[0] == 250, "3 st = 250 mV");
    stepModStage(p, 0, 0, 1, true);
    modStageText(p, 0, 0, b, sizeof b);
    CHECK_EQ_STR(b, "+15st", "coarse = an octave");

    l.dest = Dest::StagesLen;
    stepModStage(p, 0, 1, 2, false);
    modStageText(p, 0, 1, b, sizeof b);
    CHECK_EQ_STR(b, "+2", "stages len in steps");
    CHECK(continuousOffset(Dest::StagesLen, l.millivolts[1] / 1000.0f) == 2, "engine reads +2 back");

    l.dest = Dest::None;
    stepModStage(p, 0, 2, -15, false);
    modStageText(p, 0, 2, b, sizeof b);
    CHECK_EQ_STR(b, "-1.5V", "no destination: volts");
    stepModStage(p, 0, 2, -100, false);
    CHECK(l.millivolts[2] == -5000, "clamped at -5 V");
    l.cvType = CvType::Unipolar;
    stepModStage(p, 0, 2, 1, false);
    CHECK(l.millivolts[2] == 0, "unipolar clamps at 0 V");
    CHECK(modStageLevel(p, 0, 0) == 1 && modStageLevel(p, 0, 3) == 0, "pad levels");
    toggleModRamp(p, 0, 3);
    CHECK(l.rampMask == 0x8, "ramp toggle");

    l.dest = Dest::Mute;
    tapModStage(p, 0, 4);
    modStageText(p, 0, 4, b, sizeof b);
    CHECK_EQ_STR(b, "On", "gate lane tap");
    CHECK(modStageLevel(p, 0, 4) == 3, "gate pad level");
    toggleModRamp(p, 0, 4);
    CHECK(l.rampMask == 0x8, "no ramp on gate lanes");
    clearModStage(p, 0, 4);
    CHECK(l.gateMask == 0, "clear");
}

int findRow(Page page, const char* group, const char* name)
{
    for (int i = 0; i < paramCount(page); i++)
        if (std::string(paramGroup(page, i)) == group && std::string(paramName(page, i)) == name)
            return i;
    return -1;
}

std::string text(const Preset& p, const GlobalSettings& g, Page page, int idx, int track = 0)
{
    char b[24] = {};
    paramText(p, g, page, track, idx, b, sizeof b);
    return b;
}

void testMatrixParams()
{
    Preset p;
    GlobalSettings g;
    const Page G = Page::Global, M = Page::Mod;

    CHECK(paramCount(M) == 10, "mod page rows");
    const int dest = findRow(M, "MOD", "Destination");
    paramStep(p, g, M, 3, dest, static_cast<int>(Dest::Swing), false);
    CHECK_EQ_STR(text(p, g, M, dest, 3), "Swing", "lane 4 destination");
    CHECK(p.lane[3].dest == Dest::Swing && p.lane[0].dest == Dest::None, "per lane");
    const int tracks = findRow(M, "MOD", "Tracks");
    paramStep(p, g, M, 3, tracks, 2, false);
    CHECK_EQ_STR(text(p, g, M, tracks, 3), "TRK 1+2", "lane tracks");
    CHECK_EQ_STR(text(p, g, M, findRow(M, "DIV", "Clock div"), 3), "/1", "lane clock div");
    paramStep(p, g, M, 3, findRow(M, "MOD", "Mute"), 1, false);
    CHECK(p.lane[3].muted, "lane mute");

    CHECK_EQ_STR(text(p, g, G, findRow(G, "CTRL 1", "Parameter")), "Gate Length", "ctrl 1 default");
    CHECK_EQ_STR(text(p, g, G, findRow(G, "CTRL 2", "Parameter")), "Slide Amount", "ctrl 2 default");
    const int knob = findRow(G, "CTRL 1", "Knob");
    paramStep(p, g, G, 0, knob, 63, false);
    CHECK(p.track[0].gateLength == 100 && p.track[1].gateLength == 100, "knob row applies the CTRL");

    const int auxAmt = findRow(G, "AUX Y", "Amount");
    paramStep(p, g, G, 0, auxAmt, -3, true);
    CHECK_EQ_STR(text(p, g, G, auxAmt), "+70%", "aux amount");

    const int outType = findRow(G, "OUT A", "Output"), outSrc = findRow(G, "OUT A", "Source");
    CHECK_EQ_STR(text(p, g, G, outType), "CV", "out A default");
    paramStep(p, g, G, 0, outSrc, 5, false);
    CHECK_EQ_STR(text(p, g, G, outSrc), "TRK 2", "track source clamps to 2 tracks");
    paramStep(p, g, G, 0, outType, static_cast<int>(OutType::Mod) - static_cast<int>(OutType::Cv), false);
    paramStep(p, g, G, 0, outSrc, 5, false);
    CHECK_EQ_STR(text(p, g, G, outSrc), "Lane 7", "lane source");
    paramStep(p, g, G, 0, outType, -10, false);
    CHECK_EQ_STR(text(p, g, G, outSrc), "--", "global output has no source");
    CHECK(p.out[0].source == 0, "source clamped when the type changes");
}

} // namespace

void runMatrixTests()
{
    testCtrl();
    testAux();
    testOuts();
    testVelocityLane();
    testMxAndClk();
    testModEdit();
    testMatrixParams();
}
