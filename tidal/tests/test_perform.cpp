// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode, Moves (tidal/editor/perform.h): what each pad sends to the
// player, tap and hold, prepare and drop, keep, and the keys.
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
#include "templates.h"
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

std::string perfLabelOf(const Editor& ed, int pad) { return controlCommand(ed, padCtl(pad), false).label.c_str(); }

bool fits(int slot, std::string code, std::string& why);

// The picture as text, and its bytes in the Tracker's display list (PerfDraw in tidalEditor.cpp)
struct Paper : PerfCanvas {
    int bytes = 0, shift = -1;
    uint32_t colour = 0xFFFFFFFE;
    std::string line[6];  // the code's
    void use(uint32_t c) { bytes += c != colour ? 4 : 0, colour = c; }
    void glyphs(int to) {
        if (to != shift) bytes += shift < 0 ? 16 : 4, shift = to;
    }
    void rect(int, int, int, int, uint32_t c) override { bytes += 8, use(c); }
    void text(int x, int y, const char* s, int n, uint32_t c, Style st) override {
        use(c);
        if (st != Code) return glyphs(-1), (void)(bytes += 20 + 4 * n);
        std::string& l = line[(y - 32) / 22];
        l.resize(std::max((int)l.size(), (x - 14) / 10 + n), ' ');
        l.replace((size_t)((x - 14) / 10), (size_t)n, s, (size_t)n);
        for (int i = 0; i < n; i++)
            if (s[i] > ' ') glyphs(x + i * 10 >= 384 ? 384 : 0), bytes += 4;
    }
};
std::string picture(const Editor& ed, int* most = nullptr) {
    std::string out;
    for (PerfPart part : {PerfPart::Rects, PerfPart::Top, PerfPart::Grid}) {
        Paper p;
        drawPerform(ed, p, part, 10, 22);
        const int over = p.bytes - kPerfBudget[ed.timeOpen() ? 2 : ed.launchOpen()][(int)part];
        if (most && over > *most) *most = over;
        for (const std::string& l : p.line)
            if (part == PerfPart::Top) out += l + "\n";
    }
    return out;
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
        uint8_t keys[kPerfKeys];  // Config: held means 0.8 s
        memcpy(keys, kPerfKeyDefault, sizeof keys);
        keys[8] = 3;
        d.ed.setPerfKeys(keys);
        d.hold(12, 0.5), d.tap(12);  // (a tap yet: it stays, until the next)
        EXPECT(d.out.take() == "1 ply 3 $ silence # cutoff 4000;1 silence # cutoff 4000;", "0.5 s is a tap");
        d.ed.setPerfKeys(kPerfKeyDefault);
        d.tap(0);
        d.out.take();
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
        d.press(Control::Perform, true);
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
        d.press(Control::Rec);
        d.press(Control::Screen1), d.press(Control::Screen0, true);
        EXPECT(d.out.take() == "mute 2;mute 9;" && !d.ed.perfIn(1), "Rec: the Screen keys mute");
        d.press(Control::Rec);
        d.press(Control::Screen1), d.press(Control::Screen1);
        EXPECT(d.out.take().empty() && !d.ed.perfIn(1) && d.ed.muted(1), "Rec again: in and out");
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
    {  // keys that show something else leave the mode, as anywhere
        Desk d;
        for (Control c : {Control::Pattern, Control::Config, Control::File, Control::Song, Control::Params}) {
            d.press(Control::Perform);
            EXPECT(d.ed.performOpen(), "open");
            d.press(c);
            release(d.ed, c);
            EXPECT(!d.ed.performOpen(), "%s leaves", ctlName(c));
            if (d.ed.menuOpen()) d.ed.act(Action::Cancel);
        }
    }
    {  // the tracks' code on the screen: spare lines go to the tracks that need them, "..." where one is cut
        static const char kLong[] =
            "d1 $ every 4 (fast 2)\n    $ s \"kick*2 [~ kick] kick <kick [kick kick]>\"\n    # gain \"1 0.8 0.9 0.7\"\n    # room 0.2\n\n"
            "d2 $ sometimesBy 0.3 (stut 3 0.5 0.125) $ s \"~ snare ~ [snare snare?]\" # gain 0.9 # pan (slow 4 sine) # room 0.3 # sz 0.8 # lpf 900 # shape 0.3 # speed 2\n\n"
            "d3 $ s \"hats*8\"\n\nd4 $ n \"0 3 5 7 0 3 5 <7 12>\"\n    # s \"bass\"\n    # cutoff 900\n";
        Desk d;
        Label err;
        d.ed.loadText(kLong, (int)strlen(kLong), err);
        for (int s : {3, 2, 1, 0}) d.press(slotPad(s), true), d.ed.act(Action::Evaluate);
        d.poll();
        d.press(Control::Perform);
        int most = -9999;
        std::string got = picture(d.ed, &most);
        EXPECT(got == "d1 $ every 4 (fast 2) $ s \"kick*2 [~ kick] kick <kick [kick kick]>\" # gain \"1\n"
                      "     0.8 0.9 0.7\" # room 0.2\n\n\n\n\n", "line breaks are spaces:\n%s", got.c_str());
        d.press(Control::Screen1), d.press(Control::Screen2), d.press(Control::Screen3);
        got = picture(d.ed, &most);
        EXPECT(got == "d1 $ every 4 (fast 2) $ s \"kick*2 [~ kick] kick <kick [kick kick]>\" # gain \"1\n"
                      "     0.8 0.9 0.7\" # room 0.2\n"
                      "d2 $ sometimesBy 0.3 (stut 3 0.5 0.125) $ s \"~ snare ~ [snare snare?]\" # gain\n"
                      "     0.9 # pan (slow 4 sine) # room 0.3 # sz 0.8 # lpf 900 # shape 0.3 # ...\n"
                      "d3 $ s \"hats*8\"\n"
                      "d4 $ n \"0 3 5 7 0 3 5 <7 12>\" # s \"bass\" # cutoff 900\n", "four tracks:\n%s", got.c_str());
        for (int pad : {0, 3, 9, 11}) d.tap(pad);
        got = picture(d.ed, &most);
        for (int from = 0, k = 1; k <= 4; k++) {  // cut in the middle: every track shows all of its moves
            const size_t at = got.find("d" + std::to_string(k) + " $ rev $ ply 2 $ ", (size_t)from);
            const size_t end = got.find("\nd", at + 1);
            EXPECT(at != std::string::npos && got.find("# cutoff 4000 # room", at) < end, "d%d's moves:\n%s", k, got.c_str());
        }
        d.press(Control::Perform);
        for (int row = 0; row < 4; row++) d.press(padCtl(row * 12 + 4), true), d.press(padCtl(row * 12 + 11), true);
        picture(d.ed, &most);
        EXPECT(most <= 0, "%d bytes over the display list's budget", most);
        if (getenv("SHOW")) printf("%s%d bytes over\n%s", got.c_str(), most, picture(d.ed).c_str());
    }
    {  // Moves.txt
        static MoveSet set;
        static Program scratch;
        static char text[16384];
        TemplateError err;
        FILE* f = fopen("proto/Moves.txt", "rb");
        const int len = f ? (int)fread(text, 1, sizeof text, f) : 0;
        if (f) fclose(f);
        set.clear();
        EXPECT(len && set.load(text, len, err, scratch), "proto/Moves.txt:%d: %s", err.line, err.msg);
        {  // it is the built-in pads, all 48
            Desk own, d;
            for (int w = 0; w < 2; w++)
                for (int s = 0; s < 2; s++)
                    for (int pad = 0; pad < 48; pad++) {
                        std::string was[2];
                        for (int i = 0; i < 2; i++) {
                            Desk& k = i ? own : d;
                            k.ed.setMoves(i ? &set : nullptr);
                            k.press(Control::Perform);
                            if (s) k.press(Control::Screen0, true), k.press(Control::Screen0);
                            k.press((Control)((int)Control::Note + 2 * w));
                            k.tap(pad), k.press(Control::JogUp), k.poll(0.2);
                            was[i] = std::string(perfLabelOf(k.ed, pad)) + ": " + k.out.take();
                            k.press(Control::Delete), k.press(Control::Perform);
                            k.ed.setMoves(nullptr);
                            k.out.take();
                        }
                        EXPECT(was[0] == was[1], "pad %d: %s / %s", pad + 1, was[0].c_str(), was[1].c_str());
                        EXPECT(set.cell(pad), "pad %d is in the file", pad + 1);
                    }
        }
        auto load = [&](const char* t) {
            set.clear();
            return set.load(t, (int)strlen(t), err, scratch) ? std::string("ok") : std::to_string(err.line) + ": " + err.msg;
        };
        EXPECT(load("-- mine\r\n\r\ncolumn 3 \"Mess\"\r\n3 \"iter\" 8 count = iter @\r\n10 \"dirt\" 4 = (# shape 0.5) . (# crush @)\n"
                    "instrument \"tail\" = whenmod 8 6\nnote \"plain\" =\n15 \"skip\" 3 = mask \"1@3 0 1(@,8)\"\n4 \"half\" 0.5 = rev . degradeBy @") == "ok",
               "%d %s", err.line, err.msg);
        Desk d;
        d.ed.setMoves(&set);
        d.press(Control::Perform);
        d.tap(2), d.press(Control::JogUp), d.poll(0.2);
        d.tap(9);
        std::string got = d.out.take();
        EXPECT(got == "1 iter 8 $ silence;1 iter 9 $ silence;1 (# shape 0.5) . (# crush 4) $ iter 9 $ silence;", "%s", got.c_str());
        d.tap(14);
        got = d.out.take();
        EXPECT(got == "1 mask \"1@3 0 1(3,8)\" $ (# shape 0.5) . (# crush 4) $ silence;", "%s", got.c_str());
        d.press(Control::Instr), d.tap(3);
        got = d.out.take();
        EXPECT(got.compare(0, 39, "1 whenmod 8 6 (rev . degradeBy 0.5) $ m") == 0, "%s", got.c_str());
        d.press(Control::Note), d.tap(0);
        EXPECT(d.out.take().find("ply 2") != std::string::npos, "a pad not in the file: built in");
        EXPECT(!strcmp(set.column(2), "Mess") && !set.column(0), "the headings");
        EXPECT(load("9 \"+12\" 12 note step 12 = |+ n @\n12 \"room\" 0.3 step 0.01 = # room @\n10 \"cut\" 900 cutoff step 50 = # cutoff @\n"
                    "2 \"loop\" 0.5 time step 0.1 = linger @") == "ok", "%d %s", err.line, err.msg);
        struct { int pad, up; const char* want; } const steps[] = {{8, 1, "|+ n 24"}, {8, 9, "|+ n 36"}, {8, -2, "|- n 12"}, {11, 1, "# room 0.31"},
                                                                   {9, -1, "# cutoff 850"}, {1, 2, "linger 0.7"}, {1, -9, "linger 0.0156"}};
        for (const auto& x : steps) {
            Desk k;
            k.ed.setMoves(&set);
            k.press(Control::Perform), k.tap(x.pad);
            for (int i = 0; i < abs(x.up); i++) k.press(x.up > 0 ? Control::JogUp : Control::JogDown);
            k.poll(0.2);
            got = k.out.take();
            EXPECT(got.find(x.want) != std::string::npos, "%s: %s", x.want, got.c_str());
        }
        d.ed.setMoves(nullptr);
        for (const char* bad : {"49 \"x\" = rev", "rev", "column 13 \"x\"", "1 x = rev", "1 \"x\" rev", "1 \"x\" =", "1 \"x\" = fast @", "1 \"x\" 2 = rev",
                                "1 \"x\" 99 = fast @", "1 \"x\" 2 beats = fast @", "1 \"x\" 2 step 0 = fast @", "1 \"x\" 2 note step 0.5 = fast @", "1 \"x\" 2 step = fast @", "1 \"x\" = nonsense 3", "1 \"x\" = rev $ fast 2", "1 \"x\" = const silence",
                                "1 \"x\" = every 4 (every 3 (every 2 (every 5 (fast 2 . rev))))", "1 \"x", "fx1 \"x\" =", "fx2 \"x\" = rev", "instrument = every 4", "note \"x\" = every", "1 \"x\" 2", "1"}) {
            const std::string line = std::string(bad) + "\n2 \"ok\" = rev";
            const std::string r = load(line.c_str());
            EXPECT(r[0] == '1' && !set.cell(0) && set.cell(1), "%s: %s", bad, r.c_str());
            if (getenv("SHOW")) printf("%-34s %s\n", bad, r.c_str());
        }
    }
    printf("perform: %s\n", fail == f0 ? "ok" : "FAILED");
}
