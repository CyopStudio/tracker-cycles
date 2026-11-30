// Host tests: MIDI mirror of the Metropolix outputs (core/polix/io).
#include <string>
#include <vector>

#include "../engine/polix_engine.h"
#include "../io/polix_midi_out.h"
#include "test_util.h"

using namespace polix;

namespace
{

class RecWriter : public MidiWriter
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
    void pitchBend(uint8_t ch, int v) override
    {
        log.push_back("pb" + std::to_string(ch) + ":" + std::to_string(v));
    }
    std::string take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); i++)
            s += (i ? " " : "") + log[i];
        log.clear();
        return s;
    }
};

NoteOut note(float pitch, float slide = 0.0f, bool legato = false)
{
    NoteOut n;
    n.pitch = pitch;
    n.velocity = 100;
    n.slideSeconds = slide;
    n.legato = legato;
    return n;
}

void testNotes()
{
    RecWriter w;
    MidiOut m;
    m.setWriter(&w);

    m.noteOn(0, note(0.0f));
    CHECK_EQ_STR(w.take(), "pb1:0 on1:24:100", "pitch 0 = 0 V note 24, bend centred first");
    m.noteOff(0);
    CHECK_EQ_STR(w.take(), "off1:24", "note off");

    m.noteOn(1, note(7.0f));
    CHECK_EQ_STR(w.take(), "pb2:0 on2:31:100", "track 2 on channel 2");
    m.noteOn(1, note(12.0f, 0.0f, true));
    CHECK_EQ_STR(w.take(), "on2:36:100 off2:31", "legato: new note on, then old note off");
    m.noteOn(1, note(12.0f, 0.0f, true));
    CHECK_EQ_STR(w.take(), "", "legato on the same note: gate stays, nothing sent");

    m.noteOn(0, note(3.25f));
    CHECK_EQ_STR(w.take(), "pb1:1024 on1:27:100", "pitch offset 0.25 st -> bend +1024 at range 2");
    m.noteOff(0);
    w.take();

    MidiOutSettings s;
    s.trackChannel[0] = 0;
    m.setSettings(s);
    w.take();
    m.noteOn(0, note(0.0f));
    CHECK_EQ_STR(w.take(), "", "channel off sends nothing");
}

void testBendSlide()
{
    RecWriter w;
    MidiOut m;
    m.setWriter(&w);
    Preset p;
    GlobalSettings g;
    Engine e;
    e.init(&p, &g, nullptr, 1); // only polled for CV here (sink unused)

    m.noteOn(0, note(0.0f));
    m.noteOff(0);
    w.take();
    // Slide up 2 st in 0.1 s: start bent down to the old pitch, glide back to centre.
    m.noteOn(0, note(2.0f, 0.1f));
    CHECK_EQ_STR(w.take(), "pb1:-8192 on1:26:100", "slide starts at the old pitch");
    for (int i = 0; i < 5; i++)
        m.update(0.01f, e, p);
    CHECK_EQ_STR(w.take(), "pb1:-7373 pb1:-6554 pb1:-5734 pb1:-4915 pb1:-4096", "glide in 10 ms steps");
    for (int i = 0; i < 6; i++)
        m.update(0.01f, e, p);
    const std::string rest = w.take();
    CHECK(rest.size() >= 5 && rest.substr(rest.size() - 5) == "pb1:0", "glide lands on centre");

    // Too wide for the bend range: jump.
    m.noteOff(0);
    w.take();
    m.noteOn(0, note(14.0f, 0.2f));
    CHECK_EQ_STR(w.take(), "on1:38:100", "slide wider than the bend range jumps");
}

void testCcs()
{
    CHECK(voltsToCc(0.0f, true) == 64 && voltsToCc(-5.0f, true) == 0 && voltsToCc(5.0f, true) == 127,
          "bipolar volts to CC");
    CHECK(voltsToCc(2.5f, false) == 64 && voltsToCc(-1.0f, false) == 0, "unipolar volts to CC");

    RecWriter w;
    MidiOut m;
    m.setWriter(&w);
    MidiOutSettings s;
    s.laneChannel[0] = 3;
    s.cvCc[0] = 30;
    m.setSettings(s);
    w.take();

    Preset p;
    p.lane[0].stages = 1;
    p.lane[0].millivolts[0] = 1000;
    p.track[0].stage[0].cvMillivolts = -5000;
    GlobalSettings g;
    struct Null : EngineSink
    {
        void noteOn(int, const NoteOut&) override {}
        void noteOff(int) override {}
        void pitchChange(int, float, float) override {}
        void trigger(Trig, int) override {}
    } sink;
    Engine e;
    e.init(&p, &g, &sink, 1);
    e.start();
    e.tick();
    m.update(0.02f, e, p);
    CHECK_EQ_STR(w.take(), "cc1:30=0 cc3:20=76", "CV lane and MOD lane CCs");
    m.update(0.02f, e, p);
    CHECK_EQ_STR(w.take(), "", "CCs only on change");
}

} // namespace

void runMidiOutTests()
{
    testNotes();
    testBendSlide();
    testCcs();
}
