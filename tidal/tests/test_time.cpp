// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode, Time (tidal/editor/editor_time.cpp): what the pads send to the
// player, that it plays what the row's line shows, hold and stay, and where
// the notes come from (Scheduler::notes).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

#include "check.h"
#include "controls.h"
#include "editor.h"
#include "engine.h"
#include "mapping.h"
#include "parse.h"
#include "perform.h"
#include "scheduler.h"
#include "typing.h"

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

// A player with a clock the test moves (1 cycle a second) that knows the notes
struct TimeOutput : EditorOutput {
    std::string calls, code[kSlots];
    double at = 0;
    uint32_t bits[kSlots] = {}, held = 0, refuse = 0;
    bool evaluate(const Program&, int, Label&) override { return true; }
    void silence(int) override {}
    void hush() override {}
    void mute(int slot, bool on) override { calls += (on ? "mute " : "unmute ") + std::to_string(slot + 1) + ";"; }
    void unmuteAll() override {}
    void setCps(const Program&) override {}
    bool save(const Program&, Label&) override { return true; }
    uint32_t punch(uint32_t slots, const char* c, int32_t) override {
        slots &= ~refuse;
        for (int s = 0; s < kSlots; s++)
            if (slots >> s & 1) calls += std::to_string(s + 1) + " " + c + ";", code[s] = c;
        return slots;
    }
    bool clock(int32_t& cycle, float& part, float& cps) override {
        cycle = (int32_t)at, part = (float)(at - cycle), cps = 1;
        return true;
    }
    uint32_t notes(int slot, uint32_t hold) override { return held = hold, bits[slot]; }
    std::string take() {
        std::string c = calls;
        calls.clear();
        return c;
    }
};

Program gProg, gTry;
Checkpoint gCp;
uint8_t gUndo[64 * 1024];

struct Desk {
    TimeOutput out;
    Editor ed{gProg, gCp, gUndo, (int)sizeof gUndo};
    Desk() {
        static const char kCode[] =
            "d1 $ s \"bd*4\"\n\nd2 $ s \"~ sd\" # gain 0.9\n\nd3 $ s \"hh*8\"\n\nd4 $ s \"cp\"\n\nd5 $ s \"bd\"\n\nm1 $ n \"c e g\"\n\nd7 $ s \"arpy\"\n";
        Label err;
        ed.setOutput(&out);
        ed.loadText(kCode, (int)strlen(kCode), err);
        for (int s : {kSampleSlots, 4, 3, 2, 1, 0}) press(slotPad(s), true), ed.act(Action::Evaluate);
        out.bits[0] = 0x01010101, out.bits[1] = 1u << 18, out.bits[2] = 0x11111111;
        out.at = 8;
        poll();
        press(Control::Perform), press(Control::Perform);
        poll();
    }
    void poll(double by = 0) { out.at += by, ed.pollHighlights(100 + out.at); }
    void press(Control c, bool shift = false) { tc::press(ed, c, shift); }
    void down(int row, int col, bool shift = false) { press(padCtl(row * kPerfCols + col - 1), shift); }
    void up(int row, int col) { release(ed, padCtl(row * kPerfCols + col - 1)); }
    std::string tap(int row, int col, bool shift = false) { return down(row, col, shift), up(row, col), out.take(); }
    bool lit(int row, int col) { return ed.timeLit(row * kPerfCols + col - 1); }
};

std::string fileOf(const Editor& ed) {
    static char buf[16384];
    ed.fileText(buf, sizeof buf);
    return buf;
}

// Which of the bar's 32 notes the code plays in the middle of step i (1/64s) of cycle c; -1: none, -2: an error
int noteAt(int slot, std::string code, int c, int i, std::string& why) {
    const size_t at = code.find("silence");
    std::string notes = "\"0";
    for (int k = 1; k < 32; k++) notes += " " + std::to_string(k);
    code = std::string(slot < kSampleSlots ? "d1 $ " : "m1 $ ") + (at == std::string::npos ? code : code.replace(at, 7, "(n " + notes + "\"" + (slot < kSampleSlots ? " # s \"bd\")" : ")")));
    slot = slot < kSampleSlots ? 0 : kSampleSlots;
    static std::string was;
    Error e;
    if (code != was) {
        gTry.clear();
        was = code;
        if (!parseFile(gTry, code.c_str(), (int)code.size(), e) || !checkProgram(gTry, e) || !trackerCheck(gTry, slot, e))
            return was.clear(), why = std::string(&e.msg[0]) + " in " + code, -2;
    }
    static Event ev[1024];
    const Q t{c * 128 + i * 2 + 1, 128};
    const int n = queryPattern(gTry, gTry.at(gTry.block[slot]).first, Arc{t, t + Q{1, 1024}}, ev, 1024, e);
    if (n < 0) return why = std::string(&e.msg[0]) + " in " + code, -2;
    if (n != 1) return why = std::to_string(n) + " notes in " + code, -1;
    for (int c = 0; c < ev[0].nctl; c++)
        if (ev[0].ctl[c].key == controlKey("n")) return (int)ev[0].ctl[c].f;
    return why = "no n", -1;
}

struct AnyMap : Mapper {
    bool map(const Program&, int, const Event&, float, float, Entry& out) override { return out.kind = EntryKind::Note, true; }
};
struct NoVoice : Voice {
    uint16_t noteOn(int, const Entry&, uint32_t) override { return 0; }
    void noteOff(int, uint8_t, uint8_t, uint8_t, uint16_t) override {}
    void allOff() override {}
};

}  // namespace

void testTime(int& pass, int& fail) {
    const int f0 = fail;
    {  // Perform: Moves, Time, Moves; the rows are the tracks that play
        Desk d;
        EXPECT(d.ed.timeOpen() && d.ed.performOpen(), "Perform twice: Time");
        EXPECT(d.ed.timeRow(0) == 0 && d.ed.timeRow(3) == 3, "d1-d4");
        d.press(Control::Down), d.press(Control::Down), d.press(Control::Down);
        EXPECT(d.ed.timeRow(0) == 2 && d.ed.timeRow(3) == kSampleSlots, "Down ends at the last four: %d %d", d.ed.timeRow(0), d.ed.timeRow(3));
        d.press(Control::Up);
        EXPECT(d.ed.timeRow(0) == 1, "Up");
        d.press(Control::Perform);
        EXPECT(d.ed.performOpen() && !d.ed.timeOpen() && !d.ed.launchOpen(), "back to Moves");
        d.press(Control::Song);
        release(d.ed, Control::Song);
        EXPECT(d.ed.launchOpen() || !d.ed.performOpen(), "Song isn't Time");
        d.press(Control::Perform), d.press(Control::Perform);
        EXPECT(d.ed.timeOpen(), "Time");
        d.press(Control::Perform, true);
        EXPECT(!d.ed.performOpen(), "Shift+Perform leaves");
    }
    {  // what each pad sends, and letting go
        Desk d;
        d.down(0, 3);
        EXPECT(d.out.take() == "1 (0.25 ~>) $ linger 0.125 $ (0.25 <~) $ silence;", "loop pad 3");
        EXPECT(d.lit(0, 3) && !d.lit(0, 4), "pad 3 lit");
        d.down(0, 6);
        EXPECT(d.out.take() == "1 (0.25 ~>) $ linger 0.5 $ (0.25 <~) $ silence;" && d.lit(0, 4), "pads 3 to 6");
        EXPECT(d.out.held == 1, "its notes are kept while it loops");
        d.up(0, 3);
        EXPECT(d.lit(0, 5), "one of the two let go: still on");
        EXPECT(d.out.take().empty(), "and as it was");
        d.up(0, 6);
        EXPECT(d.out.take() == "1 ;" && !d.lit(0, 3), "both let go: its own code");
        EXPECT(d.tap(0, 1) == "1 linger 0.125 $ silence;1 ;", "pad 1 turns nothing");
        d.press(Control::Instr);
        EXPECT(d.tap(2, 3) == "3 (0.25 ~>) $ linger 0.0625 $ (0.25 <~) $ silence;3 ;", "roll 1/16");
        EXPECT(d.tap(1, 5) == "2 (0.5625 ~>) $ linger 0.0625 $ (0.5625 <~) $ silence;2 ;", "a roll starts on the pad's note");
        d.press(Control::Fx1);
        EXPECT(d.tap(2, 1) == "3 linger 0.03125 $ silence;3 ;", "roll 1/32");
        d.press(Control::JogDown);
        EXPECT(d.tap(2, 1) == "3 linger 0.015625 $ silence;3 ;" && d.ed.timeRoll(2) == 1, "the wheel makes it shorter");
        uint8_t keys[kPerfKeys];  // other holds on the buttons (the Config menu)
        memcpy(keys, kPerfKeyDefault, sizeof keys);
        d.ed.setPerfKeys(keys);
        d.press(Control::Perform), d.press(Control::Perform);
        EXPECT(d.ed.timeOpen() && d.ed.timeRoll(2) == 1, "nothing set: the wheel's roll stays");
        keys[4] = 2, keys[7] = 0;  // Note: a roll of 1/4, FX2: the loop
        d.press(Control::Perform), d.press(Control::Perform);
        EXPECT(d.ed.timeOpen() && d.ed.timeRoll(0) == 16 && d.ed.timeRoll(2) == 1 && d.ed.timeRoll(3) == 0, "set: only those change");
        d.out.take();
        d.press(Control::Note);
        EXPECT(d.tap(2, 1) == "3 linger 0.25 $ silence;3 ;", "Note is a roll now");
        d.press(Control::Fx2);
        d.down(0, 3), d.down(0, 6);
        d.out.take();
        EXPECT(d.lit(0, 4), "FX2 loops from one pad to the other");
        d.up(0, 3), d.up(0, 6);
        d.ed.setPerfKeys(kPerfKeyDefault);
        d.press(Control::Perform), d.press(Control::Perform);
        d.out.take();
        d.press(Control::Fx2);
        d.out.at = 9.26;  // in eighth 3
        d.poll();
        d.out.take();
        EXPECT(d.tap(1, 6) == "2 (0.375 <~) $ silence;2 ;", "a jump ahead");
        EXPECT(d.tap(1, 1) == "2 (0.25 ~>) $ silence;2 ;", "and back");
        EXPECT(d.tap(1, 3).empty(), "to where it is: nothing");
        for (const auto& x : {std::pair<int, const char*>{9, "slow 2"}, {10, "fast 2"}, {12, "rev"}})
            EXPECT(d.tap(0, x.first) == std::string("1 ") + x.second + " $ silence;1 ;", "column %d", x.first);
        d.out.at = 10.8;
        d.poll();
        d.out.take();
        EXPECT(d.tap(0, 11) == "1 (0.75 ~>) $ linger 0.0625 $ (0.75 <~) $ silence;1 ;", "freeze: the last note");
    }
    {  // Shift: stays on; pressed again: off
        Desk d;
        d.tap(0, 2, true);
        EXPECT(d.lit(0, 2) && d.ed.timeOf(0).keep, "stays");
        EXPECT(d.tap(0, 12, true) == "1 rev $ (0.125 ~>) $ linger 0.125 $ (0.125 <~) $ silence;" && d.lit(0, 12), "with reverse");
        EXPECT(d.tap(0, 10, true).compare(0, 15, "1 rev $ fast 2 ") == 0, "and double");
        EXPECT(d.tap(0, 9, true).compare(0, 15, "1 rev $ slow 2 ") == 0 && !d.lit(0, 10), "half instead");
        d.tap(0, 9);
        EXPECT(!d.lit(0, 9) && d.lit(0, 12), "half off");
        d.press(Control::Perform, true);
        EXPECT(d.out.code[0].compare(0, 4, "rev ") == 0, "leaving keeps it: %s", d.out.code[0].c_str());
        d.press(Control::Perform), d.press(Control::Perform);
        EXPECT(d.lit(0, 2), "still there");
        d.tap(0, 2);
        EXPECT(d.out.code[0] == "rev $ silence", "the part off: %s", d.out.code[0].c_str());
        d.down(1, 4);
        d.press(Control::Perform, true);
        EXPECT(d.out.code[1].empty() && d.out.code[0] == "rev $ silence", "a held one ends with the page");
        d.press(Control::Perform), d.press(Control::Perform);
        d.press(Control::Play);
        EXPECT(d.out.code[0].empty() && !d.ed.timeOf(0).on(), "Play: all back in time");
        d.down(0, 3), d.press(Control::Down);
        EXPECT(d.ed.timeRow(0) == 1 && d.ed.timeOf(0).keep, "held, then scrolled away: stays");
        d.up(0, 3);
        EXPECT(d.ed.timeOf(0).on(), "its pad is another track's now");
        d.ed.act(Action::Evaluate);
    }
    {  // the player can't take it yet: again soon
        Desk d;
        d.out.refuse = 1;
        d.down(0, 1);
        EXPECT(d.out.take().empty(), "not yet");
        d.out.refuse = 0;
        d.poll(0.03);
        EXPECT(d.out.take() == "1 linger 0.125 $ silence;", "a moment later");
    }
    {  // with the moves, and in the code
        Desk d;
        d.press(Control::Perform);
        d.press(padCtl(0)), release(d.ed, padCtl(0));  // ply 2
        d.press(Control::Perform);
        d.out.take();
        EXPECT(d.tap(0, 12, true) == "1 rev $ ply 2 $ silence;", "around the moves");
        d.tap(1, 1, true);
        d.press(Control::Insert);
        const std::string code = fileOf(d.ed);
        EXPECT(code.find("d1 $ rev $ ply 2 $ s \"bd*4\"") != std::string::npos && code.find("d2 $ linger 0.125 $ s \"~ sd\" # gain 0.9") != std::string::npos,
               "Insert: %s", code.c_str());
        EXPECT(!d.ed.timeOf(0).on() && !d.ed.timeOf(1).on(), "they are in the code now");
    }
    {  // every pad and pair of functions plays what the line shows
        static const int kFx[] = {0, 9, 10, 12};
        for (int row : {0, 3})
            for (int when = 0; when < 5; when++)
                for (int fx : kFx)
                    for (int rev = 0; rev < 2; rev++)
                        for (int col = 1; col <= 8; col++) {
                            if ((fx == 12 || !fx) && rev) continue;
                            Desk d;
                            if (row) d.press(Control::Down), d.press(Control::Down);
                            d.out.at = 8.3;
                            d.poll();
                            if (when < 4) d.press((Control)((int)Control::Note + when));
                            if (fx) d.down(row, fx, true);
                            if (rev) d.down(row, 12, true);
                            d.down(row, when == 4 ? 11 : col);
                            const int s = d.ed.timeRow(row);
                            const std::string code = d.out.code[s];
                            int bad = 0;
                            std::string why;
                            for (int c = 8; c < 10; c++)
                                for (int i = 0; i < 64; i++) {
                                    d.out.at = c + (i + 0.5) / 64;
                                    d.poll();
                                    const int n = noteAt(s, code.empty() ? "silence" : code, c, i, why);
                                    if (n != d.ed.timeHead(row) && !bad++) why += " plays " + std::to_string(n) + ", the line is at " + std::to_string(d.ed.timeHead(row)) + " in " + code;
                                }
                            EXPECT(!bad, "when %d fx %d rev %d pad %d: %d of 128 wrong: %s", when, fx, rev, col, bad, why.c_str());
                        }
    }
    {  // from the computer keyboard
        Desk d;
        auto type = [&](char c, uint8_t mods = 0) { runTyped(d.ed, typedAction(d.ed, TypedKey{kTypingCcChar, (uint8_t)c, mods})); };
        auto nav = [&](int n) { runTyped(d.ed, typedAction(d.ed, TypedKey{kTypingCcNav, (uint8_t)n, 0})); };
        nav(kNavDown);
        EXPECT(d.ed.timeRow(0) == 1, "Down: the next track");
        nav(kNavUp);
        EXPECT(d.ed.timeRow(0) == 0, "Up");
        type('3');
        EXPECT(d.out.take() == "1 (0.25 ~>) $ linger 0.125 $ (0.25 <~) $ silence;" && d.lit(0, 3), "3: on");
        type('3');
        EXPECT(!d.lit(0, 3) && d.out.code[0].empty(), "again: off (a keyboard may tell no key ups)");
        type('3'), type('5');
        EXPECT(d.out.code[0] == "(0.25 ~>) $ linger 0.375 $ (0.25 <~) $ silence", "3, 5: from one to the other: %s", d.out.code[0].c_str());
        nav(kNavF1 + 9);
        type('3'), type('4');
        EXPECT(d.out.code[0] == "(0.375 ~>) $ linger 0.0625 $ (0.375 <~) $ silence", "a roll: the last one: %s", d.out.code[0].c_str());
        type('4');
        EXPECT(d.out.code[0].empty(), "off");
        type('E');
        EXPECT(d.lit(1, 3) && d.ed.timeOf(1).keep, "Shift+e: stays");
        type(' ');
        EXPECT(!d.lit(1, 3), "Space: back in time");
    }
    {  // the player's notes: where they start, kept while held
        static Program live, edit;
        static Event buf[512];
        static Entry store[Scheduler::kStorageEntries];
        static AnyMap map;
        static Scheduler s;
        NoVoice v;
        live.clear();
        s.init(&live, buf, 512, &map, store);
        s.setSampleRate(44100, 1);
        s.setCps(Q{1, 2});
        s.setLookahead(11025);
        auto play = [&](const char* code) {
            Error e;
            edit.clear();
            return parseFile(edit, code, (int)strlen(code), e) && checkProgram(edit, e) && s.evaluate(edit, 8, e);
        };
        auto run = [&](int blocks) {
            for (int i = 0; i < blocks; i++) s.update(), s.tick(v);
        };
        EXPECT(play("m1 $ n \"1*4 ~\"") && !s.notes(8), "none yet");
        run(1500);
        EXPECT(s.notes(8) == 0x1111u, "%08x", s.notes(8));
        s.holdNotes(1u << 8);
        EXPECT(play("m1 $ n \"~ 1\""), "evaluate");
        run(1500);
        EXPECT(s.notes(8) == 0x1111u, "held: %08x", s.notes(8));
        s.holdNotes(0);
        run(1500);
        EXPECT(s.notes(8) == 1u << 16, "%08x", s.notes(8));
        EXPECT(play("m1 $ n \"1*3\""), "evaluate");
        run(1500);
        EXPECT(s.notes(8) == (1u | 1u << 10 | 1u << 21), "between the steps: rounded down: %08x", s.notes(8));
    }
    printf("time: %s\n", fail == f0 ? "ok" : "FAILED");
}
