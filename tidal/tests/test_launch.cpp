// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode, Launch (tidal/editor/editor_launch.cpp): the grid, the queue,
// snapshots, and the player's side (Scheduler::cancelSwitch / switchNow).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>
#include <vector>

#include "check.h"
#include "controls.h"
#include "editor.h"
#include "mapping.h"
#include "parse.h"
#include "perform.h"
#include "render.h"
#include "scheduler.h"

using namespace tc;

#define EXPECT(cond, ...)                          \
    do {                                           \
        if (cond) {                                \
            pass++;                                \
        } else {                                   \
            fail++;                                \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                   \
            printf("\n");                          \
        }                                          \
    } while (0)

namespace {

Program gSpare, gProg;
Checkpoint gCp;
uint8_t gUndo[64 * 1024];

// A project of three pages and a player whose clock the test moves (1 cycle a second)
struct LaunchOutput : EditorOutput {
    std::map<int, std::string> files;
    std::string calls;
    std::string loading;  // this sound isn't loaded yet
    double at = 0.5;
    bool follows = false, waits = false;  // an outside MIDI clock
    int cpsSent = 0;
    uint32_t late = 0;  // slots whose switch can't be changed any more
    void say(const std::string& s) { calls += s + ";"; }
    bool evaluate(const Program& p, int slot, Label& err) override {
        static char buf[4096];
        Renderer r(buf, sizeof buf);
        buf[0] = 0;
        r.block(p, slot);
        if (!loading.empty() && strstr(buf, loading.c_str())) return err = "still loading", false;
        say(buf);
        return true;
    }
    void silence(int s) override { say("silence " + std::to_string(s + 1)); }
    void hush() override { say("hush"); }
    void mute(int s, bool on) override { say((on ? "mute " : "unmute ") + std::to_string(s + 1)); }
    void unmuteAll() override {}
    void setCps(const Program&) override { cpsSent++; }
    bool tempoFollows() override { return follows; }
    bool waitsForStart() override { return waits; }
    bool save(const Program&, Label&) override { return true; }
    void relink(const Program&, int s) override { say("relink " + std::to_string(s + 1)); }
    uint32_t punch(uint32_t slots, const char* code, int32_t) override {
        for (int s = 0; s < kSlots; s++)
            if (slots >> s & 1) say("punch " + std::to_string(s + 1) + " " + code);
        return slots;
    }
    uint32_t requeue(uint32_t slots, Requeue how) override {
        if (how == Requeue::Done) return slots;
        slots &= ~late;
        for (int s = 0; s < kSlots; s++)
            if (slots >> s & 1) say((how == Requeue::Now ? "now " : "cancel ") + std::to_string(s + 1));
        return slots;
    }
    bool clock(int32_t& cycle, float& part, float& cps) override {
        cycle = (int32_t)at, part = (float)(at - cycle), cps = 1;
        return true;
    }
    bool pageFiles() const override { return true; }
    bool readFile(int id, const char*& t, int& len, Label& msg) override {
        msg = "";
        if (!files.count(id)) return false;
        t = files[id].c_str(), len = (int)files[id].size();
        return true;
    }
    bool writeFile(int id, const Program* p, const char* t, int len, Label&) override {
        static char buf[16384];
        if (p) {
            Renderer r(buf, sizeof buf);
            buf[0] = 0;
            len = r.file(*p, id == kLetsFile ? Renderer::FilePart::Lets : Renderer::FilePart::Code);
            t = buf;
        }
        files[id] = std::string(t, len);
        return true;
    }
    Sound sound(const char* n) override { return loading == n ? Sound::Loading : Sound::Ready; }
    Program* spareProgram() override { return &gSpare; }
};

struct Desk {
    LaunchOutput out;
    Editor ed{gProg, gCp, gUndo, (int)sizeof gUndo};
    Desk() {
        out.files[kPageListFile] = "verse\nchorus\nbreak\n";
        out.files[kLetsFile] = "let roll = s \"roll*8\"\n";
        out.files[0] = "d1 $ s \"kick*4\"\n\nd2 $ s \"snare\"\n\nd2 $ s \"clap\"\n\nd1 $ s \"kick2\"\n\nm1 $ n \"c e g\"\n";
        out.files[1] = "d1 $ s \"boom\"\n\njumpIn 3 4 $ s \"hat*8\"\n";
        out.files[2] = "d4 $ roll\n";
        ed.setOutput(&out);
        Label err;
        if (!ed.loadProject(err)) printf("load: %s\n", err.c_str());
    }
    void poll(double by = 0) { out.at += by, ed.pollHighlights(100 + out.at); }
    void press(Control c, bool shift = false) { tc::press(ed, c, shift), release(ed, c); }
    void open() { press(Control::Perform, true); }  // (Song alone is the launch menu here: a quick press is the device's)
    void tap(int row, int col, bool shift = false) { press(padCtl(row * kPadCols + col), shift); }
    std::string take() {
        std::string c = out.calls;
        out.calls.clear();
        return c;
    }
    std::string lights() const {
        std::string s;
        for (int i = 0; i < 48; i++) {
            Str<24> n;
            s += "_.lrqP"[(int)ed.launchCell(i, n)];
            if (i % 12 == 11) s += "|";
        }
        return s;
    }
    std::string name(int row, int col) const {
        Str<24> n;
        ed.launchCell(row * 12 + col, n);
        return n.c_str();
    }
};

// ---- the player's side -----------------------------------------------------
struct Notes : Voice {
    std::vector<std::pair<uint32_t, int>> on;  // block, note
    uint32_t b = 0;
    uint16_t noteOn(int, const Entry& e, uint32_t) override { return on.push_back({b, e.note}), 0; }
    void noteOff(int, uint8_t, uint8_t, uint8_t, uint16_t) override {}
    void allOff() override {}
};
struct NoteMap : Mapper {
    bool map(const Program&, int, const Event& e, float, float, Entry& out) override {
        out.kind = EntryKind::Note;
        for (int c = 0; c < e.nctl; c++)
            if (e.ctl[c].key == controlKey("n") || e.ctl[c].key == controlKey("note")) out.note = (uint8_t)e.ctl[c].f;
        return true;
    }
};
}  // namespace

void testLaunch(int& pass, int& fail) {
    const int f0 = fail;
    {
        Desk d;
        d.press(Control::Perform);
        EXPECT(d.ed.performOpen() && !d.ed.launchOpen(), "Moves");
        d.press(Control::Right);
        d.press(Control::Left);
        EXPECT(d.ed.performOpen() && !d.ed.launchOpen(), "Left / Right: still Moves");
        d.press(Control::Song);
        EXPECT(d.ed.launchOpen(), "Song: Launch");
        d.press(Control::Right);
        EXPECT(d.ed.launchOpen(), "Right: still Launch");
        d.press(Control::Rec);
        EXPECT(controlCommand(d.ed, Control::Screen1, false).slot == kSampleSlots + 1, "Rec: the m tracks");
        d.press(Control::Perform);
        EXPECT(controlCommand(d.ed, Control::Screen1, false).slot == 1, "Moves: the Screen keys are the d tracks");
        d.press(Control::Song), d.press(Control::Rec);
        d.press(Control::Perform);
        EXPECT(d.ed.performOpen() && !d.ed.launchOpen(), "Perform: Moves again");
        d.press(Control::Song), d.press(Control::Song);
        EXPECT(!d.ed.performOpen() && !d.ed.menuOpen(), "Song, Song: Launch, then the code");
        d.press(Control::Perform, true);
        EXPECT(d.ed.launchOpen(), "Shift+Perform");
        EXPECT(d.lights() == "rr______r...|rr______r...|r_r_____r...|___r____r...|", "%s", d.lights().c_str());
        EXPECT(d.name(0, 0) == "kick" && d.name(1, 0) == "kick2" && d.name(1, 1) == "clap" && d.name(2, 2) == "hat" && d.name(3, 3) == "roll",
               "names: %s %s", d.name(1, 0).c_str(), d.name(3, 3).c_str());
        EXPECT(d.name(0, 8) == "verse" && d.name(1, 8) == "verse 2" && d.name(2, 8) == "chorus", "%s", d.name(1, 8).c_str());

        d.take();
        d.tap(0, 0);
        std::string got = d.take();
        EXPECT(got == "jumpMod 1 1 $ s \"kick*4\";", "%s", got.c_str());
        EXPECT(d.lights().substr(0, 2) == "qr", "queued: %s", d.lights().c_str());
        EXPECT(d.lights()[8] == 'r', "its page: only one of its tracks");
        d.poll(0.4);
        EXPECT(d.lights()[0] == 'q', "still");
        d.poll(0.2);
        EXPECT(d.lights()[0] == 'P' && d.lights()[8] == 'r', "%s", d.lights().c_str());
        EXPECT(d.ed.slotState(0) == SlotState::Playing && d.ed.playingBlock(0), "the editor knows its block");
        EXPECT(d.take() == "relink 1;", "relinked");

        d.press(Control::Fx1);  // the next multiple of 4; the block's own jumpIn doesn't count
        d.out.at = 5.5, d.poll();
        d.tap(2, 2);
        got = d.take();
        EXPECT(got == "jumpMod 3 4 $ s \"hat*8\";", "%s", got.c_str());
        int queued;
        EXPECT(d.ed.launchWait(queued) == 3 && queued == 1, "in 3 bars");
        d.poll(2);
        EXPECT(d.lights()[26 + 2] == 'q', "%s", d.lights().c_str());
        d.press(Control::Song);  // it goes on with the screen closed
        d.poll(1);
        EXPECT(d.ed.playsElsewhere(2) && d.ed.slotState(2) == SlotState::Playing, "d3 plays from the other page");
        d.open();
        EXPECT(d.lights() == "Pr______r...|rr______r...|r_P_____r...|___r____r...|", "%s", d.lights().c_str());

        d.take();  // cancel; and too late to
        d.press(Control::Note);
        d.tap(1, 1), d.tap(2, 0), d.take();
        d.out.late = 1;
        d.press(Control::Delete);
        got = d.take();
        EXPECT(got == "cancel 2;" && d.lights()[14] == 'r' && d.lights()[26] == 'q', "%s %s", got.c_str(), d.lights().c_str());
        d.out.late = 0;
        d.press(Control::Play);  // now
        got = d.take();
        EXPECT(got == "now 1;" && d.lights()[26] == 'P' && d.lights()[0] == 'r', "%s %s", got.c_str(), d.lights().c_str());

        d.tap(2, 0, true);  // Shift: stop
        got = d.take();
        EXPECT(got == "jumpMod 1 1 silence;", "%s", got.c_str());
        d.poll(1);
        EXPECT(d.take() == "silence 1;" && d.lights()[26] == 'r' && d.ed.slotState(0) != SlotState::Playing, "stopped");
        d.tap(2, 0, true);
        EXPECT(d.take().empty(), "nothing plays there");

        // Config: Note is 3 bars, a page leaves the other tracks
        uint8_t keys[kPerfKeys];
        memcpy(keys, kPerfKeyDefault, sizeof keys);
        keys[0] = 2, keys[9] = 1;
        d.ed.setPerfKeys(keys);
        d.press(Control::Note);
        d.tap(0, 8);
        got = d.take();
        EXPECT(got == "jumpMod 1 3 $ s \"kick*4\";jumpMod 2 3 $ s \"snare\";jumpMod 9 3 $ n \"c e g\";", "%s", got.c_str());
        d.press(Control::Delete);
        d.take();
        d.ed.setPerfKeys(kPerfKeyDefault);

        // a page: its tracks start, the others stop; its second row: only those
        d.tap(0, 8);
        got = d.take();
        EXPECT(got == "jumpMod 3 1 silence;jumpMod 1 1 $ s \"kick*4\";jumpMod 2 1 $ s \"snare\";jumpMod 9 1 $ n \"c e g\";", "%s", got.c_str());
        d.poll(1);
        EXPECT(d.lights() == "PP______P...|rr______r...|r_r_____r...|___r____r...|", "%s", d.lights().c_str());
        d.take();
        d.tap(1, 8);
        got = d.take();
        EXPECT(got == "jumpMod 1 1 $ s \"kick2\";jumpMod 2 1 $ s \"clap\";", "%s", got.c_str());
        d.poll(1);
        EXPECT(d.lights().substr(0, 26) == "rr______r...|PP______P...|", "%s", d.lights().c_str());

        d.press(Control::Rec);  // m1-m8
        EXPECT(d.lights().substr(0, 26) == "P_______r...|________P...|", "%s", d.lights().c_str());
        EXPECT(d.name(0, 0) == "n \"c e g", "%s", d.name(0, 0).c_str());
        d.take();
        d.press(Control::Screen0);
        EXPECT(d.take() == "mute 9;" && d.ed.muted(8), "Screen 1 mutes m1");
        d.press(Control::Rec);

        // snapshots: blocks, mutes, moves
        d.press(Control::Perform);
        d.tap(3, 9), d.poll(0.2);
        got = d.take();
        EXPECT(d.ed.perfIn(0) && got.find("punch 1 ") == 0, "d1 in: %s", got.c_str());
        d.press(Control::Song);
        d.press(Control::Copy), d.tap(0, 9);
        EXPECT(d.lights()[9] == 'P', "saved: %s", d.lights().c_str());
        d.take();
        d.tap(3, 8), d.poll(1);  // the break
        got = d.take();
        EXPECT(d.lights()[42] == 'P' && d.lights()[9] == 'r', "%s %s", d.lights().c_str(), got.c_str());
        d.press(Control::Screen0), d.press(Control::Screen0, true), d.take();
        d.tap(0, 9);
        got = d.take();
        EXPECT(got.find("jumpMod 4 1 silence;") != std::string::npos && got.find("jumpMod 2 1 $ s \"clap\"") != std::string::npos, "%s", got.c_str());
        EXPECT(d.lights()[9] == 'q', "queued");
        d.poll(1), d.poll(0.1);
        got = d.take();
        EXPECT(got.find("unmute 1;") != std::string::npos && got.find("mute 9;") != std::string::npos && got.find("punch 1 ") != std::string::npos, "%s", got.c_str());
        EXPECT(d.lights().substr(0, 26) == "rr______rP..|PP______P...|", "%s", d.lights().c_str());
        d.tap(0, 10);
        EXPECT(d.take().empty(), "an empty one does nothing");

        // the page changes while something is queued; evaluating takes the slot over
        d.press(Control::Fx2);
        d.tap(2, 2);
        d.press(Control::Song);
        d.ed.gotoPage(1);
        d.poll(8);
        EXPECT(d.ed.playingBlock(2), "d3's block is on the page now shown");
        d.open(), d.tap(2, 0), d.press(Control::Song);
        d.ed.gotoSlot(0), d.ed.act(Action::Evaluate);
        d.ed.launchWait(queued);
        EXPECT(!queued, "evaluated: nothing queued for it");

        d.open();
        d.out.loading = "boom";
        EXPECT(d.lights()[26] == 'P' || d.lights()[26] == 'l', "%s", d.lights().c_str());
    }
    {  // a pad whose sounds aren't loaded: what plays goes on, the switch comes after them
        Desk d;
        d.open();
        d.tap(0, 0), d.poll(1);
        int row = 0;
        while (row < 4 && d.name(row, 0) != "boom") row++;
        EXPECT(row < 4, "boom's row");
        const int pad = row * 13;  // in lights()
        d.take();
        d.out.loading = "boom";
        d.tap(row, 0);
        EXPECT(d.lights()[pad] == 'q', "%s", d.lights().c_str());
        EXPECT(d.ed.launchWanted(0) && !strcmp(d.ed.launchWanted(0), "boom") && !d.ed.launchWanted(1), "the sound asked for");
        for (int i = 0; i < 5; i++) d.poll(1);
        EXPECT(d.take().empty() && d.lights()[pad] == 'q', "nothing yet");
        d.press(Control::Play);
        EXPECT(d.take().empty() && d.lights()[pad] == 'q', "now: still loading");
        d.out.loading = "";
        d.poll();
        EXPECT(d.take().find("boom") != std::string::npos && !d.ed.launchWanted(0), "queued when it is loaded");
        EXPECT(d.lights()[pad] == 'q', "%s", d.lights().c_str());
        d.poll(1);
        EXPECT(d.lights()[pad] == 'P', "the next bar: %s", d.lights().c_str());
        d.tap(0, 0), d.poll(1);  // Delete: not at all
        d.out.loading = "boom";
        d.tap(row, 0);
        d.press(Control::Delete);
        d.out.loading = "", d.take(), d.poll(1), d.poll(1);
        EXPECT(d.take().empty() && d.lights()[0] == 'P' && !d.ed.launchWanted(0), "cancelled: %s", d.lights().c_str());
        d.out.loading = "boom";  // another pad for the track takes its place, one of another track doesn't
        d.tap(row, 0), d.tap(0, 1);
        EXPECT(d.lights()[pad] == 'q' && d.ed.launchWanted(0), "%s", d.lights().c_str());
        d.tap(0, 0);
        EXPECT(d.lights()[pad] != 'q' && !d.ed.launchWanted(0), "%s", d.lights().c_str());
    }
    {  // more rows than pads
        Desk d;
        std::string list;
        for (int i = 0; i < 9; i++) list += "p" + std::to_string(i) + "\n", d.out.files[i] = "d1 $ s \"a" + std::to_string(i) + "\"\n";
        d.out.files[kPageListFile] = list;
        Label err;
        d.ed.loadProject(err);
        d.open();
        EXPECT(d.ed.launchPages() == 0xF, "the first four pages are to be loaded");
        d.press(Control::JogUp);
        EXPECT(d.name(0, 0) == "a1", "%s", d.name(0, 0).c_str());
        EXPECT(d.ed.launchPages() == 0x1E, "one further");
        d.press(Control::JogUp, true), d.press(Control::JogUp, true);
        EXPECT(d.name(3, 0) == "a8", "the end: %s", d.name(3, 0).c_str());
        d.press(Control::Down);
        EXPECT(d.name(3, 0) == "a8", "no further");
        d.press(Control::JogDown, true), d.press(Control::JogDown, true), d.press(Control::Up);
        EXPECT(d.name(0, 0) == "a0", "%s", d.name(0, 0).c_str());
    }
    {  // the player: a queued switch that is cancelled leaves the notes as they were; now is at once
        static Program live, edit;
        static Event buf[512];
        static Entry store[Scheduler::kStorageEntries];
        static NoteMap map;
        for (int how = 0; how < 3; how++) {
            static Scheduler s;
            live.clear();
            s.init(&live, buf, 512, &map, store);
            s.setSampleRate(44100, 1);
            s.setCps(Q{1, 2});
            s.setLookahead(11025);
            Notes v;
            auto play = [&](const char* code) {
                Error e;
                edit.clear();
                return parseFile(edit, code, (int)strlen(code), e) && checkProgram(edit, e) && s.evaluate(edit, 8, e);
            };
            auto run = [&](int blocks) {
                for (int i = 0; i < blocks; i++) s.update(), v.b = s.block(), s.tick(v);
            };
            EXPECT(play("m1 $ n \"1*16\""), "evaluate");
            run(2000);
            const int nodes = live.liveNodes();
            EXPECT(play("jumpMod 9 8 $ n \"2*16\""), "queue");
            run(200);
            EXPECT(how == 0 || (how == 1 ? s.cancelSwitch(8) : s.switchNow(8, 1764)), "there is one");
            const uint32_t t = s.block();
            run(5000);
            uint32_t first = 0;
            int ones = 0, twos = 0;
            for (auto& n : v.on) {
                if (n.second == 2 && !first) first = n.first;
                (n.second == 2 ? twos : ones)++;
            }
            const double perCycle = 44100.0 * 2 / kBlockSamples;
            if (how == 0) EXPECT(fabs(first - (double)s.sampleAt(qint(8)) / kBlockSamples) < 2, "on bar 8: %u", first);
            if (how == 1) EXPECT(!twos && live.liveNodes() == nodes && !s.cancelSwitch(8), "no switch: %d, %d nodes", twos, live.liveNodes() - nodes);
            if (how == 2) EXPECT(first >= t && first - t < 14 + perCycle / 16, "now: %u after", first - t);
            EXPECT(abs(ones + twos - (int)(7200 / perCycle * 16)) <= 17, "none lost or doubled: %d", ones + twos);
        }
    }
    {   // an outside MIDI clock (docs/tidal_midi_clock.md)
        Desk d;
        d.out.at = 20.5;
        d.open(), d.poll();
        d.press(Control::Fx2);  // in 8 bars
        d.tap(0, 0), d.poll();
        EXPECT(d.lights()[0] == 'q', "%s", d.lights().c_str());
        d.out.at = 0, d.poll();  // Start: from the first bar, what waited plays
        EXPECT(d.lights()[0] == 'P', "after Start: %s", d.lights().c_str());
        d.press(Control::Song);
        Desk e;  // the page's tempo: not while a clock sets it, then again
        e.out.files[0] = "setcps 0.5\n\nd1 $ s \"kick*4\"\n";
        Label err;
        EXPECT(e.ed.loadProject(err), "%s", err.c_str());
        e.out.follows = e.out.waits = true;
        e.press(Control::Play);
        EXPECT(e.out.cpsSent == 0 && !strcmp(e.ed.message().c_str(), "d1 waits for MIDI Start"), "%d %s", e.out.cpsSent, e.ed.message().c_str());
        e.out.follows = e.out.waits = false;
        e.press(Control::Play);
        EXPECT(e.out.cpsSent == 1 && !strcmp(e.ed.message().c_str(), "d1 evaluated"), "%d %s", e.out.cpsSent, e.ed.message().c_str());
        e.press(Control::Play);
        EXPECT(e.out.cpsSent == 1, "once");
    }
    printf("launch: %s\n", fail == f0 ? "ok" : "FAILED");
}
