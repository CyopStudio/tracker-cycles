// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode, Moves (tidal/editor/perform.h): what each pad sends to the
// player, tap and hold, prepare and drop, keep, and the keys.
#include <stdio.h>
#include <string.h>

#include <string>

#include "check.h"
#include "controls.h"
#include "editor.h"
#include "engine.h"
#include "mapping.h"
#include "parse.h"
#include "perform.h"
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

// A player with a clock the test moves: 1 cycle a second.
struct PunchOutput : EditorOutput {
    std::string calls;
    uint32_t failed = 0;
    uint32_t punchFailed() override {
        const uint32_t f = failed;
        return failed = 0, f;
    }
    uint32_t refuse = 0;  // slots with a switch still to come
    double at = 0;
    bool evaluate(const Program&, int, Label&) override { return true; }
    void silence(int) override {}
    void hush() override {}
    void mute(int slot, bool on) override { calls += (on ? "mute " : "unmute ") + std::to_string(slot + 1) + ";"; }
    void unmuteAll() override {}
    void setCps(const Program&) override {}
    bool save(const Program&, Label&) override { return true; }
    uint32_t punch(uint32_t slots, const char* code, int32_t from) override {
        slots &= ~refuse;
        for (int s = 0; s < kSlots; s++)
            if (slots >> s & 1) calls += std::to_string(s + 1) + (from ? "@" + std::to_string(from) : "") + " " + code + ";";
        return slots;
    }
    bool clock(int32_t& cycle, float& part, float& cps) override {
        cycle = (int32_t)at, part = (float)(at - cycle), cps = 1;
        return true;
    }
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
    PunchOutput out;
    Editor ed{gProg, gCp, gUndo, (int)sizeof gUndo};
    Desk() {
        static const char kCode[] =
            "d1 $ every 4 (fast 2) $ s \"bd*2 [~ sd] bd sd\" # n \"0 1\"\n\nd2 $ s \"hh*8\"\n\nm1 $ n \"c e g\" # legato 0.5\n";
        Label err;
        ed.setOutput(&out);
        ed.loadText(kCode, (int)strlen(kCode), err);
        for (int s : {kSampleSlots, 1, 0}) press(slotPad(s), true), ed.act(Action::Evaluate);
        poll();
    }
    void poll(double by = 0) { out.at += by, ed.pollHighlights(100 + out.at); }
    void press(Control c, bool shift = false) { tc::press(ed, c, shift); }
    void tap(int pad, bool shift = false) { press(padCtl(pad), shift), poll(0.05), release(ed, padCtl(pad)); }
    void hold(int pad, double s) { press(padCtl(pad)), poll(s), release(ed, padCtl(pad)); }
};

std::string fileOf(const Editor& ed) {
    static char buf[16384];
    ed.fileText(buf, sizeof buf);
    return buf;
}

// `code` with the pattern in its silence's place is a track the Tracker takes
bool fits(int slot, std::string code, std::string& why) {
    const size_t at = code.find("silence");
    if (at == std::string::npos) return why = "no silence", false;
    if (code.find("silence", at + 1) != std::string::npos) return why = "two silences", false;
    code.replace(at, 7, slot < kSampleSlots ? "(s \"bd*2 [~ sd] bd sd\" # n \"0 1\")" : "(n \"c e g\" # legato 0.5)");
    char name[8];
    snprintf(name, sizeof name, "%c%d $ ", slot < kSampleSlots ? 'd' : 'm', slot % kSampleSlots + 1);
    code = name + code;
    Error e;
    gTry.clear();
    if (!parseFile(gTry, code.c_str(), (int)code.size(), e) || !checkProgram(gTry, e) || !trackerCheck(gTry, slot, e))
        return why = std::string(&e.msg[0]) + " in " + code, false;
    static Event ev[1024];
    Error qe;
    for (int t = 0; t < 32; t++)  // in windows as the player does
        if (queryPattern(gTry, gTry.at(gTry.block[slot]).first, Arc{Q{t, 8}, Q{t + 1, 8}}, ev, 1024, qe) < 0) return why = std::string(&qe.msg[0]) + " in " + code, false;
    return true;
}

}  // namespace

void testPerform(int& pass, int& fail) {
    const int f0 = fail;
    {  // every pad under every When, for a sample track and a MIDI track
        Desk d;
        d.press(Control::Perform);
        EXPECT(d.ed.performOpen() && d.ed.perfIn(0) && !d.ed.perfIn(1), "opens with the block's track in");
        d.press(Control::Screen1, true);  // m2 isn't playing
        EXPECT(!d.ed.perfIn(kSampleSlots + 1), "a track that isn't playing stays out");
        d.press(Control::Screen0, true);
        EXPECT(d.ed.perfIn(kSampleSlots), "m1 in");
        for (int w = 0; w < kPerfWhens; w++) {
            d.press((Control)((int)Control::Note + w));
            for (int pad = 0; pad < kPerfCols * kPerfRows; pad++) {
                d.out.take();
                d.tap(pad);
                for (int turn = 0; turn < 3; turn++) {  // as it is, and the wheel all the way up and down
                    if (turn)
                        for (int i = 0; i < 40; i++) d.press(turn == 1 ? Control::JogUp : Control::JogDown);
                    d.poll(0.2);
                    std::string got = d.out.take(), why;
                    // the last of the two tracks' codes
                    for (int s : {0, kSampleSlots}) {
                        const std::string key = std::to_string(s + 1) + " ";
                        size_t at = got.rfind(";" + key);
                        at = at == std::string::npos ? (got.compare(0, key.size(), key) ? at : 0) : at + 1;
                        if (at == std::string::npos) {
                            EXPECT(turn || (s && pad % kPerfCols >= 9), "pad %d when %d: nothing for slot %d", pad + 1, w, s);
                            continue;
                        }
                        at += key.size();
                        EXPECT(fits(s, got.substr(at, got.find(';', at) - at), why), "pad %d when %d turn %d: %s", pad + 1, w, turn, why.c_str());
                    }
                }
                d.press(Control::Delete);
                EXPECT(d.out.take().find("1 ;") != std::string::npos, "clear all: d1 has its own code back");
            }
        }
    }
    {  // tap, hold, another pad of the column, order, the most at once
        Desk d;
        d.press(Control::Perform);
        d.tap(0);
        EXPECT(d.out.take() == "1 ply 2 $ silence;", "a tap stays on");
        d.tap(9);
        EXPECT(d.out.take() == "1 ply 2 $ silence # cutoff 4000;", "a control goes behind the code");
        d.hold(12, 1);
        EXPECT(d.out.take() == "1 ply 3 $ silence # cutoff 4000;1 ply 2 $ silence # cutoff 4000;", "held: the tapped one of the column comes back");
        d.tap(3);
        EXPECT(d.out.take() == "1 rev $ ply 2 $ silence # cutoff 4000;", "pressed later: further out");
        d.tap(0);
        EXPECT(d.out.take() == "1 rev $ silence # cutoff 4000;", "the same pad again: off");
        for (int pad : {0, 1, 2, 4}) d.tap(pad);
        d.out.take();
        d.tap(5);
        EXPECT(d.out.take().empty() && !d.ed.perfMoves()[5].on(), "a seventh is refused");
        d.press(Control::Screen1);  // d2 in
        EXPECT(d.out.take().compare(0, 2, "2 ") == 0 && d.ed.perfIn(1), "d2 comes in with the moves that are on");
        d.press(Control::Screen1);
        EXPECT(d.out.take() == "2 ;", "and out");
        d.press(Control::Perform);
        EXPECT(!d.ed.performOpen() && d.out.take().empty() && d.ed.perfIn(0), "leaving keeps them on");
        d.ed.act(Action::Evaluate);
        EXPECT(!d.ed.perfIn(0), "evaluating takes the track out");
    }
    {  // six of the deepest moves at once still play
        Desk d;
        d.press(Control::Perform);
        d.press(Control::Instr);  // fill
        for (int pad : {0, 36 + 7, 24 + 6, 12 + 4, 5, 36 + 8}) d.tap(pad);
        d.poll(0.2);
        std::string got = d.out.take(), why;
        got.pop_back();
        got = got.substr(got.rfind(';') + 1);
        EXPECT(fits(0, got.substr(2), why), "%s", why.c_str());
    }
    {  // prepared moves, the drop, a player that has to wait
        Desk d;
        d.press(Control::Perform);
        d.tap(0);
        d.tap(2, true);
        { const std::string got = d.out.take(); EXPECT(got == "1 ply 2 $ silence;", "a prepared move isn't sent: %s", got.c_str()); }
        d.poll(0.3);
        d.press(Control::Play);
        EXPECT(d.ed.perfDropping() && d.out.take().empty(), "the drop waits for the bar");
        d.poll(0.5);
        EXPECT(!d.ed.perfDropping() && d.out.take() == "1@1 fast 2 $ silence;", "and starts at cycle 1");
        d.out.at = 1.95;
        d.press(Control::Play);
        d.poll(0.1);
        EXPECT(d.ed.perfDropping(), "too close to the bar: the one after");
        d.poll(0.9);
        EXPECT(d.out.take() == "1@3 ;" && !d.ed.perfMoves()[2].on(), "nothing prepared: the moves end there");
        d.tap(1);
        d.out.take();
        d.out.failed = 1;  // the player can't: the track goes out and gets its own code
        d.poll(0.2);
        EXPECT(!d.ed.perfIn(0) && d.out.take() == "1 ;", "too much");
        d.press(Control::Screen0);
        d.press(Control::Delete);
        d.out.take();
        d.out.refuse = 1;
        d.tap(3);
        EXPECT(d.out.take().empty(), "the player has a switch to come");
        d.out.refuse = 0;
        d.poll(0.2);
        EXPECT(d.out.take() == "1 rev $ silence;", "sent when it can take it");
    }
    {  // keep: a new block below that plays; undo
        Desk d;
        const std::string before = fileOf(d.ed);
        d.press(Control::Perform);
        d.tap(0);
        d.tap(9);
        d.press(Control::Insert);
        const std::string after = fileOf(d.ed);
        EXPECT(after.find("d1 $ ply 2 $ (every 4 (fast 2) $ s \"bd*2 [~ sd] bd sd\" # n \"0 1\") # cutoff 4000") != std::string::npos, "kept: %s", after.c_str());
        EXPECT(after.find("d1 $ every 4 (fast 2) $ s") < after.find("d1 $ ply 2"), "below the one it came from");
        EXPECT(!d.ed.perfMoves()[0].on() && d.ed.perfIn(0), "its moves are off, the track still in");
        d.press(Control::Perform);
        d.ed.act(Action::Undo);
        EXPECT(fileOf(d.ed) == before, "undo: %s", fileOf(d.ed).c_str());
    }
    {  // Pattern + a Screen key mutes; the keyboard
        Desk d;
        d.press(Control::Perform);
        d.ed.playDown(false);
        d.press(Control::Screen1);
        d.ed.playUp();
        EXPECT(d.out.take() == "mute 2;" && !d.ed.perfIn(1), "Pattern + Screen 2 mutes d2");
        d.press(Control::Perform);
        auto type = [&](char c, uint8_t mods = 0) { runTyped(d.ed, typedAction(d.ed, TypedKey{kTypingCcChar, (uint8_t)c, mods})); };
        auto nav = [&](int n) { runTyped(d.ed, typedAction(d.ed, TypedKey{kTypingCcNav, (uint8_t)n, 0})); };
        type('e', kModCtrl);
        EXPECT(d.ed.performOpen(), "Ctrl+E opens");
        const std::string code = fileOf(d.ed);
        type('q');
        EXPECT(d.out.take() == "1 ply 3 $ silence;", "q: pad 13");
        nav(kNavF1 + 1);
        EXPECT(d.out.take() == "2 ply 3 $ silence;", "F2: d2");
        type('E');
        EXPECT(d.ed.perfPrepared()[2].on() && d.out.take().empty(), "Shift+e prepares");
        type(' ');
        EXPECT(d.ed.perfDropping(), "Space drops");
        type((char)127);
        EXPECT(!d.ed.perfDropping() && !d.ed.perfMoves()[0].on(), "Delete clears");
        type(27);
        EXPECT(!d.ed.performOpen() && fileOf(d.ed) == code, "Esc leaves, the code is as it was");
    }
    printf("perform: %s\n", fail == f0 ? "ok" : "FAILED");
}
