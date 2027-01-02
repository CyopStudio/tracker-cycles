// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Typing from a TrackerHead keyboard box (tidal/editor/typing.h): the MIDI
// messages, the queue, and what the keys do in the editor.
#include <stdio.h>
#include <string.h>

#include <initializer_list>
#include <string>

#include "../core/engine.h"
#include "controls.h"
#include "editor.h"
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

struct LogOutput : EditorOutput {
    std::string calls;
    bool evaluate(const Program&, int slot, Label&) override {
        calls += "eval " + std::to_string(slot + 1) + ";";
        return true;
    }
    void silence(int slot) override { calls += "silence " + std::to_string(slot + 1) + ";"; }
    void hush() override { calls += "hush;"; }
    void mute(int slot, bool on) override { calls += (on ? "mute " : "unmute ") + std::to_string(slot + 1) + ";"; }
    void unmuteAll() override { calls += "unmuteAll;"; }
    void setCps(const Program&) override {}
    bool save(const Program&, Label&) override {
        calls += "save;";
        return true;
    }
    std::string take() {
        std::string c = calls;
        calls.clear();
        return c;
    }
};

Program gProg;
Checkpoint gCp;
uint8_t gUndo[64 * 1024];

std::string fileOf(const Editor& ed) {
    static char buf[16384];
    ed.fileText(buf, sizeof buf);
    return buf;
}

// the whole way: MIDI bytes -> queue -> editor
struct Keys {
    Editor& ed;
    TypingQueue q;
    void run() {
        TypedKey k;
        while (q.peek(k)) {
            q.pop();
            runTyped(ed, typedAction(ed, k));
        }
    }
    void type(const char* s, uint8_t mods = 0) {
        q.receive(16, 22, mods);
        for (; *s; s++) q.receive(16, 20, (uint8_t)*s);
        q.receive(16, 22, 0);
        run();
    }
    void nav(uint8_t n, uint8_t mods = 0) {
        q.receive(16, 22, mods);
        q.receive(16, 21, n);
        q.receive(16, 22, 0);
        run();
    }
};

}  // namespace

// A MIDI keyboard's notes into the code
static void testNotes(int& pass, int& fail) {
    NoteQueue q;
    uint8_t note;
    bool on;
    q.receive(60, true), q.receive(60, false);
    EXPECT(q.take(note, on) && note == 60 && on && q.take(note, on) && !on && !q.take(note, on) && !q.lost(), "down, up");
    for (int i = 0; i < 100; i++) q.receive((uint8_t)i, true);
    EXPECT(!q.lost(), "first what came before");
    int n = 0;
    while (q.take(note, on)) n++;
    EXPECT(n == (int)NoteQueue::kSize && q.lost() && !q.lost(), "a full queue tells it once (%d)", n);

    static Editor ed(gProg, gCp, gUndo, (int)sizeof gUndo);
    LogOutput out;
    ed.setOutput(&out);
    Keys k{ed, {}};
    auto load = [&](const char* text, int rights, bool cursorMode = true) {
        Label err;
        ed.setTextMode(false);
        ed.setCursorMode(cursorMode);
        EXPECT(ed.loadText(text, (int)strlen(text), err), "load: %s", err.c_str());
        for (int i = 0; i < rights; i++) k.nav(kNavRight);
    };
    auto play = [&](std::initializer_list<int> notes) {
        for (int x : notes) ed.noteKeyDown(x), ed.noteKeyUp(x);
    };
    auto is = [&](const char* want, int line) {
        const std::string f = fileOf(ed);
        EXPECT(f == want, "line %d: %s (%s)", line, f.c_str(), ed.message().c_str());
    };
#define IS(want) is(want, __LINE__)
    // into the "...": found by the Note key
    load("d1 $ note \"0\" # s \"bd\"\n", 0);
    press(ed, Control::Note, false);
    play({60, 64, 67});
    IS("d1 $ note \"c5 e5 g5\" # s \"bd\"\n");
    play({58, 61, 0});
    IS("d1 $ note \"c5 e5 g5 bf4 cs5 c0\" # s \"bd\"\n");
    for (int i = 0; i < 6; i++) ed.act(Action::Undo);
    IS("d1 $ note \"0\" # s \"bd\"\n");
    // a chord: keys held together
    press(ed, Control::Note, false);
    ed.noteKeyDown(60), ed.noteKeyDown(64), ed.noteKeyDown(67);
    ed.noteKeyUp(60), ed.noteKeyUp(64), ed.noteKeyUp(67);
    play({72});
    IS("d1 $ note \"[c5, e5, g5] c6\" # s \"bd\" # voices 3\n");
    ed.noteKeyDown(60);
    ed.noteKeysUp();
    play({62});
    IS("d1 $ note \"[c5, e5, g5] c6 c5 d5\" # s \"bd\" # voices 3\n");
    // in a scale: its steps
    load("d1 $ n (scale \"minor\" \"0\") # s \"bd\"\n", 0);
    EXPECT(scaleStep("minor", 3) == 2 && scaleStep("minor", -2) == -1 && scaleStep("minor", 12) == 7 &&
               scaleStep("minor", 4) == kNotInScale && scaleStep("nope", 0) == kNoScale, "scale steps");
    for (int i = 0; i < 30; i++) {
        play({63});
        if (fileOf(ed).find("\"2\"") != std::string::npos) break;
        k.nav(kNavLeft);
    }
    play({64, 72, 58});
    IS("d1 $ n (scale \"minor\" \"2 7 -1\") # s \"bd\"\n");
    // everywhere else nothing
    const char* other = "d1 $ every 2 (fast \"2\") $ s \"bd sn\" # cutoff \"20\" # pan 0\n";
    for (bool cursorMode : {false, true}) {
        load(other, 0, cursorMode);
        for (int i = 0; i < 40; i++) play({60}), k.nav(kNavLeft);
        IS(other);
    }
    // typed in free typing, then played, then typed on
    load("d1 $ s \"bd\"\n", 0);
    ed.setTextMode(true);
    ed.textJump(Editor::TextJump::End, false);
    ed.noteKeyDown(60), ed.noteKeyUp(60);
    IS("d1 $ s \"bd\"\n");
    k.type(" # note \"");
    play({60, 64});
    ed.noteKeyDown(67), ed.noteKeyDown(70), ed.noteKeyUp(67), ed.noteKeyUp(70);
    IS("d1 $ s \"bd\" # note \"c5 e5 [g5, bf5]\" # voices 2\n");
    k.type("7");
    k.type("\" # up \"");
    play({62});
    IS("d1 $ s \"bd\" # note \"c5 e5 [g5, bf5] 7\" # up \"d5\" # voices 2\n");
#undef IS
}

void testTyping(int& pass, int& fail) {
    testNotes(pass, fail);
    {  // the queue
        TypingQueue q;
        TypedKey k;
        EXPECT(!q.receive(1, 20, 'a') && !q.receive(16, 19, 1) && !q.receive(16, 23, 1), "other CCs pass through");
        EXPECT(!q.peek(k), "and queue nothing");
        q.receive(16, 22, 1);
        q.receive(16, 20, 'c');
        q.receive(16, 22, 0);
        EXPECT(q.peek(k) && k.cc == 20 && k.value == 'c' && k.mods == kModCtrl, "Ctrl+C keeps its Ctrl");
        q.pop();
        EXPECT(!q.peek(k), "one key");
        q.receive(16, 22, 1);
        for (int i = 0; i < 100; i++) q.receive(16, 20, 'a');
        q.receive(16, 22, 0);  // the queue is full: Ctrl must still come up
        int n = 0;
        while (q.peek(k)) q.pop(), n++;
        EXPECT(n == (int)TypingQueue::kSize, "a full queue holds %d", n);
        q.receive(16, 20, 'b');
        EXPECT(q.peek(k) && k.value == 'b' && k.mods == 0, "Ctrl isn't stuck");
        q.clear();
        EXPECT(!q.peek(k), "cleared");
    }

    static Editor ed(gProg, gCp, gUndo, (int)sizeof gUndo);
    LogOutput out;
    ed.setOutput(&out);
    ed.setCursorMode(true);
    const char* text = "d1 $ n \"0 3\" # s \"bd sn\"\n\nd2 $ s \"hh*4\"\n";
    Label err;
    EXPECT(ed.loadText(text, (int)strlen(text), err), "load: %s", err.c_str());
    const std::string loaded = fileOf(ed);
    Keys k{ed, {}};

    // slots, evaluate, hush, mute, save
    k.type("2");
    EXPECT(ed.slot() == 1, "2 = d2 (%d)", ed.slot());
    k.type("1");
    EXPECT(ed.slot() == 0, "1 = d1 (%d)", ed.slot());
    k.type("\t");
    EXPECT(ed.slot() == 1, "Tab = the next slot (%d)", ed.slot());
    k.type("\t", kModCtrl);
    EXPECT(ed.slot() == 0, "Ctrl+Tab = the previous slot (%d)", ed.slot());
    out.take();
    k.type("e");
    std::string c = out.take();
    EXPECT(c.find("eval 1;") != std::string::npos, "e evaluates: %s", c.c_str());
    k.type("\r", kModCtrl);
    c = out.take();
    EXPECT(c.find("eval 1;") != std::string::npos, "Ctrl+Enter evaluates: %s", c.c_str());
    k.type("\r");
    c = out.take();
    EXPECT(c.empty(), "Enter alone does nothing: %s", c.c_str());
    k.type("2", kModAlt);
    c = out.take();
    EXPECT(c == "mute 2;" && !ed.playHeld() && ed.slot() == 0, "Alt+2 mutes d2: %s", c.c_str());
    k.type("2", kModAlt);
    c = out.take();
    EXPECT(c == "unmute 2;", "again: %s", c.c_str());
    k.type("h");
    c = out.take();
    EXPECT(c.find("hush;") != std::string::npos && !ed.playHeld(), "h hushes: %s", c.c_str());
    k.type(".", kModCtrl);
    c = out.take();
    EXPECT(c.find("hush;") != std::string::npos, "Ctrl+. hushes: %s", c.c_str());
    k.type("s", kModCtrl);
    c = out.take();
    EXPECT(c == "save;", "Ctrl+S saves: %s", c.c_str());
    EXPECT(fileOf(ed) == loaded, "the code is unchanged: %s", fileOf(ed).c_str());

    // edits: the jog keys, a structure key, undo
    k.type("n");
    k.type("+");
    EXPECT(fileOf(ed).find("n \"1 3\"") != std::string::npos, "+ : %s", fileOf(ed).c_str());
    k.nav(kNavPageDown);
    EXPECT(fileOf(ed).find("n \"0 3\"") != std::string::npos, "PgDn: %s", fileOf(ed).c_str());
    k.type("[");
    EXPECT(fileOf(ed).find("n \"[0] 3\"") != std::string::npos, "[ : %s", fileOf(ed).c_str());
    k.type("z", kModCtrl);
    EXPECT(fileOf(ed).find("n \"0 3\"") != std::string::npos, "Ctrl+Z: %s", fileOf(ed).c_str());
    k.type("n");
    k.type("*");
    EXPECT(fileOf(ed).find("n \"0*2 3\"") != std::string::npos, "* : %s", fileOf(ed).c_str());
    k.type("z");
    k.type("n");
    k.type("~");
    EXPECT(fileOf(ed).find("n \"~ 3\"") != std::string::npos, "~ : %s", fileOf(ed).c_str());
    k.type("z");
    k.type("n");
    k.type("\x7f");
    EXPECT(fileOf(ed).find("n \"~ 3\"") != std::string::npos, "Delete: %s", fileOf(ed).c_str());
    k.type("z");
    EXPECT(fileOf(ed) == loaded, "undone: %s", fileOf(ed).c_str());

    // the arrows; Ctrl+arrow = Shift+arrow
    k.nav(kNavDown, kModCtrl);
    EXPECT(ed.slot() == 1, "Ctrl+Down = the next block (%d)", ed.slot());
    k.nav(kNavUp, kModCtrl);
    EXPECT(ed.slot() == 0, "Ctrl+Up = back (%d)", ed.slot());

    // a menu: only its own keys act
    k.type("n");
    k.type("f");
    EXPECT(ed.menuOpen(), "f opens the functions menu");
    const int sel = ed.menuSel();
    k.nav(kNavDown);
    EXPECT(ed.menuSel() == sel + 1, "Down moves in it");
    k.type("e2z[");
    EXPECT(ed.menuOpen() && ed.menuSel() == sel + 1 && ed.slot() == 0, "other keys do nothing in it");
    k.type("\x1b");
    EXPECT(!ed.menuOpen() && fileOf(ed) == loaded, "Esc closes it");
    k.type("f\r");
    EXPECT(!ed.menuOpen() && fileOf(ed) != loaded, "Enter applies an item");
    k.type("z");
    EXPECT(fileOf(ed) == loaded, "undone: %s", fileOf(ed).c_str());

    // the comment keyboard takes text
    k.type("p");
    EXPECT(ed.keyboardOpen(), "p opens the comment keyboard");
    k.type("My  kick\b\bz");
    EXPECT(ed.keyboardOpen() && !strcmp(ed.kbdText().c_str(), "My  kiz"), "typed: %s", ed.kbdText().c_str());
    k.nav(kNavLeft);
    k.type("n");
    EXPECT(!strcmp(ed.kbdText().c_str(), "My  kinz"), "Left moves the text cursor: %s", ed.kbdText().c_str());
    k.type("\r");
    EXPECT(!ed.keyboardOpen() && fileOf(ed).find("-- My  kinz\n") != std::string::npos, "Enter: %s",
           fileOf(ed).c_str());
    k.type("pq\x1b");
    EXPECT(!ed.keyboardOpen() && fileOf(ed).find("-- My  kinz\n") != std::string::npos, "Esc cancels");

    // Pattern held on the Tracker: typing waits
    press(ed, Control::Pattern, false);
    k.type("2x");
    EXPECT(ed.playHeld() && ed.slot() == 0, "no typing while Pattern is held");
    release(ed, Control::Pattern);

    // every byte in every state: nothing may break the code
    for (int mods = 0; mods < 8; mods++)
        for (int v = 0; v < 128; v++) {
            k.q.receive(16, 22, (uint8_t)mods);
            k.q.receive(16, 20, (uint8_t)v);
            k.q.receive(16, 21, (uint8_t)v);
            k.run();
            EXPECT(!ed.playHeld(), "Pattern left held by %d / %d", v, mods);
        }
    const std::string after = fileOf(ed);
    EXPECT(ed.loadText(after.c_str(), (int)after.size(), err), "still valid: %s\n%s", err.c_str(), after.c_str());

    // free typing: the same editor, the desktop app's keys
    ed.setCursorMode(true);
    EXPECT(ed.loadText(text, (int)strlen(text), err), "load again: %s", err.c_str());
    typingStart(ed);
    EXPECT(ed.textMode(), "the box's keys type code");
    k.type("1", kModCtrl);
    EXPECT(ed.slot() == 0, "Ctrl+1 = d1 (%d)", ed.slot());
    k.type("!", kModCtrl | kModShift);
    EXPECT(ed.slot() == 8, "Ctrl+Shift+1 = m1 (%d)", ed.slot());
    k.type("2", kModCtrl);
    EXPECT(ed.slot() == 1, "Ctrl+2 = d2 (%d)", ed.slot());
    k.nav(kNavEnd);
    k.type(" # speed 2 ");
    EXPECT(fileOf(ed).find("d2 $ s \"hh*4\" # speed 2\n") != std::string::npos, "typed: %s", fileOf(ed).c_str());
    k.nav(kNavLeft, kModShift);
    EXPECT(ed.textAnchor() != ed.textCaret(), "Shift+Left selects");
    k.type("z", kModCtrl);
    k.nav(kNavHome);
    k.type("rev $ ");
    EXPECT(fileOf(ed).find("rev $ s \"hh*4\"") != std::string::npos, "in front: %s", fileOf(ed).c_str());
    k.nav(kNavEnd);
    k.type(" ", kModCtrl);
    EXPECT(ed.menuOpen(), "Ctrl+Space: what fits here");
    const int all = ed.menu().size();
    k.type("ro");
    EXPECT(ed.menuOpen() && ed.menu().size() < all, "typing filters the menu (%d of %d)", ed.menu().size(), all);
    k.type("\b\b");
    EXPECT(ed.menuOpen() && ed.menu().size() == all, "Backspace: the filter goes (%d)", ed.menu().size());
    k.type("\x1b");
    EXPECT(!ed.menuOpen(), "Esc closes it");
    out.take();
    k.type("\r", kModCtrl);
    c = out.take();
    EXPECT(c.find("eval 2;") != std::string::npos, "Ctrl+Enter plays: %s", c.c_str());
    k.type("@", kModAlt | kModShift);
    c = out.take();
    EXPECT(c.find("mute 10;") != std::string::npos, "Alt+Shift+2 mutes m2: %s", c.c_str());
    k.type("@", kModAlt | kModShift);
    k.type("/", kModCtrl);
    EXPECT(ed.keyboardOpen(), "Ctrl+/ = the comment");
    k.type("hat\r");
    EXPECT(fileOf(ed).find("-- hat\n") != std::string::npos, "comment: %s", fileOf(ed).c_str());
    // the device searches for what fits a name at a time: the same in the end
    auto offers = [&] {
        std::string l;
        int from;
        for (int i = 0; i < ed.typeOffers(from); i++) l += std::string(ed.menu()[i].label.c_str()) + "|";
        return l;
    };
    k.type("1", kModCtrl);
    std::string want[2], here[2];
    for (int lazy = 0; lazy < 2; lazy++) {
        ed.setLazyMenus(lazy);
        k.nav(kNavEnd);
        k.type(" # c");
        if (lazy) {
            int from;
            EXPECT(!ed.typeOffers(from) && ed.offersPending(), "nothing searched in the key itself");
            for (int i = 0; ed.offersPending() && i < 1000; i++) ed.offerMore(1);
        }
        want[lazy] = offers();
        k.type("\x1b\x1b");
        k.nav(kNavHome);
        k.type(" ", kModCtrl);
        EXPECT(ed.menuOpen(), "Ctrl+Space");
        for (int i = 0; ed.offersPending() && i < 1000; i++) ed.offerMore(1);
        for (int i = 0; i < ed.menu().size(); i++) here[lazy] += std::string(ed.menu()[i].label.c_str()) + "|";
        k.type("ev");
        for (int i = 0; ed.offersPending() && i < 1000; i++) ed.offerMore(1);
        EXPECT(ed.menuOpen() && ed.menu()[0].label.startsWith("every"), "filtered: %s", ed.menu()[0].label.c_str());
        k.type("qq");
        for (int i = 0; ed.offersPending() && i < 1000; i++) ed.offerMore(1);
        EXPECT(ed.menuOpen() && ed.menu()[0].label.startsWith("every"), "no such name: the filter stays (%s)", ed.menu()[0].label.c_str());
        k.type("\x1b");
    }
    // nothing fits: the device finds out in steps, the menu closes by itself
    {
        ed.setLazyMenus(true);
        const char* app = "d1 $ append (s \"bd\") (s \"sn\")\n";
        EXPECT(ed.loadText(app, (int)strlen(app), err), "load: %s", err.c_str());
        k.type("1", kModCtrl);
        k.nav(kNavHome);
        for (int i = 0; i < 5 && ed.textAnchor() == ed.textCaret(); i++) k.nav(kNavRight);
        k.type(" ", kModCtrl);  // on append: what the wheel goes through
        EXPECT(ed.menuOpen() && ed.menu().size() > 2 && ed.menu()[ed.menuSel()].label == "append", "on a function: %d", ed.menu().size());
        for (int n = 0; ed.offersPending() && n < 1000; n++) ed.offerMore(1);
        k.type("fast");  // the name itself first, then the wheel's with it
        for (int n = 0; ed.offersPending() && n < 1000; n++) ed.offerMore(1);
        EXPECT(ed.menu().size() > 2 && ed.menu()[0].label.startsWith("fast ") && ed.menu()[1].label == "fastAppend", "filtered: %s, %s", ed.menu()[0].label.c_str(), ed.menu()[1].label.c_str());
        for (int i = 2; i < ed.menu().size(); i++) EXPECT(!ed.menu()[i].label.startsWith("fast ") && !ed.menu()[i].label.startsWith("fastAppend"), "twice: %s", ed.menu()[i].label.c_str());
        k.type("A");
        k.type("\r");
        EXPECT(fileOf(ed).find("d1 $ fastAppend (s \"bd\") (s \"sn\")") != std::string::npos, "the other name: %s", fileOf(ed).c_str());
        const char* jux = "d1 $ jux rev $ s \"bd\"\n";  // on rev: the wheel's names first, then all that fits, once
        std::string both[2];
        for (int lazy = 0; lazy < 2; lazy++) {
            ed.setLazyMenus(lazy);
            EXPECT(ed.loadText(jux, (int)strlen(jux), err), "load: %s", err.c_str());
            k.type("1", kModCtrl);
            k.nav(kNavHome);
            k.nav(kNavRight, kModCtrl);
            k.nav(kNavRight, kModCtrl);
            k.type(" ", kModCtrl);
            for (int n = 0; ed.offersPending() && n < 1000; n++) ed.offerMore(1);
            int revs = 0, wheel = 0;
            for (int i = 0; i < ed.menu().size(); i++) {
                both[lazy] += std::string(ed.menu()[i].label.c_str()) + "|";
                revs += ed.menu()[i].label == "rev";
            }
            EXPECT(revs == 1 && ed.menu()[ed.menuSel()].label == "rev", "on rev, once: %s", both[lazy].c_str());
            const std::string next = ed.menu()[ed.menuSel() + 1].label.c_str();
            k.type("fas\b\b\b");
            for (int n = 0; ed.offersPending() && n < 1000; n++) ed.offerMore(1);
            EXPECT(ed.menu()[lazy ? ed.menuSel() + 1 : 0].label.size() > 0, "the filter gone again");
            k.type("\x1b");
            ed.jog(1, false);
            ed.textSync();
            wheel = fileOf(ed).find("jux " + next + " $") != std::string::npos;
            EXPECT(wheel, "the wheel's next is the menu's next (%s): %s", next.c_str(), fileOf(ed).c_str());
        }
        EXPECT(both[0] == both[1], "%s\nlazily: %s", both[0].c_str(), both[1].c_str());
        EXPECT(ed.loadText(app, (int)strlen(app), err), "load: %s", err.c_str());
        k.type("1", kModCtrl);
        int waited = 0, closed = 0;
        k.nav(kNavHome);
        for (int i = 0; i < 12; i++) {
            k.nav(kNavRight);
            k.type(" ", kModCtrl);
            if (ed.menuSearching()) {
                k.type("\r");
                k.nav(kNavDown);
                k.nav(kNavPageUp);
                EXPECT(ed.menuSearching(), "nothing to choose yet");
                waited++;
            }
            for (int n = 0; ed.offersPending() && n < 1000; n++) ed.offerMore(1);
            EXPECT(!ed.menuSearching(), "searched to the end");
            closed += !ed.menuOpen();
            if (ed.menuOpen()) k.type("\x1b");
        }
        EXPECT(waited > 0 && closed > 0, "searched %d, nothing fitted %d", waited, closed);
        ed.setLazyMenus(false);
        EXPECT(ed.loadText(text, (int)strlen(text), err), "load again: %s", err.c_str());
    }
    EXPECT(!want[0].empty() && want[0] == want[1], "suggestions: %s\nlazily: %s", want[0].c_str(), want[1].c_str());
    EXPECT(!here[0].empty() && here[0] == here[1], "what fits: %s\nlazily: %s", here[0].c_str(), here[1].c_str());
    k.nav(kNavEnd);
    k.type(" # crus\t");  // Tab doesn't wait for the search
    EXPECT(ed.text() && strstr(ed.text(), "# crush "), "Tab: %s", ed.text());
    k.type("\x1b\x1b\x1b");

    {  // the numpad with Num off: tracks, as on the PC
        const char* two = "d1 $ s \"bd\"\n\nd2 $ s \"sn\"\n";
        EXPECT(ed.loadText(two, (int)strlen(two), err), "load: %s", err.c_str());
        typingStart(ed);
        k.nav(kNavPad + 2);
        EXPECT(ed.slot() == 1, "numpad 2: slot %d", ed.slot());
        k.nav(kNavPad + 1, kModCtrl);
        EXPECT(ed.slot() == 8, "Ctrl + numpad 1: slot %d", ed.slot());
        k.nav(kNavPad + 1);
        out.take();
        k.nav(kNavPad + 2, kModAlt);
        std::string did = out.take();
        EXPECT(did == "mute 2;" && ed.slot() == 0 && !ed.playHeld(), "Alt + numpad 2: %s", did.c_str());
        k.nav(kNavPadDot);
        did = out.take();
        EXPECT(did == "mute 1;" && ed.muted(0) && ed.slot() == 0, "numpad .: %s", did.c_str());
        k.nav(kNavPadDot);
        k.nav(kNavPad + 2, kModAlt);
        out.take();
        k.nav(kNavPad);
        did = out.take();
        EXPECT(did.find("eval 1;") != std::string::npos, "numpad 0: %s", did.c_str());
        const std::string before = fileOf(ed);
        k.nav(kNavHome);
        k.nav(kNavPadPlus);
        const std::string after = fileOf(ed);
        k.nav(kNavPadMinus);
        EXPECT(after != before && fileOf(ed) == before, "numpad + and -: %s", after.c_str());
        k.nav(kNavPadStar);  // one page: nothing
        EXPECT(ed.page() == 0 && ed.slot() == 0, "numpad *: page %d", ed.page());
        k.type(" ", kModCtrl);
        EXPECT(ed.menuOpen(), "a menu");
        k.nav(kNavPad + 2);
        EXPECT(!ed.menuOpen() && ed.slot() == 1, "numpad 2 leaves the menu");
        k.nav(kNavPad + 9);
        EXPECT(fileOf(ed) == before, "nothing typed: %s", fileOf(ed).c_str());
    }

    for (int mods = 0; mods < 16; mods++)
        for (int v = 0; v < 128; v++) {
            k.q.receive(16, 22, (uint8_t)mods);
            k.q.receive(16, 20, (uint8_t)v);
            k.q.receive(16, 21, (uint8_t)v);
            k.run();
            typingStart(ed);
            EXPECT(!ed.playHeld(), "Pattern left held by %d / %d", v, mods);
        }
    const std::string typedAll = fileOf(ed);
    EXPECT(ed.loadText(typedAll.c_str(), (int)typedAll.size(), err), "still valid: %s\n%s", err.c_str(), typedAll.c_str());
}
