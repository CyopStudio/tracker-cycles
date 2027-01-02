// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The editor model (tidal/editor) driven directly, without the prototype:
// lazy menus give the same items as eager ones, a small undo arena drops
// the oldest steps and still undoes the rest exactly, the output sees
// evaluate / mute / tempo calls. Behaviour is covered by the prototype's
// smoke sessions (tests/proto); these check what the device relies on.
#include <stdio.h>
#include <string.h>

#include <string>
#include <map>
#include <vector>

#include "controls.h"
#include "editor.h"
#include "layout.h"
#include "templates.h"
#include "keyboard.h"
#include "library.h"

#include <algorithm>

#include "../core/library.h"
#include "../core/mapping.h"
#include "../core/midi_ident.h"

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

struct RecOutput : EditorOutput {
    std::vector<std::string> calls;
    bool evaluate(const Program&, int slot, Label&) override {
        calls.push_back("eval " + std::to_string(slot + 1));
        return true;
    }
    void silence(int slot) override { calls.push_back("silence " + std::to_string(slot + 1)); }
    void hush() override { calls.push_back("hush"); }
    void mute(int slot, bool on) override { calls.push_back((on ? "mute " : "unmute ") + std::to_string(slot + 1)); }
    void unmuteAll() override { calls.push_back("unmuteAll"); }
    void setCps(const Program&) override { calls.push_back("cps"); }
    bool save(const Program&, Label& msg) override {
        msg = "saved";
        return true;
    }
};

const char* kFile =
    "setcps (120/60/4)\n\n"
    "-- kick\n"
    "d1 $ every 4 (fast 2) $ s \"bd*2 [~ sd] bd sd\" # gain 1\n\n"
    "d2 $ s \"hh*8\" # gain 0.8 # pan sine\n";

Program gP1, gP2;
Checkpoint gC1, gC2;
uint8_t gUndo1[256 * 1024], gUndo2[6 * 1024];

std::string fileOf(const Editor& ed) {
    static char buf[65536];
    ed.fileText(buf, sizeof buf);
    return buf;
}

std::vector<std::string> labels(const Editor& ed) {
    std::vector<std::string> v;
    for (const MenuItem& it : ed.menu()) v.push_back(it.label.c_str());
    return v;
}

}  // namespace

void testEditorModel(int& pass, int& fail) {
    static Editor eager(gP1, gC1, gUndo1, (int)sizeof gUndo1);
    static Editor lazy(gP2, gC2, gUndo2, (int)sizeof gUndo2);
    RecOutput out1, out2;
    eager.setOutput(&out1);
    lazy.setOutput(&out2);
    Label err;
    EXPECT(eager.loadText(kFile, (int)strlen(kFile), err), "load: %s", err.c_str());
    EXPECT(lazy.loadText(kFile, (int)strlen(kFile), err), "load: %s", err.c_str());
    const std::string original = fileOf(eager);

    // lazy menus: same items, checked a few at a time
    lazy.setLazyMenus(true);
    for (Editor* e : {&eager, &lazy}) {
        e->gotoSlot(0);
        e->act(Action::Home);
        e->act(Action::Right);       // the block's expression
        e->act(Action::Replace);     // Shift+Screen 1
    }
    EXPECT(eager.menuOpen() && lazy.menuOpen(), "menus open");
    const int before = lazy.menu().size();
    int left = lazy.checkMenu(5);
    EXPECT(left > 0 && before > eager.menu().size(), "lazy: %d unchecked of %d (eager %d)", left, before,
           eager.menu().size());
    int passes = 1;
    while (lazy.checkMenu(5) > 0) passes++;
    EXPECT(labels(lazy) == labels(eager), "lazy menu has the eager items (%d vs %d)", lazy.menu().size(),
           eager.menu().size());
    EXPECT(passes > 5, "lazy menu took %d passes", passes);
    for (Editor* e : {&eager, &lazy}) {
        e->selectMenu(1);
        e->act(Action::Confirm);
    }
    EXPECT(fileOf(lazy) == fileOf(eager), "the same item applied lazily");

    // OK on an item before it was checked: applied (and checked) then
    for (Editor* e : {&eager, &lazy}) e->act(Action::MenuModifiers);  // FX1
    // eager's item 3, found by label in lazy's still unchecked list (it may
    // sit elsewhere: lazy lists items that don't fit yet, menus are sorted)
    eager.selectMenu(3);
    const std::string want = eager.menu()[3].label.c_str();
    int at = -1;
    for (int i = 0; i < (int)lazy.menu().size() && at < 0; i++)
        if (want == lazy.menu()[i].label.c_str()) at = i;
    EXPECT(at >= 0, "item %s in the unchecked menu", want.c_str());
    lazy.selectMenu(at < 0 ? 0 : at);
    for (Editor* e : {&eager, &lazy}) e->act(Action::Confirm);
    EXPECT(fileOf(lazy) == fileOf(eager), "an unchecked item applied");

    // many edits on a small undo arena: the oldest steps go, the rest undo
    // exactly (lazy has 6 KB, eager 256 KB)
    for (int i = 0; i < 40; i++) {
        for (Editor* e : {&eager, &lazy}) {
            e->gotoSlot(1);
            e->act(Action::JumpSamples);  // the s pattern's first step
            e->act(i % 2 ? Action::WheelUp : Action::WheelUpFast);
        }
    }
    EXPECT(fileOf(lazy) == fileOf(eager), "40 jog edits the same");
    int undone = 0;
    while (true) {
        lazy.act(Action::Undo);
        if (lazy.messageIsError()) break;
        undone++;
        eager.act(Action::Undo);
    }
    EXPECT(undone > 3 && undone < 42, "small arena kept %d undo steps", undone);
    EXPECT(fileOf(lazy) == fileOf(eager), "undo with a small arena matches the big one");
    while (true) {  // the big arena undoes everything
        eager.act(Action::Undo);
        if (eager.messageIsError()) break;
    }
    EXPECT(fileOf(eager) == original, "every edit undone");

    // output calls
    out1.calls.clear();
    eager.gotoSlot(0);
    eager.act(Action::Evaluate);
    eager.playDown(false);
    eager.mutePad(1);
    eager.playUp();
    eager.act(Action::Hush);
    std::string calls;
    for (auto& c : out1.calls) calls += c + ";";
    EXPECT(calls == "cps;eval 1;mute 2;hush;", "output calls: %s", calls.c_str());

    // Pattern held + pad 12 (top right) = unmute all, lit while a slot is muted
    out1.calls.clear();
    eager.playDown(false);
    eager.mutePad(2);
    EXPECT(eager.muted(1) && eager.muted(2), "d2 and d3 muted");
    EXPECT(padLight(eager, kUnmuteAllPad, false) == PadLight::Back, "unmute-all pad lit while slots are muted");
    EXPECT(press(eager, padCtl(kUnmuteAllPad), false), "Pattern + pad 12 acts");
    release(eager, padCtl(kUnmuteAllPad));
    EXPECT(padLight(eager, kUnmuteAllPad, false) == PadLight::Dim, "unmute-all pad dim with nothing muted");
    eager.playUp();
    EXPECT(!eager.muted(1) && !eager.muted(2), "pad 12 unmuted d2 and d3");
    calls.clear();
    for (auto& c : out1.calls) calls += c + ";";
    EXPECT(calls == "mute 3;unmuteAll;", "unmute-all calls: %s", calls.c_str());

    // Pattern held, a row each: mute d1-d8, silence d1-d8, mute m1-m8, silence m1-m8
    eager.act(Action::Evaluate);  // d1
    out1.calls.clear();
    for (bool shift : {false, true}) {  // Shift + Pattern: solo, and silence as without
        press(eager, Control::Pattern, shift);
        for (int pad : {0, 7, 24, 31}) {
            const Command k = controlCommand(eager, padCtl(pad), shift);
            EXPECT(k.type == Command::Mute && k.slot == (pad < 12 ? pad : pad - 16), "pad %d mutes", pad + 1);
        }
        for (int pad : {12, 19, 36, 43}) {
            const Command k = controlCommand(eager, padCtl(pad), shift);
            EXPECT(k.type == Command::Silence && k.slot == (pad < 24 ? pad - 12 : pad - 28), "pad %d silences", pad + 1);
        }
        for (int pad : {8, 20, 32, 47}) EXPECT(!press(eager, padCtl(pad), shift), "pad %d does nothing", pad + 1);
        press(eager, Control::Delete, false);
        release(eager, Control::Pattern);
    }
    press(eager, Control::Pattern, true);
    EXPECT(padLight(eager, 12, true) == PadLight::Front && padLight(eager, 13, true) == PadLight::Off, "what plays is lit");
    press(eager, padCtl(12), true);
    EXPECT(padLight(eager, 12, true) == PadLight::Off && eager.slotState(0) == SlotState::Edited, "d1 stopped, its code stays");
    press(eager, padCtl(12), true);  // again: nothing to stop
    press(eager, padCtl(24), true);  // solo m1
    EXPECT(eager.muted(0) && !eager.muted(8), "Shift: m1 solo");
    press(eager, padCtl(kUnmuteAllPad), true);
    release(eager, Control::Pattern);  // no hush: pads were used
    eager.act(Action::Evaluate);
    calls.clear();
    for (auto& c : out1.calls)
        if (c.compare(0, 5, "mute ")) calls += c + ";";
    EXPECT(calls == "silence 1;unmuteAll;cps;eval 1;" || calls == "silence 1;unmuteAll;eval 1;", "silence calls: %s", calls.c_str());

    // highlights: a slot's new onset ends its earlier steps; steps with the
    // same onset (a chord) stay lit together
    {
        struct LitOut : RecOutput {
            std::vector<Lit> q;
            int litSteps(Lit* out, int cap) override {
                int n = 0;
                while (n < cap && !q.empty()) out[n++] = q.front(), q.erase(q.begin());
                return n;
            }
        } lo;
        eager.setOutput(&lo);
        eager.pollHighlights(0.0);
        lo.q = {{0, 101, 1.0, 9.0}, {1, 201, 1.0, 9.0}};
        eager.pollHighlights(1.1);
        lo.q = {{0, 102, 2.0, 9.0}, {0, 103, 2.0, 9.0}};  // d1's next onset: a two-note chord
        eager.pollHighlights(2.1);
        std::string lit;
        for (const auto& l : eager.litSteps()) lit += std::to_string(l.slot) + ":" + std::to_string(l.node) + " ";
        EXPECT(lit == "1:201 0:102 0:103 ", "lit after d1's next onset: %s", lit.c_str());
        EXPECT(!eager.pollHighlights(2.2), "nothing turned on or off: no redraw");
        lo.q = {{1, 202, 2.15, 9.0}};  // arrives after the poll that passed its onset
        EXPECT(eager.pollHighlights(2.3), "a late record still redraws");
        EXPECT(eager.pollHighlights(9.5) && eager.litSteps().empty(), "all off at 9.5");
        eager.setOutput(&out1);
    }

    // every / sometimes: the word lit while its change plays, the change dim while not
    {
        struct LitOut : RecOutput {
            std::vector<Lit> q;
            int litSteps(Lit* out, int cap) override {
                int n = 0;
                while (n < cap && !q.empty()) out[n++] = q.front(), q.erase(q.begin());
                return n;
            }
        } lo;
        static Program prog;
        static Checkpoint cp;
        static uint8_t arena[16384];
        static Editor ed(prog, cp, arena, sizeof arena);
        static LayoutScratch scratch;
        static CodeScreen scr;
        ed.setOutput(&lo);
        Label err;
        const char* code = "d1 $ every 2 (fast 2) $ sometimes (# speed 2) $ s \"bd\"\n";
        EXPECT(ed.loadText(code, (int)strlen(code), err), "load: %s", err.c_str());
        ed.act(Action::Evaluate);
        uint16_t nodes[16];
        const int nn = atomOrder(prog, prog.at(prog.block[0]).first, nodes, 16);
        uint16_t every = 0, some = 0;
        for (int i = 0; i < nn; i++)
            if (prog.at(nodes[i]).kind == Kind::Fn) (every ? some : every) = nodes[i];
        EXPECT(every && some, "both functions are in the step order (%d nodes)", nn);
        using L = EditorOutput::Lit;
        auto shown = [&](double t) {  // the code with [lit] ~fading~
            layoutCode(ed, t, CodeGeometry{100, 16, 8, 300}, scr, scratch);
            std::string s;
            const char* open = "";
            const char* close = "";
            for (int l = 0; l < scr.n; l++)
                for (int i = 0; i < scr.line[l].n; i++) {
                    const CodeCell& c = scr.line[l].cell[i];
                    const char* o = c.flags & kCellLit ? "[" : c.flags & kCellFade ? "~" : "";
                    if (strcmp(o, open)) s += close, s += o, open = o, close = *o == '[' ? "]" : o;
                    s += c.ch;
                }
            return s + close;
        };
        const std::string rest = " s \"bd\"";
        auto expect = [&](double t, const char* want) {
            const std::string got = shown(t);
            EXPECT(got.find(want) != std::string::npos, "at %g: %s (want %s)", t, got.c_str(), want);
        };
        ed.pollHighlights(0.0);
        expect(0.0, "$ every 2 (fast 2) $ sometimes (# speed 2) $");
        lo.q = {{0, every, 1.0, 1.4, L::FnOn}, {0, some, 1.0, 1.4, L::FnOn}, {0, every, 2.0, 2.5, L::FnOff}};
        EXPECT(ed.pollHighlights(1.1), "the marks redraw");
        expect(1.1, "$ [every] 2 (fast 2) $ [sometimes] (# speed 2) $");
        EXPECT(!ed.pollHighlights(1.2), "nothing changes at 1.2");
        EXPECT(ed.pollHighlights(1.5), "sometimes starts to fade");
        expect(1.5, "$ [every] 2 (fast 2) $ ~sometimes~ (# speed 2) $");
        EXPECT(ed.pollHighlights(1.7), "sometimes is out");
        expect(1.7, "$ [every] 2 (fast 2) $ sometimes (# speed 2) $");
        EXPECT(ed.pollHighlights(2.1), "every goes out with the unchanged cycle");
        expect(2.1, "$ every 2 (fast 2) $ sometimes (# speed 2) $");
        // an echo of a changed note into the unchanged cycle: no flicker
        lo.q = {{0, every, 3.0, 3.5, L::FnOn}, {0, every, 3.25, 3.75, L::FnOff}};
        ed.pollHighlights(3.3);
        expect(3.3, "$ [every] 2 (fast 2) $");
        lo.q = {{0, every, 4.0, 4.5, L::FnOff}};
        ed.pollHighlights(4.1);
        expect(4.1, "$ every 2 (fast 2) $");
        ed.act(Action::Evaluate);  // known again with the first note
        expect(4.2, "$ every 2 (fast 2) $");
        // muted: the whole block grey, its steps and functions light all the same
        EXPECT(scr.n && !scr.line[0].dim, "a playing block is never grey");
        ed.playDown(false);
        ed.mutePad(0);
        ed.playUp();
        lo.q = {{0, every, 5.0, 5.5, L::FnOn}, {0, some, 5.0, 5.5, L::Step}};
        EXPECT(ed.pollHighlights(5.1), "a muted block's marks redraw");
        expect(5.1, "$ [every] 2 (fast 2) $ [sometimes] (# speed 2) $");
        EXPECT(scr.line[0].dim, "a muted block is grey");
        ed.unmuteAll();
        expect(5.2, "$ [every] 2");
        EXPECT(!scr.line[0].dim, "unmuted: its colours again, still lit");
    }

    // a menu with one item applies it at once, lazily checked or not:
    // | at the gap inside [~ sd] -> [~ | sd]
    {
        static Program p3, p4;
        static Checkpoint c3, c4;
        static uint8_t u3[16 * 1024], u4[16 * 1024];
        static Editor e3(p3, c3, u3, (int)sizeof u3), e4(p4, c4, u4, (int)sizeof u4);
        e4.setLazyMenus(true);
        const char* f = "d1 $ s \"bd [~ sd]\"\n";
        for (Editor* e : {&e3, &e4}) {
            const char* who = e == &e4 ? "lazy" : "eager";
            Label er;
            EXPECT(e->loadText(f, (int)strlen(f), er), "load: %s", er.c_str());
            e->gotoSlot(0);
            e->act(Action::JumpSamples);  // bd
            for (Action a : {Action::Right, Action::Right, Action::Down, Action::Down, Action::Right}) e->act(a);
            e->act(Action::Struct7);
            EXPECT(!e->menuOpen(), "one-item menu applied (%s): %s", who, e->message().c_str());
            EXPECT(fileOf(*e) == "d1 $ s \"bd [~ | sd]\"\n", "%s: %s", who, fileOf(*e).c_str());
        }
    }

    // MIDI identities: Instrument on an empty MIDI slot starts n "0" # s "<first
    // identity>", the pads in its s pattern are the identities (not instruments)
    {
        static Program p5;
        static Checkpoint c5;
        static uint8_t u5[16 * 1024];
        static Editor e5(p5, c5, u5, (int)sizeof u5);
        Label er;
        EXPECT(e5.loadText("", 0, er), "load: %s", er.c_str());
        e5.gotoSlot(9);
        e5.act(Action::JumpSamples);
        EXPECT(e5.messageIsError() && strstr(e5.message().c_str(), "no MIDI identities") && !e5.prog().block[9],
               "no identities: %s", e5.message().c_str());
        e5.setMidiIdentity(0, "td3");
        e5.setMidiIdentity(1, "mono");
        e5.act(Action::JumpSamples);
        EXPECT(fileOf(e5) == "m2 $ n \"0\" # s \"td3\"\n", "MIDI Instrument: %s", fileOf(e5).c_str());
        EXPECT(e5.padInstruments() && !strcmp(e5.padSound(1), "mono") && e5.cursorInstrument() == 0,
               "pads are identities (cursor on pad %d)", e5.cursorInstrument());
        e5.enterInstrument(1);
        EXPECT(fileOf(e5) == "m2 $ n \"0\" # s \"mono\"\n", "pad 2 = mono: %s", fileOf(e5).c_str());
        e5.enterInstrument(5);
        EXPECT(e5.messageIsError() && strstr(e5.message().c_str(), "no MIDI identity on pad 6"), "empty pad: %s",
               e5.message().c_str());
        e5.gotoSlot(0);  // a sample block keeps the instruments
        e5.act(Action::JumpSamples);
        EXPECT(!strcmp(e5.padSound(0), e5.instrument(0)), "sample block: pads are instruments");

        // named parameters: FX2 on a MIDI block offers its device's (middle of
        // the range as the default); other devices' names aren't offered
        static IdentitySet ids;
        ids.clear();
        IdentError ie;
        const char* tz = "name tanzbar\ntype drum\nchannel 8\ncc bddecay 64\ncc pitch 20 -1 1\ncc cutoff 21\n";
        const char* ms = "name mono\nchannel 3 4\ncc wave2 81 chan b\n";
        EXPECT(ids.load(tz, (int)strlen(tz), ie) && ids.load(ms, (int)strlen(ms), ie), "identities: %s", ie.msg);
        ids.registerParams();
        e5.setIdentities(&ids);
        e5.setMidiIdentity(0, "tanzbar");
        e5.setMidiIdentity(1, "mono");
        const char* code = "m1 $ n \"0\" # s \"tanzbar\"\nd1 $ s \"bd\"\n";
        EXPECT(e5.loadText(code, (int)strlen(code), er), "load: %s", er.c_str());
        e5.gotoSlot(8);
        e5.act(Action::MenuFx);
        const std::vector<std::string> fx = labels(e5);
        auto has = [&](const char* l) { return std::find(fx.begin(), fx.end(), l) != fx.end(); };
        EXPECT(e5.menuOpen() && has("# bddecay 64") && has("# pitch 0") && has("# cutoff 64") && !has("# wave2 64") &&
                   !has("# room 0.3"),
               "MIDI FX2: %zu items, first %s", fx.size(), fx.empty() ? "-" : fx[0].c_str());
        e5.act(Action::Cancel);
        e5.gotoSlot(0);
        e5.act(Action::MenuFx);
        const std::vector<std::string> sfx = labels(e5);
        EXPECT(std::find(sfx.begin(), sfx.end(), "# bddecay 64") == sfx.end() &&
                   std::find(sfx.begin(), sfx.end(), "# room 0.3") != sfx.end(),
               "sample FX2: the sample effects, no device parameters");
        e5.act(Action::Cancel);

        // drum machines: Instrument starts / jumps to the drum pattern, the
        // pads there are its sounds; Instrument again: the s pattern
        const char* dbi = "name dbi\ntype drum\nchannel 10\ndrum bd 36\ndrum sn 38\ndrum ch 42\n";
        EXPECT(ids.load(dbi, (int)strlen(dbi), ie), "dbi: %s", ie.msg);
        e5.setMidiIdentity(0, "dbi");
        e5.setMidiIdentity(1, "tanzbar");
        e5.gotoSlot(10);
        e5.act(Action::JumpSamples);
        EXPECT(fileOf(e5).find("m3 $ drum \"bd\" # s \"dbi\"") != std::string::npos, "drum block started: %s",
               fileOf(e5).c_str());
        EXPECT(e5.padInstruments() && !strcmp(e5.padSound(2), "ch") && e5.cursorInstrument() == 0,
               "pads are the drum sounds (pad 3: %s)", e5.padSound(2));
        e5.enterInstrument(1);  // sn replaces bd
        e5.enterInstrument(2);  // ch after it
        EXPECT(fileOf(e5).find("m3 $ drum \"sn ch\" # s \"dbi\"") != std::string::npos, "pads: %s",
               fileOf(e5).c_str());
        e5.enterInstrument(5);
        EXPECT(e5.messageIsError() && strstr(e5.message().c_str(), "no drum sound on pad 6"), "%s", e5.message().c_str());
        e5.act(Action::NextSounds);  // Shift+Instrument: the next pattern, here the device
        EXPECT(!strcmp(e5.padSound(1), "tanzbar") && e5.cursorInstrument() == 0, "Shift+Instrument: s pattern");
        e5.act(Action::NextSounds);  // and round to the drums
        EXPECT(!strcmp(e5.padSound(0), "bd") && e5.cursorInstrument() == 1, "Shift+Instrument again: drums, on sn");
        e5.act(Action::MenuSamples);  // Instrument on a drum name: the sounds menu, with "+ drum voice"
        auto pickLabel = [&](const char* l) {
            for (int i = 0; i < (int)e5.menu().size(); i++)
                if (!strcmp(e5.menu()[i].label.c_str(), l)) {
                    e5.selectMenu(i);
                    e5.act(Action::Confirm);
                    return true;
                }
            return false;
        };
        EXPECT(e5.menuOpen() && pickLabel(kDrumVoiceLabel), "+ drum voice offered");
        EXPECT(fileOf(e5).find("m3 $ stack [drum \"sn ch\",\n    drum \"ch\"] # s \"dbi\"") != std::string::npos,
               "a stack of two voices, one per line: %s", fileOf(e5).c_str());
        EXPECT(e5.cursorInstrument() == 2, "cursor on the new voice (%d)", e5.cursorInstrument());
        e5.enterInstrument(0);  // the new voice plays bd
        e5.cursorToSoundPattern(1);
        e5.act(Action::MenuSamples);
        EXPECT(e5.menuOpen() && pickLabel(kDrumVoiceLabel), "+ drum voice again");
        EXPECT(fileOf(e5).find("m3 $ stack [drum \"sn ch\",\n    drum \"bd\",\n    drum \"sn\"] # s \"dbi\"") !=
                   std::string::npos,
               "a third voice: %s", fileOf(e5).c_str());
        const std::string f0 = fileOf(e5);
        e5.act(Action::NextSounds);  // after the last voice: the device
        EXPECT(!strcmp(e5.padSound(1), "tanzbar"), "next after the last voice: s pattern");
        e5.act(Action::NextSounds);
        EXPECT(e5.cursorInstrument() == 1, "then the first voice (sn)");
        e5.act(Action::NextSounds);
        EXPECT(e5.cursorInstrument() == 0, "the second voice (bd)");
        // two-channel devices: Note on its block goes to n1, again to n2
        // (adding them); the # menu offers n1 / n2 only there
        {
            const char* mono = "m6 $ n1 \"0\" # s \"mono\"\n";
            Label erm;
            EXPECT(e5.loadText(mono, (int)strlen(mono), erm), "mono: %s", erm.c_str());
            e5.gotoSlot(13);
            e5.act(Action::JumpNotes);
            EXPECT(fileOf(e5) == mono, "Note on n1 exists: no edit (%s)", fileOf(e5).c_str());
            e5.act(Action::JumpNotes);
            EXPECT(fileOf(e5) == "m6 $ n1 \"0\" # s \"mono\" # n2 \"0\"\n", "Note again: n2 added: %s",
                   fileOf(e5).c_str());
            e5.act(Action::JumpNotes);
            e5.act(Action::JumpNotes);
            EXPECT(fileOf(e5) == "m6 $ n1 \"0\" # s \"mono\" # n2 \"0\"\n", "and round, no more edits");
            e5.act(Action::MenuControls);
            const std::vector<std::string> cm = labels(e5);
            EXPECT(std::find(cm.begin(), cm.end(), "# n2 \"0 7\"") != cm.end(), "# n2 offered on the mono block");
            e5.act(Action::Cancel);
            e5.gotoSlot(10);
            e5.act(Action::MenuControls);
            const std::vector<std::string> cd = labels(e5);
            EXPECT(std::find(cd.begin(), cd.end(), "# n2 \"0 7\"") == cd.end(), "no n2 on the drum block");
            e5.act(Action::Cancel);
            const std::string back = f0;
            EXPECT(e5.loadText(back.c_str(), (int)back.size(), erm), "reload");
        }
        // the file keeps one voice per line
        Label er2;
        const std::string f = fileOf(e5);
        EXPECT(e5.loadText(f.c_str(), (int)f.size(), er2) && fileOf(e5) == f, "voices per line survive a reload");
        e5.act(Action::MenuFx);
        EXPECT(e5.menuOpen(), "fx on a drum block");
        e5.act(Action::Cancel);
        libClearDeviceParams();
        e5.setIdentities(nullptr);
    }

    // a block started on an empty slot and then cancelled / undone leaves no
    // block without code (Editor12: "d12" alone, evaluate -> device hang)
    {
        const std::string before = fileOf(eager);
        eager.gotoSlot(11);
        eager.act(Action::Replace);  // ensureBlock + the replace menu
        EXPECT(eager.menuOpen(), "replace menu on an empty slot");
        eager.act(Action::Cancel);
        EXPECT(fileOf(eager) == before && !eager.prog().block[11], "cancel: no empty block left");
        eager.act(Action::JumpNotes);  // starts m4 $ n "0" (slot 11)
        EXPECT(fileOf(eager).find("m4 $ n") != std::string::npos, "Note started m4");
        eager.act(Action::Undo);
        EXPECT(fileOf(eager) == before && !eager.prog().block[11], "undo: no empty block left");
        eager.act(Action::Evaluate);
        EXPECT(eager.messageIsError(), "evaluate on the empty slot: %s", eager.message().c_str());
        eager.act(Action::JumpNotes);  // and it starts again
        EXPECT(fileOf(eager).find("m4 $ n") != std::string::npos, "Note starts m4 again");
        eager.act(Action::Undo);
    }

    // Sample Loader (with Shift too) opens the stock loader: not the editor's
    EXPECT(!press(eager, Control::SmpLoad, false), "Sample Loader: the stock loader");
    EXPECT(!press(eager, Control::SmpLoad, true), "Shift+Sample Loader: the stock loader");

    // jog(n): a fast spin folded into one edit (device: one per main-loop pass)
    {
        static Program pj;
        static Checkpoint cj;
        static uint8_t uj[16 * 1024];
        static Editor ej(pj, cj, uj, (int)sizeof uj);
        const char* f = "d1 $ s \"bd\" # gain 1\n";
        Label er;
        ej.loadText(f, (int)strlen(f), er);
        ej.gotoSlot(0);
        ej.act(Action::Home);
        ej.act(Action::Right);  // the # expression
        ej.act(Action::Down);   // s "bd"
        ej.act(Action::Right);  // gain 1
        ej.act(Action::Down);   // gain
        ej.act(Action::Right);  // 1
        ej.jog(4, false);  // gain: 0.05 a detent (UI v3 B1)
        EXPECT(fileOf(ej).find("gain 1.2") != std::string::npos, "jog(4): %s", fileOf(ej).c_str());
        ej.act(Action::Undo);
        EXPECT(fileOf(ej).find("gain 1") != std::string::npos, "one undo step: %s", fileOf(ej).c_str());
    }

    // jog steps by meaning (UI v3 B1): the number's owner decides
    {
        static Program pb;
        static Checkpoint cb;
        static uint8_t ub[32 * 1024];
        static Editor eb(pb, cb, ub, (int)sizeof ub);
        struct Case {
            const char* code;
            int detents;
            bool fast;
            const char* want;
        } cases[] = {
            {"gain 1", -4, false, "gain 0.8"},
            {"pan 0.5", 20, false, "pan 1"},  // clamped to 0 .. 1
            {"cutoff 1000", 1, false, "cutoff 1059"},
            {"cutoff 1000", 1, true, "cutoff 2000"},
            {"speed 1", 3, false, "speed 1.3"},
            {"crush 4", -10, false, "crush 1"},
        };
        for (const Case& c : cases) {
            char f[128];
            snprintf(f, sizeof f, "d1 $ s \"bd\" # %s\n", c.code);
            Label er;
            eb.loadText(f, (int)strlen(f), er);
            eb.gotoSlot(0);
            eb.act(Action::Home);
            eb.act(Action::Right);
            eb.act(Action::Down);
            eb.act(Action::Right);
            eb.act(Action::Down);
            eb.act(Action::Right);  // the control's value
            eb.jog(c.detents, c.fast);
            EXPECT(fileOf(eb).find(c.want) != std::string::npos, "%s %+d%s -> %s", c.code, c.detents,
                   c.fast ? " (fast)" : "", fileOf(eb).c_str());
        }
        const char* f2 = "d1 $ fast 2 $ s \"bd\"\n";
        Label er;
        eb.loadText(f2, (int)strlen(f2), er);
        eb.gotoSlot(0);
        eb.act(Action::Home);
        eb.act(Action::Right);
        eb.act(Action::Down);
        eb.act(Action::Right);  // the 2
        eb.jog(1, false);
        EXPECT(fileOf(eb).find("fast 3") != std::string::npos, "fast ladder up: %s", fileOf(eb).c_str());
        eb.jog(-2, false);
        EXPECT(fileOf(eb).find("fast 1.5") != std::string::npos, "fast ladder down: %s", fileOf(eb).c_str());

        // UI v3 B2: after `# gain` from the FX2 menu the cursor is on its value
        eb.act(Action::Home);
        eb.act(Action::Right);  // the whole expression
        eb.act(Action::MenuFx);
        int gi = -1;
        for (int i = 0; i < eb.menu().size(); i++)
            if (!strcmp(eb.menu()[i].label.c_str(), "# gain 1")) gi = i;
        EXPECT(gi >= 0, "FX menu has # gain 1");
        if (gi >= 0) {
            eb.selectMenu(gi);
            eb.act(Action::Confirm);
            eb.jog(-2, false);
            EXPECT(fileOf(eb).find("# gain 0.9") != std::string::npos, "cursor on the new value: %s",
                   fileOf(eb).c_str());
        }
    }

    // UI v3 A3: a fully checked lazy menu, reopened at the same place with no
    // edit in between, needs no checking; after an edit it's checked again
    {
        static Program pm;
        static Checkpoint cm;
        static uint8_t um[32 * 1024];
        static Editor em(pm, cm, um, (int)sizeof um);
        em.setLazyMenus(true);
        Label er;
        em.loadText(kFile, (int)strlen(kFile), er);
        em.gotoSlot(0);
        em.act(Action::Home);
        em.act(Action::Right);
        em.act(Action::Replace);
        while (em.checkMenu(5) > 0) {}
        const std::vector<std::string> first = labels(em);
        em.act(Action::Cancel);
        em.act(Action::Replace);
        EXPECT(em.menuOpen() && em.checkMenu(0) == 0, "reopened: nothing left to check");
        EXPECT(labels(em) == first, "reopened: the same %zu items", first.size());
        em.act(Action::Cancel);
        em.act(Action::Down);
        em.act(Action::WheelUp);  // an edit that keeps every type
        em.act(Action::Up);
        em.act(Action::Replace);
        EXPECT(em.menuOpen() && em.checkMenu(0) == 0, "after an edit keeping the types: the same context, reused");
        const std::vector<std::string> reused = labels(em);
        em.act(Action::Cancel);
        // ... and it is what a full check gives there (an eager editor, same code)
        {
            static Program pq;
            static Checkpoint cq;
            static uint8_t uq[32 * 1024];
            static Editor eq(pq, cq, uq, (int)sizeof uq);
            static char text[8192];
            em.fileText(text, sizeof text);
            eq.loadText(text, (int)strlen(text), er);
            eq.gotoSlot(0);
            eq.act(Action::Home);
            eq.act(Action::Right);
            eq.act(Action::Replace);
            EXPECT(labels(eq) == reused, "reused menu = a full check (%zu vs %zu items)", labels(eq).size(),
                   reused.size());
            eq.act(Action::Cancel);
        }
        em.act(Action::Down);  // a different context (a number argument): checked
        em.act(Action::Replace);
        EXPECT(em.menuOpen() && em.checkMenu(0) > 0, "another type context: checked");
        em.act(Action::Cancel);
    }

    // menus cached by type context (RC24): at every cursor stop of the
    // example code, a cached (lazy) menu has exactly the items a full check
    // gives; reuse across places must never change a menu
    {
        static Program pl, pe;
        static Checkpoint cl, ce;
        static uint8_t ul[32 * 1024], ue[32 * 1024];
        static Editor lz(pl, cl, ul, (int)sizeof ul), eg(pe, ce, ue, (int)sizeof ue);
        static char text[16384];
        FILE* fp = fopen("proto/example.tidal", "rb");
        const int len = fp ? (int)fread(text, 1, sizeof text - 1, fp) : 0;
        if (fp) fclose(fp);
        text[len] = 0;
        Label er;
        lz.setLazyMenus(true);
        lz.loadText(text, len, er);
        eg.loadText(text, len, er);
        lz.setCursorMode(true);
        eg.setCursorMode(true);
        int checked = 0, reused = 0, bad = 0;
        const Action menus[] = {Action::MenuModifiers, Action::MenuFx, Action::Struct2, Action::Replace};
        for (int slot : {0, 1, 2, 8}) {
            lz.gotoSlot(slot);
            eg.gotoSlot(slot);
            for (int step = 0; step < 40; step++) {
                for (Action m : menus) {
                    lz.act(m);
                    eg.act(m);
                    bool wasReused = false;
                    if (lz.menuOpen()) {
                        wasReused = lz.checkMenu(0) == 0;
                        if (wasReused) reused++;
                        while (lz.checkMenu(8) > 0) {}
                        checked++;
                    }
                    if (lz.menuOpen() != eg.menuOpen() || (lz.menuOpen() && labels(lz) != labels(eg))) {
                        if (bad++ < 1) {
                            printf("  menu mismatch in d%d step %d action %s at %s: open %d/%d, %zu vs %zu items (%s)\n",
                                   slot + 1, step, actionName(m), eg.cursorInfo().c_str(), lz.menuOpen(), eg.menuOpen(),
                                   labels(lz).size(), labels(eg).size(), lz.menuTitle().c_str());
                            for (auto& l : labels(lz)) printf("    lazy: %s\n", l.c_str());
                            for (auto& l : labels(eg)) printf("    eager: %s\n", l.c_str());
                            printf("    lazy at: %s (slot %d, empty row %d) / eager at: %s (slot %d, empty row %d)\n", lz.cursorInfo().c_str(), lz.slot(), lz.emptyRowIndex(), eg.cursorInfo().c_str(), eg.slot(), eg.emptyRowIndex());
                            printf("    lazy msg: %s / eager msg: %s\n", lz.message().c_str(), eg.message().c_str());
                            static char fa[8192], fb[8192];
                            lz.fileText(fa, sizeof fa);
                            eg.fileText(fb, sizeof fb);
                            printf("    files %s, from the cache: %d\n", strcmp(fa, fb) ? "DIFFER" : "same", (int)wasReused);
                        }
                    }
                    if (lz.menuOpen()) lz.act(Action::Cancel);
                    if (eg.menuOpen()) eg.act(Action::Cancel);
                }
                lz.act(Action::Right);
                eg.act(Action::Right);
            }
        }
        EXPECT(bad == 0, "cached menus = full checks at every stop (%d menus, %d reused, %d mismatches)", checked,
               reused, bad);
        EXPECT(reused > checked / 4, "type contexts repeat: %d of %d menus reused", reused, checked);
    }

    // UI v3 C: the evaluate flash: green when accepted, red when refused,
    // starting at the next pollHighlights and over after kFlashSeconds
    {
        static Program pf;
        static Checkpoint cf;
        static uint8_t uf[16 * 1024];
        static Editor ef(pf, cf, uf, (int)sizeof uf);
        RecOutput of;
        ef.setOutput(&of);
        const char* f = "d1 $ s \"bd\"\n\nd2 $ chop 2 $ s \"hh\"\n";  // chop: refused in Tracker mode
        Label er;
        ef.loadText(f, (int)strlen(f), er);
        ef.gotoSlot(0);
        ef.act(Action::Evaluate);
        EXPECT(!ef.flashOn(1.0), "the flash waits for the poll");
        EXPECT(ef.pollHighlights(1.0) && ef.flashOn(1.05) && ef.flashOk() && ef.flashBlock() == ef.prog().block[0],
               "green flash on d1");
        EXPECT(!ef.flashOn(1.0 + Editor::kFlashSeconds + 0.01) && ef.pollHighlights(1.2), "over (a redraw)");
        ef.gotoSlot(1);
        ef.act(Action::Evaluate);  // chop: Tracker mode refuses it
        ef.pollHighlights(2.0);
        EXPECT(ef.flashOn(2.01) && !ef.flashOk(), "red flash on a refused block (%s)", ef.message().c_str());
    }

    // UI v3 D: cursor mode. Left / Right visit every token once and come
    // back the same way; Up / Down go by line, then to the blocks around;
    // Delete / Backspace / Insert act by token
    {
        static Program pc;
        static Checkpoint cc;
        static uint8_t uc[64 * 1024];
        static Editor ec(pc, cc, uc, (int)sizeof uc);
        RecOutput oc;
        ec.setOutput(&oc);
        Label er;
        auto load = [&](const char* f) {
            EXPECT(ec.loadText(f, (int)strlen(f), er), "load: %s", er.c_str());
            ec.setCursorMode(true);
            ec.gotoSlot(0);
        };
        load(kFile);
        EXPECT(ec.cursorMode() && ec.prog().at(ec.cursor()).kind == Kind::Fn, "cursor mode: d1 starts on `every`");
        for (int i = 0; i < 4; i++) ec.act(Action::Left);
        EXPECT(ec.cursor() == ec.prog().block[0], "Left stops at the block's top");
        struct St {
            uint16_t n;
            bool op;
        };
        std::vector<St> fwd;
        for (int i = 0; i < 40; i++) {
            fwd.push_back({ec.cursor(), ec.onOperator()});
            ec.act(Action::Right);
            if (ec.cursor() == fwd.back().n && ec.onOperator() == fwd.back().op) break;
        }
        // d1 $ every 4 (fast 2) $ s " bd * 2 [ ~ sd ] bd sd " # gain 1, and the gaps
        // between steps (5 outside the brackets, 3 inside)
        EXPECT(fwd.size() == 32, "d1 has 21 tokens, 8 gaps and 3 bars (the pattern, $, #), walked %d", (int)fwd.size());
        int ops = 0;
        for (const St& x : fwd) ops += x.op;
        EXPECT(ops == 2, "two symbols ($ and #): %d", ops);
        bool same = true;
        for (int i = (int)fwd.size() - 1; i >= 0; i--) {
            same = same && ec.cursor() == fwd[i].n && ec.onOperator() == fwd[i].op;
            ec.act(Action::Left);
        }
        EXPECT(same, "Left walks the same tokens back");
        EXPECT(ec.slot() == 0, "Left / Right stay in the block");

        load("d1 $ s \"bd\"\n    # gain 1\n\nd2 $ s \"hh\"\n");
        ec.act(Action::Down);  // `s` (line 0) -> line 1: `#`
        EXPECT(ec.slot() == 0 && ec.onOperator(), "Down: the next line (%s)", ec.cursorInfo().c_str());
        ec.act(Action::Down);
        EXPECT(ec.slot() == 1, "Down from the last line: the next block");
        ec.act(Action::Up);
        EXPECT(ec.slot() == 0 && ec.onOperator(), "Up: the block above, its last line (%s)", ec.cursorInfo().c_str());
        ec.act(Action::Up);
        ec.act(Action::Up);
        EXPECT(ec.slot() == 0 && ec.prog().at(ec.cursor()).kind == Kind::Block, "Up: line 0's top");

        load(kFile);
        for (int i = 0; i < 28; i++) ec.act(Action::Right);  // `gain`
        ec.act(Action::Delete);
        EXPECT(fileOf(ec).find("bd sd\" # gain") == std::string::npos && fileOf(ec).find("d1 $ every") != std::string::npos,
               "Delete on a control's name: `# gain 1` goes\n%s", fileOf(ec).c_str());
        ec.gotoSlot(0);
        for (int i = 0; i < 13; i++) ec.act(Action::Right);  // `[`
        ec.act(Action::Delete);
        EXPECT(fileOf(ec).find("\"bd*2 ~ sd bd sd\"") != std::string::npos, "Delete on `[`: the brackets go\n%s",
               fileOf(ec).c_str());
        ec.act(Action::Backspace);  // the token before `~` is `2` (of bd*2): a number can't be a rest
        ec.act(Action::Undo);
        ec.act(Action::Undo);
        ec.act(Action::Undo);
        EXPECT(fileOf(ec) == fileOf(eager) || fileOf(ec).find("[~ sd] bd sd\" # gain 1") != std::string::npos,
               "undone\n%s", fileOf(ec).c_str());
        ec.gotoSlot(0);
        ec.act(Action::Insert);  // on `every`: the $ functions
        EXPECT(ec.menuOpen(), "Insert on a function name opens the $ menu");
        ec.act(Action::Cancel);
        for (int i = 0; i < 29; i++) ec.act(Action::Right);  // `1` of gain 1
        ec.act(Action::Insert);
        EXPECT(ec.menuOpen(), "Insert behind a pattern opens the # menu");
        ec.act(Action::Cancel);
        // the gaps: Insert copies the step before, Delete acts on the step after
        load(kFile);
        for (int i = 0; i < 8; i++) ec.act(Action::Right);  // from `every`: the gap before `bd*2`
        EXPECT(ec.gapSeq() && ec.gapPos() == 0, "a gap stop before the first step");
        ec.act(Action::Delete);  // bd -> ~
        EXPECT(fileOf(ec).find("\"~*2 [~ sd]") != std::string::npos, "Delete at a gap: the step after\n%s",
               fileOf(ec).c_str());
        ec.act(Action::Undo);
        ec.gotoSlot(0);
        for (int i = 0; i < 12; i++) ec.act(Action::Right);  // the gap after `bd*2`
        ec.act(Action::Insert);
        EXPECT(fileOf(ec).find("\"bd*2 bd*2 [~ sd]") != std::string::npos, "Insert at a gap: a copy\n%s",
               fileOf(ec).c_str());
        ec.act(Action::ToggleCursorMode);
        EXPECT(!ec.cursorMode(), "Rec: tree mode");
        ec.act(Action::ToggleCursorMode);
        // the bars before `$` and `#` (RC17 notes): Insert adds there, Delete unwraps
        load(kFile);
        for (int i = 0; i < 4; i++) ec.act(Action::Right);  // every 4 fast 2 | $
        EXPECT(std::string(ec.cursorInfo().c_str()).find("before $") == 0, "a stop before $ (%s)", ec.cursorInfo().c_str());
        ec.act(Action::Delete);
        EXPECT(fileOf(ec).find("d1 $ s \"bd*2") != std::string::npos, "Delete there unwraps the $\n%s", fileOf(ec).c_str());
        ec.act(Action::Undo);
    }

    // layering functions add `# voices N` to sample blocks (user, after RC15)
    {
        static Program pv;
        static Checkpoint cv;
        static uint8_t uv[64 * 1024];
        static Editor ev(pv, cv, uv, (int)sizeof uv);
        RecOutput ov;
        ev.setOutput(&ov);
        Label er;
        auto wrapWith = [&](const char* file, int slot, const char* prefix) {
            ev.loadText(file, (int)strlen(file), er);
            ev.gotoSlot(slot);
            ev.act(Action::Home);
            ev.act(Action::Right);  // into the block: its pattern
            ev.act(Action::MenuModifiers);
            int pick = -1;
            for (int i = 0; i < (int)ev.menu().size() && pick < 0; i++)
                if (!strncmp(ev.menu()[i].label.c_str(), prefix, strlen(prefix))) pick = i;
            if (pick < 0) {
                ev.act(Action::Cancel);
                return std::string("(no item ") + prefix + ") open " + std::to_string(ev.menuOpen()) + " n " +
                       std::to_string(ev.menu().size()) + " msg " + ev.message().c_str() + " first " +
                       (ev.menu().size() ? ev.menu()[0].label.c_str() : "");
            }
            ev.selectMenu(pick);
            ev.act(Action::Confirm);
            return fileOf(ev);
        };
        std::string f = wrapWith("d1 $ s \"bd sd\"\n", 0, "jux rev");
        EXPECT(f.find("jux rev $ s \"bd sd\" # voices 2") != std::string::npos ||
                   f.find("(jux rev $ s \"bd sd\") # voices 2") != std::string::npos,
               "jux adds # voices 2\n%s", f.c_str());
        f = wrapWith("d1 $ s \"bd sd\"\n", 0, "off 0.25");
        EXPECT(f.find("# voices 2") != std::string::npos, "off adds # voices 2\n%s", f.c_str());
        f = wrapWith("d1 $ s \"bd sd\"\n", 0, "stut 3");
        EXPECT(f.find("# voices 3") != std::string::npos, "stut 3 adds # voices 3\n%s", f.c_str());
        f = wrapWith("d1 $ s \"bd sd\" # voices 1\n", 0, "rev $");
        EXPECT(f.find("voices 1") != std::string::npos, "no layering: a voices 1 stays\n%s", f.c_str());
        f = wrapWith("d1 $ s \"bd sd\" # voices 1\n", 0, "superimpose");
        EXPECT(f.find("voices 2") != std::string::npos && f.find("voices 1") == std::string::npos,
               "superimpose raises voices 1 to 2\n%s", f.c_str());
        f = wrapWith("d9 $ n \"0 4\"\n", 8, "jux rev");
        EXPECT(f.find("voices") == std::string::npos, "MIDI blocks: no voices\n%s", f.c_str());
    }

    // the function jog (user, after RC21: jogging on `rev` dropped audio):
    // the fitting functions are worked out once per spot, not per detent
    {
        static Program pj2;
        static Checkpoint cj2;
        static uint8_t uj2[64 * 1024];
        static Editor ej2(pj2, cj2, uj2, (int)sizeof uj2);
        RecOutput oj2;
        ej2.setOutput(&oj2);
        const char* f = "d6 $ every' 10 9 (jux rev) $ every' 4 3 (slow \"[1 4]\") $ n \"0 1\" # s \"x\"\n";
        Label er;
        ej2.loadText(f, (int)strlen(f), er);
        ej2.setCursorMode(true);
        ej2.gotoSlot(5);
        for (int i = 0; i < 4; i++) ej2.act(Action::Right);  // every' 10 9 jux | rev
        EXPECT(ej2.prog().at(ej2.cursor()).kind == Kind::Fn && !strcmp(lib((int)ej2.prog().at(ej2.cursor()).a).name, "rev"),
               "on rev (%s)", ej2.cursorInfo().c_str());
        ej2.act(Action::WheelUp);
        const int first = jogFitTrials();
        EXPECT(first > 0 && first < 60, "first detent: %d trial checks (not one per library entry)", first);
        int later = 0;
        for (int i = 0; i < 10; i++) {
            ej2.act(Action::WheelUp);
            later += jogFitTrials() == first ? 0 : 1;  // the list wasn't rebuilt
        }
        EXPECT(later == 0, "later detents reuse the list");
        ej2.jog(5, false);
        EXPECT(!ej2.messageIsError() && fileOf(ej2).find("jux rev)") == std::string::npos, "5 detents in one edit: %s",
               ej2.message().c_str());
    }

    // Up / Down by the rows the code view wraps a block into (user
    // 2026-11-27: Down skipped a wrapped row and went to the next block)
    {
        static Program pw;
        static Checkpoint cw;
        static uint8_t uw[64 * 1024];
        static Editor ew(pw, cw, uw, (int)sizeof uw);
        const char* f = "d1 $ every 4 rev $ n \"0 1 2 3 4 5 6 7 8 9\" # s \"x\"\n\nd2 $ s \"bd\"\n";
        Label er;
        ew.loadText(f, (int)strlen(f), er);
        ew.setCursorMode(true);
        ew.setWrapCols(30);  // "d1 $ every 4 rev $ n "0 1 2 3" | 4 5 6 7 8 9" # s "x"
        ew.gotoSlot(0);
        const uint16_t first = ew.cursor();
        ew.act(Action::Down);
        EXPECT(ew.slot() == 0 && ew.prog().at(ew.cursor()).kind == Kind::MNum, "Down: the wrapped row (%s)",
               ew.cursorInfo().c_str());
        ew.act(Action::Down);
        EXPECT(ew.slot() == 1, "Down from the last row: d2 (slot %d)", ew.slot());
        ew.act(Action::Up);
        ew.act(Action::Up);
        EXPECT(ew.slot() == 0 && ew.cursor() == first, "Up, Up: back on the first row (%s)", ew.cursorInfo().c_str());
        ew.setWrapCols(0);
        ew.gotoSlot(0);
        ew.act(Action::Down);
        EXPECT(ew.slot() == 1, "no wrapping: Down goes to d2 (slot %d)", ew.slot());
    }

    // the control mapping (editor/controls.*), shared with the device
    Control c;
    EXPECT(ctlFromId("pad13", c) && c == padCtl(12), "pad13");
    EXPECT(ctlFromId("s1", c) && c == Control::Screen0, "s1");
    EXPECT(!ctlFromId("pad49", c) && !ctlFromId("nope", c), "bad ids refused");
    EXPECT(!strcmp(ctlName(padCtl(47)), "Pad 48") && !strcmp(ctlId(Control::Fx1), "fx1"), "names");
    Command k = controlCommand(eager, Control::Play, false);  // RC14: Play evaluates, Pattern is the mute modifier
    EXPECT(k.type == Command::Act && k.action == Action::Evaluate && k.label == "Evaluate", "Play: %s",
           k.label.c_str());
    k = controlCommand(eager, Control::Screen7, true);
    EXPECT(k.type == Command::Act && k.action == Action::Undo, "Shift+Screen 8: Undo (%s)", k.label.c_str());
    k = controlCommand(eager, padCtl(1), true);  // Shift + pad 2 = d2
    EXPECT(k.type == Command::Slot && k.slot == 1 && k.label == "d2", "Shift+pad2: %s", k.label.c_str());
    EXPECT(press(eager, padCtl(2), true) && eager.slot() == 2, "pressing Shift+pad3 selects d3");

    // scrolling (UI notes 2026-11-22): down, the page follows the cursor at
    // the bottom; back up, the cursor moves through the blocks on screen
    // and the page scrolls only once the current block reaches the top
    {
        static Program sp;
        static Checkpoint sc;
        static uint8_t su[64 * 1024];
        static Editor se(sp, sc, su, (int)sizeof su);
        static CodeScreen scr;
        static LayoutScratch scratch;
        std::string text;
        for (int i = 1; i <= 8; i++) text += "d" + std::to_string(i) + " $ s \"bd\"\n\n";
        EXPECT(se.loadText(text.c_str(), (int)text.size(), err), "scroll file: %s", err.c_str());
        se.setCursorMode(true);
        se.gotoSlot(0);
        const CodeGeometry g{96, 10, 2, 50};  // 12 px per block: 4 whole blocks fit
        auto layout = [&]() {
            layoutCode(se, 0, g, scr, scratch);
            // the streams go on while a page is laid out and while edits are tried
            static int pauses;
            pauses = 0;
            betweenWork = [] { pauses++; };
            layoutCode(se, 0, g, scr, scratch);
            EXPECT(pauses > 0, "no pause in the layout");
            betweenWork = nullptr;
            return (int)scr.scroll;
        };
        auto boxTop = [&]() { return scr.box.on ? (int)scr.box.y : -1; };
        EXPECT(layout() == 0, "top: no scroll");
        std::vector<int> down;
        for (int i = 1; i < 8; i++) {
            se.act(Action::BlockDown);
            down.push_back(layout());
        }
        EXPECT(down == std::vector<int>({0, 0, 0, 8, 20, 32, 44}), "down: %d %d %d %d %d %d %d", down[0], down[1],
               down[2], down[3], down[4], down[5], down[6]);
        // d8 at the bottom; up through d7, d6, d5 (on screen): no scroll
        for (int i = 0; i < 3; i++) {
            se.act(Action::BlockUp);
            EXPECT(layout() == 44, "up %d: the page stays (scroll %d)", i + 1, (int)scr.scroll);
        }
        EXPECT(boxTop() == 4, "d5 near the top (box at %d)", boxTop());
        se.act(Action::BlockUp);  // d4: above the screen, the page scrolls to it
        EXPECT(layout() == 36 && boxTop() == 0, "d4 at the top: scroll %d, box %d", (int)scr.scroll, boxTop());
        for (int i = 0; i < 3; i++) se.act(Action::BlockUp);
        EXPECT(layout() == 0, "d1: back at the top (scroll %d)", (int)scr.scroll);
        se.act(Action::BlockDown);  // and down again: no scroll until the bottom
        EXPECT(layout() == 0, "down from the top: the page stays (scroll %d)", (int)scr.scroll);

        // wrapped blocks: a step of the cursor scrolls one row at most, and
        // the cursor's row always shows
        text = "-- drums\nd1 $ every 4 rev $ n \"0 1 2 3 4 5 6 7 0 1 2 3 4 5 6 7\" # s \"bd\" # gain 1 # pan 0.5 # room 0.2\n\n"
               "d2 $ n \"0 1 2 3 4 5 6 7 0 1 2 3 4 5 6 7\" # s \"bd\" # gain 1 # pan 0.5 # room 0.2 # cut 1\n\nd3 $ s \"bd\"\n";
        EXPECT(se.loadText(text.c_str(), (int)text.size(), err), "wrapped file: %s", err.c_str());
        const CodeGeometry w{24, 10, 2, 50};
        se.setWrapCols(w.cols);
        auto cursorShows = [&]() {
            for (int i = 0; i < scr.n; i++)
                for (int k = 0; k < scr.line[i].n; k++)
                    if (scr.line[i].cell[k].flags & (kCellSel | kCellGap)) return scr.line[i].y >= 0 && scr.line[i].y + w.lineH <= w.areaH;
            return false;
        };
        for (int mode = 0; mode < 2; mode++) {
            se.setCursorMode(mode == 0);
            se.gotoSlot(0);
            layoutCode(se, 0, w, scr, scratch);
            int last = scr.scroll, most = 0;
            for (int i = 0; i < 80; i++) {
                se.act(mode ? (i < 40 ? Action::Right : Action::Left) : i < 40 ? Action::Down : Action::Up);
                layoutCode(se, 0, w, scr, scratch);
                const int by = scr.scroll > last ? scr.scroll - last : last - scr.scroll;
                if (by > most) most = by;
                if (!mode) EXPECT(by <= w.lineH + w.blockGap + w.lineH * (scr.scroll == 0), "step %d scrolls %d px", i, by);
                EXPECT(cursorShows(), "mode %d step %d: the cursor is out of view (scroll %d)", mode, i, (int)scr.scroll);
                last = scr.scroll;
            }
            EXPECT(mode || (most > 0 && last == 0), "scrolled by %d, back to %d", most, last);
        }
        se.setCursorMode(true);
        se.gotoSlot(0);
        layoutCode(se, 0, w, scr, scratch);
        se.gotoSlot(2);  // a jump: all of d3
        layoutCode(se, 0, w, scr, scratch);
        EXPECT(scr.box.on && scr.box.y >= 0 && scr.box.y + 10 <= 50, "jump to d3: box %d", (int)scr.box.y);
        se.gotoSlot(6);  // an empty slot: its line shows
        layoutCode(se, 0, w, scr, scratch);
        EXPECT(scr.box.on && scr.box.y >= 0 && scr.box.y + 10 <= 50, "empty d7: box %d", (int)scr.box.y);
        se.setWrapCols(0);
    }
}

// Block templates (templates.h): Templates.txt, project overrides, {N}, the
// Shift+Instrument menu on an empty slot
void testTemplates(int& pass, int& fail) {
    static TemplateSet ts;
    ts.clear();
    TemplateError te;
    const char* shared =
        "-- four on the floor\n"
        "d1 $ s \"{1}*4\" # gain 0.9\n"
        "\n"
        "-- hats\n"
        "d2 $ s \"{2}*8\"\n"
        "\n"
        "-- needs pad 9\n"
        "d1 $ s \"{9}\"\n"
        "\n"
        "-- groove\n"
        "m1 $ stack [n \"0 ~ 0 ~\",\n"
        "  n \"~ 3\"] # s \"{1}\"\n";
    EXPECT(ts.load(shared, (int)strlen(shared), te), "shared templates: %d %s", te.line, te.msg);
    EXPECT(ts.count() == 4 && ts.midi(3) && !ts.midi(0), "4 templates, the last MIDI");
    EXPECT(!strcmp(ts.code(0), "s \"{1}*4\" # gain 0.9"), "code after dN $: %s", ts.code(0));
    {  // `--` lines above the name are comments (a file header)
        const char* hdr = "-- My templates\n-- for the rig\n\n-- note\n-- kick\nd1 $ s \"{1}\"\n";
        static TemplateSet t4;
        t4.clear();
        EXPECT(t4.load(hdr, (int)strlen(hdr), te) && t4.count() == 1 && !strcmp(t4.name(0), "kick"),
               "header comments: %d %s", t4.count(), t4.count() ? t4.name(0) : te.msg);
    }
    {  // a leading comma (Haskell style) keeps the line break too
        const char* lead = "-- lead\nm2 $ stack [n \"0\"\n  , n \"3\"]\n";
        static TemplateSet t3;
        t3.clear();
        EXPECT(t3.load(lead, (int)strlen(lead), te) && t3.count() == 1, "leading comma loads");
    }
    const char* project = "-- hats\nd9 $ n \"0\" # s \"{1}\"\n-- hats\nd3 $ s \"{2}*16\"\n";
    EXPECT(ts.load(project, (int)strlen(project), te, true), "project templates: %s", te.msg);
    EXPECT(ts.count() == 5 && !strcmp(ts.code(1), "s \"{2}*16\"") && ts.fromProject(1),
           "a project template replaces the shared one of its name and kind (%d)", ts.count());
    const char* bad = "d1 $ s \"bd\"\n-- x\nd1 s \"bd\"\n-- y\nd17 $ s \"bd\"\n-- ok\nd1 $ s \"sd\"\n";
    TemplateSet& t2 = *new TemplateSet;
    t2.clear();
    EXPECT(!t2.load(bad, (int)strlen(bad), te) && te.line == 1 && t2.count() == 1,
           "errors: line %d (%s), %d loaded", te.line, te.msg, t2.count());
    delete &t2;

    static Program p;
    static Checkpoint c;
    static uint8_t u[64 * 1024];
    static Editor e(p, c, u, (int)sizeof u);
    Label er;
    EXPECT(e.loadText("", 0, er), "load: %s", er.c_str());
    e.gotoSlot(0);
    e.act(Action::MenuTemplates);
    EXPECT(e.messageIsError() && strstr(e.message().c_str(), "no templates"), "none set: %s", e.message().c_str());
    e.setTemplates(&ts);
    e.setInstrument(0, "kick");
    e.setInstrument(1, "hat");
    e.setInstrument(8, "");
    EXPECT(e.onEmptySlot(), "on the empty d1");
    Control ctl;
    bool sh;
    EXPECT(controlFor(e, Action::MenuTemplates, ctl, sh) && ctl == Control::Instr && sh, "Shift+Instrument");
    e.act(Action::MenuTemplates);
    std::vector<std::string> l = labels(e);
    EXPECT(e.menuOpen() && l.size() == 2, "sample templates only, pad 9 left out (%d: %s / %s)", (int)l.size(), l.size() > 2 ? l[2].c_str() : "", e.instrument(8));
    int k = -1;
    for (int i = 0; i < (int)l.size(); i++)
        if (l[i] == "hats") k = i;
    e.selectMenu(k);
    e.act(Action::Confirm);
    EXPECT(fileOf(e) == "d1 $ s \"hat*16\"\n", "hats on d1: %s", fileOf(e).c_str());
    e.act(Action::Undo);
    EXPECT(fileOf(e) == "", "undone: %s", fileOf(e).c_str());
    e.gotoSlot(0);
    EXPECT(!e.onEmptySlot() || e.prog().block[0] == 0, "d1 empty again");

    e.gotoSlot(8);  // m1: the MIDI one, with identity 1
    e.act(Action::MenuTemplates);
    EXPECT(e.messageIsError() && strstr(e.message().c_str(), "MIDI identity 1 is empty"), "no identity: %s",
           e.message().c_str());
    e.setMidiIdentity(0, "td3");
    e.gotoSlot(8);
    e.act(Action::MenuTemplates);
    l = labels(e);
    EXPECT(l.size() == 2, "MIDI templates: %d", (int)l.size());
    for (int i = 0; i < (int)l.size(); i++)
        if (l[i] == "groove") k = i;
    e.selectMenu(k);
    e.act(Action::Confirm);
    EXPECT(!e.menuOpen() && fileOf(e) == "m1 $ stack [n \"0 ~ 0 ~\",\n    n \"~ 3\"] # s \"td3\"\n",
           "MIDI template on m1: %s / %s", fileOf(e).c_str(), e.message().c_str());
    {  // the parser: a line break before a list's comma keeps the element on its own line
        static Program p2;
        static Checkpoint c2;
        static uint8_t u2[16 * 1024];
        static Editor e2(p2, c2, u2, (int)sizeof u2);
        const char* f = "d1 $ stack [s \"bd\"\n  , s \"sn\"]\n";
        EXPECT(e2.loadText(f, (int)strlen(f), er) && fileOf(e2) == "d1 $ stack [s \"bd\",\n    s \"sn\"]\n",
               "leading comma: %s", fileOf(e2).c_str());
    }
    e.act(Action::Home);
    EXPECT(controlCommand(e, Control::Instr, true).action == Action::NextSounds, "Shift+Instrument on a block: next voice");
}

// Lets (docs/tidal_lets.md): the lets page (Shift+FX2), Play re-evaluating
// the blocks that use a let, renaming, Delete refused while used, a new let,
// the Shift+FX1 menu
void testLets(int& pass, int& fail) {
    static Program p;
    static Checkpoint c;
    static uint8_t u[64 * 1024];
    static Editor e(p, c, u, (int)sizeof u);
    RecOutput out;
    e.setOutput(&out);
    e.setInstrument(0, "kick");
    Label er;
    const char* f =
        "setcps (120/60/4)\n\n"
        "let pat = \"bd*2 sn\"\n\n"
        "let fx = room 0.3 # size 0.8\n\n"
        "d1 $ s pat # fx\n\n"
        "d2 $ s \"hh*4\"\n";
    EXPECT(e.loadText(f, (int)strlen(f), er), "load: %s", er.c_str());
    EXPECT(fileOf(e) == f, "round trip:\n%s", fileOf(e).c_str());
    e.gotoSlot(0);
    e.act(Action::Evaluate);
    e.gotoSlot(1);
    e.act(Action::Evaluate);
    out.calls.clear();

    // the lets page
    Control ctl;
    bool sh;
    EXPECT(controlFor(e, Action::LetsPage, ctl, sh) && ctl == Control::Fx2 && sh, "Shift+FX2");
    EXPECT(controlCommand(e, Control::Fx1, true).action == Action::MenuLets, "Shift+FX1");
    e.act(Action::LetsPage);
    EXPECT(e.letsPage() && e.prog().blockCount() == 2 && e.prog().block[kLetSlot] == e.prog().blockAt(0),
           "lets page: %d lets", e.prog().blockCount());
    e.act(Action::BlockUp);  // no setcps line above the lets
    EXPECT(!e.onCps() && e.letsPage(), "no setcps on the lets page");
    e.act(Action::Evaluate);  // pat: d1 uses it, d2 doesn't
    EXPECT(out.calls == std::vector<std::string>({"eval 1"}) && !e.messageIsError(), "Play on pat: %s / %s",
           out.calls.empty() ? "-" : out.calls[0].c_str(), e.message().c_str());
    e.act(Action::Delete);
    EXPECT(e.messageIsError() && strstr(e.message().c_str(), "used by d1"), "used: %s", e.message().c_str());

    // rename pat -> beat (Shift+Config)
    EXPECT(controlCommand(e, Control::Config, true).action == Action::EditComment, "Shift+Config");
    e.act(Action::EditComment);
    EXPECT(e.keyboardOpen() && !strcmp(e.kbdText().c_str(), "pat"), "keyboard: %s", e.kbdText().c_str());
    e.act(Action::KbdClear);
    for (char ch : std::string("beat")) {
        int k = 0;
        while (k < kbd::kKeys && kbd::kSmall[k] != ch) k++;
        e.kbdKey(k);
    }
    e.act(Action::KbdOk);
    EXPECT(!e.keyboardOpen() && fileOf(e).find("let beat = \"bd*2 sn\"") != std::string::npos &&
               fileOf(e).find("d1 $ s beat # fx") != std::string::npos,
           "renamed: %s\n%s", e.message().c_str(), fileOf(e).c_str());
    e.act(Action::EditComment);  // a name that is taken / a function
    e.act(Action::KbdClear);
    for (char ch : std::string("fx")) {
        int k = 0;
        while (k < kbd::kKeys && kbd::kSmall[k] != ch) k++;
        e.kbdKey(k);
    }
    e.act(Action::KbdOk);
    EXPECT(e.messageIsError() && strstr(e.message().c_str(), "already exists"), "taken: %s", e.message().c_str());
    // only letters and digits, a small letter first (1.1 notes): the rest is greyed out and refused
    e.act(Action::EditComment);
    e.act(Action::KbdClear);
    EXPECT(!e.kbdKeyOk(0) && !e.kbdKeyOk(21) && !e.kbdKeyOk(kbd::kKeySpace) && e.kbdKeyOk(11),
           "first key: 1 - space refused, q allowed");
    e.kbdKey(11);  // q
    EXPECT(e.kbdKeyOk(0) && !e.kbdKeyOk(21) && !e.kbdKeyOk(32), "then digits, not - or @");
    e.kbdKey(21);  // -
    EXPECT(e.messageIsError() && !strcmp(e.kbdText().c_str(), "q"), "- refused: %s", e.kbdText().c_str());
    e.act(Action::KbdCancel);
    e.act(Action::Undo);
    EXPECT(fileOf(e) == f, "rename undone:\n%s", fileOf(e).c_str());

    // a new let below fx: Insert on its top, then the Instrument menu
    e.act(Action::BlockDown);
    e.act(Action::Home);
    e.act(Action::Insert);
    EXPECT(e.emptyRowIndex() == 2, "placeholder below fx (%d): %s", e.emptyRowIndex(), e.message().c_str());
    e.act(Action::MenuSamples);
    std::vector<std::string> l = labels(e);
    int k = -1;
    for (int i = 0; i < (int)l.size(); i++)
        if (l[i] == "s \"kick\"") k = i;
    EXPECT(e.menuOpen() && k >= 0, "samples menu (%d items): %s", (int)l.size(), e.message().c_str());
    e.selectMenu(k);
    e.act(Action::Confirm);
    EXPECT(fileOf(e).find("let let0 = s \"kick\"\n\nd1") != std::string::npos, "let0:\n%s", fileOf(e).c_str());

    // back to the code: d1 again, setcps shown
    e.act(Action::LetsPage);
    EXPECT(!e.letsPage() && e.slot() == 1, "back on d2 (%d)", e.slot());
    e.gotoSlot(0);
    e.act(Action::Home);
    e.act(Action::Right);  // the expression
    e.act(Action::MenuLets);
    l = labels(e);
    const bool hasWrap = std::find(l.begin(), l.end(), "# let0") != l.end();
    const bool noPat = std::find(l.begin(), l.end(), "pat") == l.end();
    EXPECT(e.menuOpen() && hasWrap && noPat, "lets menu on d1's pattern: %d items", (int)l.size());
    e.act(Action::Cancel);
    // a slot pad on the lets page goes back to the code
    e.act(Action::LetsPage);
    e.gotoSlot(1);
    EXPECT(!e.letsPage() && e.slot() == 1 && !e.prog().letView(), "slot pad leaves the lets page");
    // Pattern pressed and released alone on the lets page goes back too (1.1 notes)
    e.act(Action::LetsPage);
    press(e, Control::Pattern, false);
    release(e, Control::Pattern);
    EXPECT(!e.letsPage() && !e.prog().letView(), "Pattern leaves the lets page");
    // the unused let0 can go
    e.act(Action::LetsPage);
    e.act(Action::BlockDown);
    e.act(Action::BlockDown);
    e.act(Action::Home);
    e.act(Action::Delete);
    EXPECT(!e.messageIsError() && fileOf(e).find("let0") == std::string::npos, "let0 deleted: %s",
           e.message().c_str());
    // a bare mini-notation let: one string for n and s alike (numbers stay numbers for n)
    {
        static Program p2;
        static Checkpoint c2;
        static uint8_t u2[16 * 1024];
        static Editor e2(p2, c2, u2, (int)sizeof u2);
        RecOutput o2;
        e2.setOutput(&o2);
        const char* g = "let nums = \"0 3\"\n\nd1 $ n nums\n\nd2 $ s nums\n";
        EXPECT(e2.loadText(g, (int)strlen(g), er), "n and s share a let: %s", er.c_str());
        e2.gotoSlot(0);
        e2.act(Action::Evaluate);
        e2.gotoSlot(1);
        e2.act(Action::Evaluate);
        EXPECT(o2.calls.size() == 2 && !e2.messageIsError(), "both evaluated: %s", e2.message().c_str());
        // the lets page: "" on the empty page starts a bare let, pads fill it with numbers
        e2.act(Action::LetsPage);
        e2.act(Action::BlockDown);
        e2.act(Action::Home);
        e2.act(Action::Insert);  // a new let below nums
        e2.act(Action::ToPattern);
        EXPECT(fileOf(e2).find("let let0 = \"~\"") != std::string::npos && e2.bareLetPads() == 1,
               "bare let0:\n%s\n%s", fileOf(e2).c_str(), e2.message().c_str());
        e2.enterNumber(5, false);
        EXPECT(fileOf(e2).find("let let0 = \"5\"") != std::string::npos, "pad entry:\n%s", fileOf(e2).c_str());
    }
}

// Pages (docs/tidal_pages.md): + page, switching (the lets stay, what plays
// is remembered by page), the soft keys while Pattern is held, rename,
// delete, loading a project's pages
namespace {
struct PageOutput : RecOutput {
    std::map<int, std::string> files;
    bool pageFiles() const override { return true; }
    bool readFile(int id, const char*& text, int& len, Label& msg) override {
        msg = "";
        auto it = files.find(id);
        if (it == files.end()) return false;
        text = it->second.c_str();
        len = (int)it->second.size();
        return true;
    }
    bool writeFile(int id, const Program* p, const char* text, int len, Label&) override {
        if (p) {
            static char buf[65536];
            Renderer r(buf, sizeof buf);
            buf[0] = 0;
            const int n = r.file(*p, id == kLetsFile ? Renderer::FilePart::Lets : Renderer::FilePart::Code);
            files[id] = std::string(buf, n);
        } else {
            files[id] = std::string(text, len);
        }
        return true;
    }
    int relinks = 0;
    void relink(const Program&, int) override { relinks++; }
    char* scratch(int& cap) override {
        static char buf[65536];
        cap = (int)sizeof buf;
        return buf;
    }
};
}  // namespace

void testPages(int& pass, int& fail) {
    static Program p;
    static Checkpoint c;
    static uint8_t u[64 * 1024];
    static Editor e(p, c, u, (int)sizeof u);
    PageOutput out;
    e.setOutput(&out);
    Label er;
    const char* f = "let pat = \"bd*2 sn\"\n\nd1 $ s pat\n";
    EXPECT(e.loadText(f, (int)strlen(f), er), "load: %s", er.c_str());
    e.gotoSlot(0);
    e.act(Action::Evaluate);
    EXPECT(e.pageCount() == 1 && e.pagePlaying(0), "one page, playing");

    // Pattern held: Screen 1 = page1, Screen 2 = + page
    e.playDown(false);
    Command k1 = controlCommand(e, Control::Screen0, false), k2 = controlCommand(e, Control::Screen1, false);
    EXPECT(k1.type == Command::Page && k1.key == 0 && !strcmp(k1.label.c_str(), "[page1] *"), "key 1: %s",
           k1.label.c_str());
    EXPECT(k2.type == Command::Page && k2.key == Editor::kPageKeyNew && !strcmp(k2.label.c_str(), "+ page"),
           "key 2: %s", k2.label.c_str());
    EXPECT(controlCommand(e, Control::Screen2, false).type == Command::None, "key 3: nothing");
    press(e, Control::Screen1, false);
    release(e, Control::Pattern);
    EXPECT(e.pageCount() == 2 && e.page() == 1 && !strcmp(e.pageName(1), "page2"), "new page: %d %d %s",
           e.pageCount(), e.page(), e.message().c_str());
    EXPECT(out.files[0] == "d1 $ s pat\n" && out.files[kLetsFile] == "let pat = \"bd*2 sn\"\n",
           "page 1 and the lets written: [%s] [%s]", out.files[0].c_str(), out.files[kLetsFile].c_str());
    EXPECT(out.calls.size() == 1, "the page change sent nothing (%d calls)", (int)out.calls.size());
    EXPECT(e.playsElsewhere(0) && e.pagePlaying(0) && !e.pagePlaying(1) && e.prog().blockCount() == 0,
           "page2: empty, d1 plays page1's block");

    // a block on page 2 using the let, played
    const char* code = "d2 $ s pat # gain 0.8\n";
    {
        // type it in through the tree: simplest via a page file and a reload
        out.files[1] = code;
        e.playDown(false);
        press(e, Control::Screen0, false);  // page1 (writes page2's empty code over our file: write it again)
        release(e, Control::Pattern);
        out.files[1] = code;
        e.playDown(false);
        press(e, Control::Screen1, false);
        release(e, Control::Pattern);
    }
    EXPECT(e.page() == 1 && e.prog().blockCount() == 1 && e.prog().block[1], "page2 has d2: %s",
           e.message().c_str());
    e.gotoSlot(1);
    e.act(Action::Evaluate);
    EXPECT(out.calls.back() == "eval 2" && e.pagePlaying(1) && e.pagePlaying(0), "both pages play");

    // back to page 1: d1's block is the playing one again
    const int relinks = out.relinks;
    e.playDown(false);
    press(e, Control::Screen0, false);
    release(e, Control::Pattern);
    EXPECT(e.page() == 0 && e.playingBlock(0) == e.prog().block[0] && e.playingBlock(0) && out.relinks == relinks + 1,
           "page1: d1 relinked (%d)", out.relinks - relinks);
    EXPECT(e.playsElsewhere(1) && !e.playsElsewhere(0), "d2 plays from page2");
    char buf[4096];
    e.fileText(buf, sizeof buf);
    EXPECT(!strcmp(buf, f), "page1 as it was:\n%s", buf);

    // a let renamed on page 1: page 2's file uses the new name too
    e.act(Action::LetsPage);
    e.act(Action::EditComment);
    e.act(Action::KbdClear);
    for (char ch : std::string("beat")) {
        int k = 0;
        while (k < kbd::kKeys && kbd::kSmall[k] != ch) k++;
        e.kbdKey(k);
    }
    e.act(Action::KbdOk);
    e.act(Action::LetsPage);
    EXPECT(out.files[1] == "d2 $ s beat # gain 0.8\n", "page2 renamed: %s / %s", out.files[1].c_str(),
           e.message().c_str());
    e.act(Action::Undo);  // and back
    EXPECT(out.files[1] == code, "page2 undone: %s", out.files[1].c_str());

    // rename page1 (Pattern + Shift+Config)
    e.playDown(false);
    Command kr = controlCommand(e, Control::Config, true);
    EXPECT(kr.action == Action::PageRename, "Pattern + Shift+Config");
    press(e, Control::Config, true);
    release(e, Control::Pattern);
    e.act(Action::KbdClear);
    for (char ch : std::string("drums")) {
        int k = 0;
        while (k < kbd::kKeys && kbd::kSmall[k] != ch) k++;
        e.kbdKey(k);
    }
    e.act(Action::KbdOk);
    EXPECT(!strcmp(e.pageName(0), "drums") && out.files[kPageListFile] == "drums\npage2\n", "renamed: %s / %s",
           e.message().c_str(), out.files[kPageListFile].c_str());

    // a third page, deleted again; page2 can't go (it has a block)
    e.playDown(false);
    press(e, Control::Screen2, false);
    release(e, Control::Pattern);
    EXPECT(e.pageCount() == 3 && e.page() == 2, "page3");
    e.playDown(false);
    press(e, Control::Delete, true);
    release(e, Control::Pattern);
    EXPECT(e.pageCount() == 2 && e.page() == 1 && !e.messageIsError(), "page3 deleted: %s", e.message().c_str());
    e.playDown(false);
    press(e, Control::Delete, true);
    release(e, Control::Pattern);
    EXPECT(e.pageCount() == 2 && e.messageIsError(), "page2 has code: %s", e.message().c_str());

    // the project again, from its files
    static Program p2;
    static Checkpoint c2;
    static uint8_t u2[16 * 1024];
    static Editor e2(p2, c2, u2, (int)sizeof u2);
    e2.setOutput(&out);
    e.act(Action::Save);  // this page, the lets, the names
    EXPECT(e2.loadProject(er) && e2.pageCount() == 2 && e2.page() == 0 && !strcmp(e2.pageName(1), "page2"),
           "project loaded: %s", er.c_str());
    e2.fileText(buf, sizeof buf);
    EXPECT(!strcmp(buf, f), "page 1 with the lets:\n%s", buf);

    // hush: nothing plays anywhere
    e.act(Action::Hush);
    EXPECT(!e.pagePlaying(0) && !e.pagePlaying(1), "hushed");
    // more than 7 pages: Screen 1 / 8 scroll
    for (int i = 0; i < 8; i++) {
        e.playDown(false);
        for (int k = 0; k < 8; k++)  // "+ page"
            if (e.pageKey(k) == Editor::kPageKeyNew) {
                press(e, (Control)((int)Control::Screen0 + k), false);
                break;
            }
        release(e, Control::Pattern);
    }
    e.playDown(false);
    EXPECT(e.pageCount() >= 8 && controlCommand(e, Control::Screen0, false).key == Editor::kPageKeyPrev &&
               controlCommand(e, Control::Screen7, false).key == Editor::kPageKeyNext,
           "scroll keys (%d pages)", e.pageCount());
    release(e, Control::Pattern);
}

// MIDI blocks offer every function a sample block does: a function whose
// usual arguments use a sample-only control (off's # crush 4) comes with
// MIDI ones (libDefaults) instead of being left out.
void testMidiMenus(int& pass, int& fail) {
    static Program p;
    static Checkpoint c;
    static uint8_t undo[64 * 1024];
    static Editor e(p, c, undo, (int)sizeof undo);
    static RecOutput out;
    e.setOutput(&out);
    // the function names in the menu `open` gives on slot `s`; steps = moves from the block's top (none: to `rev`)
    auto functions = [&](int s, const char* body, std::vector<Action> steps, Action open) {
        const std::string code = std::string(s < kSampleSlots ? "d1 $ " : "m1 $ ") + body + "\n";
        Label err;
        EXPECT(e.loadText(code.c_str(), (int)code.size(), err), "load %s: %s", code.c_str(), err.c_str());
        e.gotoSlot(s);
        e.act(Action::Home);
        for (Action a : steps) e.act(a);
        if (steps.empty()) {  // no steps: token by token to the function `rev`
            e.act(Action::ToggleCursorMode);
            const uint32_t rev = (uint32_t)libFind("rev", 3);
            auto onRev = [&] { return e.cursor() && p.at(e.cursor()).kind == Kind::Fn && p.at(e.cursor()).a == rev; };
            for (int i = 0; i < 20 && !onRev(); i++) e.act(Action::Right);
            EXPECT(onRev(), "cursor on rev");
        }
        e.act(open);
        std::vector<std::string> v;
        for (const std::string& l : labels(e)) {
            const std::string name = l.substr(0, l.find(' '));
            const int id = libFind(name.c_str(), (int)name.size());
            if (id >= 0 && !libIsOp(id) && lib(id).cat != Cat::Control) v.push_back(name);
        }
        e.act(Action::Cancel);
        if (e.cursorMode()) e.act(Action::ToggleCursorMode);
        std::sort(v.begin(), v.end());
        return v;
    };
    const struct {
        const char* what;
        const char* body;
        std::vector<Action> steps;
        Action open;
    } menus[] = {
        {"FX1", "n \"0 3 7\"", {Action::Right}, Action::MenuModifiers},
        {"$", "n \"0 3 7\"", {Action::Right}, Action::Struct1},
        {"functions", "n \"0 3 7\"", {Action::Right}, Action::MenuFunctions},
        {"wrap", "n \"0 3 7\"", {Action::Right}, Action::Wrap},
        {"FX1 on a function", "every 2 rev $ n \"0 3 7\"", {}, Action::MenuModifiers},
        {"replace a function", "every 2 rev $ n \"0 3 7\"", {}, Action::Replace},
    };
    for (const auto& m : menus) {
        const std::vector<std::string> d = functions(0, m.body, m.steps, m.open);
        const std::vector<std::string> midi = functions(kSampleSlots, m.body, m.steps, m.open);
        EXPECT(!d.empty(), "%s menu has functions", m.what);
        for (const std::string& f : d)
            EXPECT(std::binary_search(midi.begin(), midi.end(), f), "%s menu on m1 lacks %s", m.what, f.c_str());
        for (const char* f : {"off", "echoWith", "fix", "unfix", "contrast"})
            EXPECT(std::binary_search(midi.begin(), midi.end(), std::string(f)), "%s menu on m1: %s", m.what, f);
    }
    // the MIDI arguments pass Tracker mode, aliases (stutWith) included
    for (const char* f : {"off", "echoWith", "stutWith", "fix", "unfix", "contrast"}) {
        const std::string code = std::string("m1 $ ") + f + " " + libDefaults(libFind(f, (int)strlen(f)), true) + " $ n \"0 3\"\n";
        Label err;
        Error te;
        EXPECT(e.loadText(code.c_str(), (int)code.size(), err) && trackerCheck(p, kSampleSlots, te), "%s: %s %s",
               code.c_str(), err.c_str(), te.msg);
    }
}

// Instrument on a name in an s pattern: one entry for each sample, all 48
// slots (four entries each once left out the last 8).
void testSampleMenu(int& pass, int& fail) {
    static Program p;
    static Checkpoint c;
    static uint8_t undo[64 * 1024];
    static Editor e(p, c, undo, (int)sizeof undo);
    static RecOutput out;
    e.setOutput(&out);
    std::vector<std::string> names;
    for (int i = 0; i < kInstrumentSlots; i++) {
        names.push_back("smp" + std::to_string(i + 1));
        e.setInstrument(i, names.back().c_str());
    }
    Label err;
    const char* code = "d1 $ s \"smp1:2 smp3\"\n";
    EXPECT(e.loadText(code, (int)strlen(code), err), "load: %s", err.c_str());
    e.gotoSlot(0);
    e.act(Action::JumpSamples);  // the first step, smp1:2
    EXPECT(e.cursorOnSample() && e.cursorInstrument() == 0, "on the first sample (%d)", e.cursorInstrument());
    e.act(Action::MenuSamples);
    EXPECT(e.menuOpen() && labels(e) == names, "one entry a sample: %d items, last %s", (int)e.menu().size(),
           labels(e).empty() ? "-" : labels(e).back().c_str());
    e.selectMenu(kInstrumentSlots - 1);
    e.act(Action::Confirm);
    EXPECT(fileOf(e).find("d1 $ s \"smp48 smp3\"") != std::string::npos, "the last one picked: %s", fileOf(e).c_str());
    // the slices: Shift + wheel on the name
    e.act(Action::WheelUpFast);
    e.act(Action::WheelUpFast);
    EXPECT(fileOf(e).find("d1 $ s \"smp48:1 smp3\"") != std::string::npos, "Shift + wheel: %s", fileOf(e).c_str());
    // on the pattern itself: s "name", one a sample too
    const char* code2 = "d1 $ s \"smp1\"\n";
    EXPECT(e.loadText(code2, (int)strlen(code2), err), "load: %s", err.c_str());
    e.gotoSlot(0);
    e.act(Action::Home);
    e.act(Action::Right);  // the expression
    e.act(Action::MenuSamples);
    const std::vector<std::string> l = labels(e);
    EXPECT(e.menuOpen() && (int)l.size() == kInstrumentSlots && l.back() == "s \"smp48\"", "whole patterns: %d items",
           (int)l.size());
}
