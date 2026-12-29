// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Free typing (tidal/editor/editor_text.cpp): what a run of keys makes, and
// that the code is valid after every one of them (random keys).
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <string>

#include "check.h"
#include "editor.h"
#include "parse.h"

using namespace tc;

namespace {

Program gProg, gAgain;
Checkpoint gCp;
uint8_t gUndo[256 * 1024];

std::string fileOf(const Editor& ed) {
    static char buf[32768];
    ed.fileText(buf, sizeof buf);
    std::string s = buf;
    while (!s.empty() && s.back() == '\n') s.pop_back();
    return s;
}

// \t Tab, \n Enter, \b Backspace, \x1b Esc, \x01 / \x02 Left / Right,
// \x03 / \x04 Up / Down, \x05 undo, \x06 Home, \x07 End, \x0e / \x0f
// Shift+Left / Right, \x10 / \x11 Ctrl+Left / Right, \x12 / \x13 the jog
// wheel up / down, \x14 what fits here (Ctrl+Space), \x15 Delete, \x16 play,
// else typed
void key(Editor& ed, char c) {
    using J = Editor::TextJump;
    switch (c) {
        case '\t': ed.typeTab(); break;
        case '\n': ed.act(Action::Confirm); break;
        case '\b': ed.menuOpen() ? (void)ed.menuFilterBack() : ed.act(Action::Backspace); break;
        case '\x1b': ed.act(Action::Cancel); break;
        case '\x01': ed.act(Action::Left); break;
        case '\x02': ed.act(Action::Right); break;
        case '\x03': ed.act(Action::Up); break;
        case '\x04': ed.act(Action::Down); break;
        case '\x05': ed.act(Action::Undo); break;
        case '\x06': ed.textJump(J::Home, false); break;
        case '\x07': ed.textJump(J::End, false); break;
        case '\x0e': ed.act(Action::SelLeft); break;
        case '\x0f': ed.act(Action::SelRight); break;
        case '\x10': ed.textJump(J::PrevItem, false); break;
        case '\x11': ed.textJump(J::NextItem, false); break;
        case '\x12': ed.jog(1, false); break;
        case '\x13': ed.jog(-1, false); break;
        case '\x14': ed.openHere(); break;
        case '\x15': ed.act(Action::Delete); break;
        case '\x16': ed.act(Action::Evaluate); break;
        default: ed.typeText(c);
    }
    ed.textSync();
}

// the text with its cursor: | a slot, {..} selected, or the bracket held
std::string shown(const Editor& ed) {
    int held = -1, mate = -1;
    const int a = std::min(ed.textAnchor(), ed.textCaret()), b = std::max(ed.textAnchor(), ed.textCaret());
    ed.textHeld(held, mate);
    std::string t;
    for (int i = 0; ed.textShown() && i <= ed.textSize(); i++) {
        if (held < 0 && i == b && b > a) t += '}';
        if (held >= 0 ? i == held : i == a && b > a) t += '{';
        if (held < 0 && a == b && i == a) t += '|';
        if (i < ed.textSize()) t += ed.text()[i];
        if (i == held) t += '}';
    }
    return t;
}

}  // namespace

void testText(int& pass, int& fail) {
    struct Case {
        const char* start;
        const char* keys;
        const char* want;  // the file after them (nullptr: not checked)
        const char* text = nullptr;  // the text and its cursor
    };
    static const Case kCases[] = {
        // the plan's table
        {"d1 $ every 4 (fast 2) $ s \"kick\"", "\x06\x11\x14" "slow\n", "d1 $ slow 2 $ s \"kick\""},  // Ctrl+Space on a function: with its arguments
        {"d1 $ every 4 (fast 2) $ s \"kick\"", "\x06\x11\x14" "rev\n", "d1 $ rev $ s \"kick\""},
        {"d1 $ every 4 (fast 2) $ s \"kick\"", "\x06\x11\x11\x11\x14" "rev\n", "d1 $ every 4 rev $ s \"kick\""},  // on its (: what is in it
        {"d1 $ jux rev $ s \"kick\"", "\x06\x11\x11\x14" "fast\n", "d1 $ jux (fast 2) $ s \"kick\""},
        {"d1 $ append (s \"kick\") (s \"snare\")", "\x06\x11\x14" "rev\n", "d1 $ rev (s \"snare\")"},  // the pattern it works on stays
        {"d1 $ every 4 (fast 2) $ s \"kick\"", "\x06\x11\x14" "chunk\n", "d1 $ chunk 4 (fast 2) $ s \"kick\""},  // the wheel's names keep them
        {"", "s \"\b\b\bn \"0\" ", "d1 $ n \"0\""},  // an empty "" goes
        {"", "s \"bd\"\b\b\b\bn \"0\" ", "d1 $ n \"0\""},
        {"", "s\t", "d1 $ s \"kick\"", "s \"{kick}\""},
        {"", "s\tsn\t", "d1 $ s \"snare\"", "s \"snare|\""},
        {"", "s\tsn\t [", "d1 $ s \"snare [~]\"", "s \"snare [{]}\""},
        {"", "s\tsn\t [hat hat]", "d1 $ s \"snare [hat hat]\""},
        {"", "s\tsn\t [hat hat]*2 ", "d1 $ s \"snare [hat hat]*2\""},
        // typed out in full, with the closing quote
        {"", "s \"kick*2 snare(3,8) ~ <hat kick>\"", "d1 $ s \"kick*2 snare(3,8) ~ <hat kick>\""},
        {"", "n \"0 .. 7\" # s \"kick\"", "d1 $ n \"0 .. 7\" # s \"kick\""},
        {"", "s \"kick:3 hat?\" # gain 0.8 # room 0.2 ", "d1 $ s \"kick:3 hat?\" # gain 0.8 # room 0.2"},
        {"", "s \"hat*<2 3> kick!2\" # n \"-1 3\"", "d1 $ s \"hat*<2 3> kick!2\" # n \"-1 3\""},
        {"", "every 4 (fast 2) $ s \"kick\"", "d1 $ every 4 (fast 2) $ s \"kick\""},
        {"", "stack [s \"kick\", s \"hat*2\"]\n", "d1 $ stack [s \"kick\", s \"hat*2\"] # voices 2"},
        // | and , : a new layer
        {"", "s \"kick | snare\"", "d1 $ s \"[kick | snare]\""},
        {"", "s \"kick|snare|hat hat\"", "d1 $ s \"[kick | snare | hat hat]\""},
        {"", "s \"[kick|snare] hat\"", "d1 $ s \"[kick | snare] hat\""},
        {"", "s \"[kick | snare]*2 hat\" # gain 0.8 ", "d1 $ s \"[kick | snare]*2 hat\" # gain 0.8"},
        {"", "s \"[kick|[snare hat]]\"", "d1 $ s \"[kick | [snare hat]]\""},
        {"", "n \"0, 7\"\n", "d1 $ n \"[0, 7]\" # voices 2"},
        {"", "n \"<0 1, 7>\"\n", "d1 $ n \"<0 1, 7>\" # voices 2"},
        {"", "s \"| kick\"", "d1 $ s \"kick\""},
        // a bracket first in the string, and one in another
        {"", "s \"[kick snare] hat\"", "d1 $ s \"[kick snare] hat\""},
        {"", "s \"<[kick snare] hat>\"", "d1 $ s \"<[kick snare] hat>\""},
        // operators after the closing quote
        {"", "n \"0 3\" |+| n \"12\"", "d1 $ n \"0 3\" |+| n \"12\""},
        {"", "n \"0 3\" |+ n 12 ", "d1 $ n \"0 3\" |+ n 12"},
        {"", "n \"0 3\" + n 12 ", "d1 $ n \"0 3\" + n 12"},
        // functions in front, one after the other
        {"d1 $ s \"kick\"", "\x06" "fas\t4 rev\t", "d1 $ fast 4 $ rev $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06" "fast 4 $ rev $ ", "d1 $ fast 4 $ rev $ s \"kick\"", "fast 4 $ rev $ |s \"kick\""},
        {"d1 $ fast 2 $ s \"kick\"", "\x06\x02slow\x11" "3\n", "d1 $ slow 3 $ s \"kick\""},
        {"d1 $ s \"kick\" # gain 1", "\x07 room\t", "d1 $ s \"kick\" # gain 1 # room 0.3"},
        // Backspace edits the word being typed; Esc goes back
        {"d1 $ s \"kick\"", "\x06" "fas\x1b\x1b", "d1 $ s \"kick\"", "|s \"kick\""},
        {"d1 $ s \"kick\"", "\x06" "fasx\b\t", "d1 $ fast 2 $ s \"kick\"", "fast {2} $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06" "fas\b\b\b", "d1 $ s \"kick\"", "|s \"kick\""},
        // one that doesn't fit changes nothing, and stays
        {"d1 $ s \"kick\"", "\x06zzz\n\t", "d1 $ s \"kick\"", "zzz| $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06zzz\x16", "d1 $ s \"kick\"", "zzz| $ s \"kick\""},
        // the cursor: slot, item, slot ... never inside a word (Paul, 2026-12-29)
        {"d1 $ s \"kick hat\"", "\x06\x02", nullptr, "{s} \"kick hat\""},
        {"d1 $ s \"kick hat\"", "\x06\x02\x02", nullptr, "s |\"kick hat\""},
        {"d1 $ s \"kick hat\"", "\x06\x02\x02\x02", nullptr, "s \"|kick hat\""},
        {"d1 $ s \"kick hat\"", "\x06\x02\x02\x02\x02", nullptr, "s \"{kick} hat\""},
        {"d1 $ s \"kick hat\"", "\x06\x02\x02\x02\x02\x02", nullptr, "s \"kick |hat\""},
        {"d1 $ s \"kick hat\"", "\x06\x02\x02\x02\x02\x02\x01", nullptr, "s \"{kick} hat\""},
        {"d1 $ s \"kick hat\"", "\x07\x01\x01", nullptr, "s \"kick {hat}\""},
        {"d1 $ s \"kick hat\"", "\x06\x11\x11\x11", nullptr, "s \"kick {hat}\""},
        // typing on an item replaces it, in a slot it adds one
        {"d1 $ s \"kick hat\"", "\x06\x11\x11sn", nullptr, "s \"sn| hat\""},
        {"d1 $ s \"kick hat\"", "\x06\x11\x11snare ", "d1 $ s \"snare hat\"", "s \"snare |hat\""},
        {"d1 $ s \"kick hat\"", "\x06\x11\x11\x02snare ", "d1 $ s \"kick snare hat\"", "s \"kick snare |hat\""},
        {"d1 $ s \"kick\" # gain 0.8", "\x07\x01" "1", nullptr, "s \"kick\" # gain 1|"},
        {"d1 $ s \"kick\" # gain 0.8", "\x07\x01" "1.2\n", "d1 $ s \"kick\" # gain 1.2"},
        {"d1 $ s \"kick hat\"", "\x06\x11\x11*2 ", "d1 $ s \"kick*2 hat\"", "s \"kick*2 |hat\""},
        {"d1 $ s \"kick hat\"", "\x06\x11\x11\x02*2 ", "d1 $ s \"kick*2 hat\""},
        {"d1 $ s \"kick hat\"", "\x06\x11\x11\x15", "d1 $ s \"hat\"", "s \"|hat\""},
        {"d1 $ s \"kick hat\"", "\x07\x01\x01\x01\b", "d1 $ s \"hat\"", "s \"|hat\""},
        {"d1 $ s \"kick hat\"", "\x06\x11\x11\x15\x05", "d1 $ s \"kick hat\""},
        // left of the pattern: the block's $, for a function in front
        {"d1 $ s \"kick\"", "\x06\x01rev ", "d1 $ rev $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06\x01$rev\n", "d1 $ rev $ s \"kick\"", "rev $ |s \"kick\""},
        {"d1 $ s \"kick\"", "\x06\x01\x02", nullptr, "|s \"kick\""},
        {"d1 $ s \"kick\"", "\x06\x01\x14" "rev\n", "d1 $ rev $ s \"kick\""},
        // an operator: the jog wheel and Ctrl+Space change it
        {"d1 $ n \"0\" # n 1", "\x07\x10\x10\x10\x12", "d1 $ n \"0\" |+| n 1", "n \"0\" {|+|} n 1"},
        {"d1 $ n \"0\" # n 1", "\x07\x10\x10\x10\x12\x12\x13\x13", "d1 $ n \"0\" # n 1", "n \"0\" {#} n 1"},
        {"d1 $ n \"0\" # n 1", "\x07\x10\x10\x10\x14|-\n", "d1 $ n \"0\" |- n 1", "n \"0\" {|-} n 1"},
        // a quote before a string goes into it
        {"d1 $ s \"kick\"", "\x06\x02\x02\"", nullptr, "s \"|kick\""},
        // Shift+arrows select; an opening bracket goes around the selection
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x0f\x0f", nullptr, "s \"{kick hat} snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x0f\x0f\x0e", nullptr, "s \"{kick} hat snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x0f\x0f\x0e\x0e", nullptr, "s \"|kick hat snare\""},
        {"d1 $ s \"kick hat snare\"", "\x07\x01\x01\x0e", nullptr, "s \"kick {hat snare}\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x0f\x0f<", "d1 $ s \"<kick hat> snare\"", "s \"<kick hat{>} snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x11\x11\x02\x0esnare ", "d1 $ s \"snare hat snare\"", "s \"snare |hat snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x0f\x0fsnare ", "d1 $ s \"snare snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x0f\x0f\x15", "d1 $ s \"snare\""},
        {"d1 $ s \"kick\" # gain 1 # room 0.3", "\x07\x10\x10\x10\x01\x0e\x0e\x0e\x15\n", "d1 $ s \"kick\" # room 0.3"},
        // the jog wheel on the value at the cursor
        {"d1 $ n \"0 3 5\"", "\x06\x11\x11\x11\x12\x12", "d1 $ n \"0 5 5\"", "n \"0 {5} 5\""},
        {"d1 $ n \"0 3 5\"", "\x06\x11\x11\x02\x13", "d1 $ n \"0 2 5\"", "n \"0 {2} 5\""},
        // brackets: Right takes steps in, Left lets them go, Esc drops it
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02[", "d1 $ s \"[~] kick hat snare\"", "s \"[{]} kick hat snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02[\x02", "d1 $ s \"[kick] hat snare\"", "s \"[kick{]} hat snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02[\x02\x02]", "d1 $ s \"[kick hat] snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02[\x02\x02\x02\x01\n*2 ", "d1 $ s \"[kick hat]*2 snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02[\x02\x02\x02\x02\x1b", "d1 $ s \"kick hat snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x11\x11\x11\x02]\x01\n", "d1 $ s \"[kick hat] snare\""},
        {"d1 $ n \"0 .. 7 3\"", "\x06\x02\x02\x02[\x02\n", "d1 $ n \"[0 .. 7] 3\""},
        {"d1 $ s \"[kick hat] snare\"", "\x06\x02\x02\x02\x02<", "d1 $ s \"<kick hat> snare\""},
        {"d1 $ s \"[kick hat] snare\"", "\x06\x02\x02\x02\x02\x15", "d1 $ s \"kick hat snare\""},
        // a change is placeholders in turn: what it does, the control, its value
        {"d1 $ s \"kick\"", "\x06""off\t\x04\t\t", "d1 $ off 0.1875 (# crush 4) $ s \"kick\"", "off 0.1875 (# {crush} 4) $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""off\t\t\x03\x03\t\x04\t\x04\t", "d1 $ off 0.25 (|+ note 7) $ s \"kick\"", "off 0.25 (|+ note 7) $ |s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""off\t\t\troom 0.7\t", "d1 $ off 0.25 (# room 0.7) $ s \"kick\"", "off 0.25 (# room 0.7) $ |s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""off\t\t\t\x16", "d1 $ (off 0.25 (# crush 4) $ s \"kick\") # voices 2"},
        {"d1 $ s \"kick\"", "\x07 # room \t\x04\t", "d1 $ s \"kick\" # room 0.5", "s \"kick\" # room 0.5|"},
        {"d1 $ s \"kick\"", "\x07 # cutoff \t\x03\x03\x03\x03\t", nullptr, "s \"kick\" # cutoff (range {200} 4000 sine)"},
        // the operator of a change: the wheel, its menu
        {"d1 $ off 0.5 (|+ n 7) $ n \"0\"", "\x06\x11\x11\x11\x11\x12\x12\x13\x13", "d1 $ off 0.5 (|+ n 7) $ n \"0\"", "off 0.5 ({|+} n 7) $ n \"0\""},
        {"d1 $ off 0.5 (|+ n 7) $ n \"0\"", "\x06\x11\x11\x11\x11\x14|-\n", "d1 $ off 0.5 (|- n 7) $ n \"0\"", "off 0.5 ({|-} n 7) $ n \"0\""},
        // typing filters an open menu; what fits at the cursor
        {"d1 $ s \"kick\"", "\x06\x14" "rev\n", "d1 $ rev $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06\x14rexv\n", "d1 $ rev $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x07\x14room\n", "d1 $ s \"kick\" # room 0.3", "s \"kick\" # room {0.3}"},
        {"d1 $ s \"kick\"", "\x06\x11\x11\x14sna\n", "d1 $ s \"snare\""},
        // placeholders: suggestions that Tab takes, typing replaces, Play accepts
        {"d1 $ s \"kick\"", "\x06""every\t", "d1 $ every 4 rev $ s \"kick\"", "every {4} rev $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""every\t\t", "d1 $ every 4 rev $ s \"kick\"", "every 4 {rev} $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""every\t\t\t", "d1 $ every 4 rev $ s \"kick\"", "every 4 rev $ |s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""every\t\x16", "d1 $ every 4 rev $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""every\t8 \x04\t", "d1 $ every 8 (fast 2) $ s \"kick\"", "every 8 (fast {2}) $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""every\t8 fast 3\t", "d1 $ every 8 (fast 3) $ s \"kick\"", "every 8 (fast 3) $ |s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""every\t8 fast 3\x16", "d1 $ every 8 (fast 3) $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""every\t\x12\t\t", "d1 $ every 5 rev $ s \"kick\""},
        {"m1 $ n \"0\"", "\x06""off\t\t\t\t\t", "m1 $ off 0.25 (|+ n 12) $ n \"0\"", "off 0.25 (|+ n 12) $ |n \"0\""},
        {"d1 $ s \"kick\"", "\x06""overlay\t\t", "d1 $ overlay (s \"snare\") $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06""sew\t\t", nullptr, "sew \"1 0\" {(s \"snare\")} $ s \"kick\""},
        {"d1 $ s \"kick\" # cutoff 800", "\x07\x01range\t\t\t", "d1 $ s \"kick\" # cutoff (range 200 4000 sine)", "s \"kick\" # cutoff (range 200 4000 {sine})"},
        {"d1 $ s \"kick\"", "\x06\x14""euclidfull\n", nullptr, "euclidFull {3} 8 (s \"snare\") $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06\x14" "rev\x1b", "d1 $ s \"kick\"", "|s \"kick\""},
    };
    for (const Case& t : kCases) {
        Editor ed(gProg, gCp, gUndo, sizeof gUndo);
        for (int i = 0; i < kInstrumentSlots; i++) ed.setInstrument(i, i == 0 ? "kick" : i == 1 ? "snare" : i == 2 ? "hat" : "");
        ed.setCursorMode(true);
        ed.setTextMode(true);
        Label err;
        gProg.clear();
        if (*t.start) ed.loadText(t.start, (int)strlen(t.start), err);
        ed.textSync();
        for (const char* k = t.keys; *k; k++) key(ed, *k);
        const std::string got = fileOf(ed);
        const std::string text = shown(ed);
        if ((!t.want || got == t.want) && (!t.text || text == t.text)) {
            pass++;
        } else {
            fail++;
            printf("FAIL text [");
            for (const char* k = t.keys; *k; k++) printf(*k < ' ' ? "\\x%02x" : "%c", *k);
            printf("]\n  got  %s\n  want %s\n  text %s\n  want %s\n  msg  %s\n", got.c_str(), t.want ? t.want : "-", text.c_str(),
                   t.text ? t.text : "-", ed.message().c_str());
        }
    }

    // random keys: the file always loads (parses and type-checks) as it stands
    static const char kKeys[] = "sngf 0123.-~*/!@?(),|[]<>{}\"#$+'katherowlds\t\t\n\n\b\b\x1b\x01\x01\x02\x02\x02\x03\x04\x05\x06\x07\x0e\x0f\x0f\x10\x11\x11\x12\x13\x14\x15\x15\x16";
    uint32_t r = 12345;
    int bad = 0;
    for (int run = 0; run < 150 && !bad; run++) {
        Editor ed(gProg, gCp, gUndo, sizeof gUndo);
        ed.setCursorMode(true);
        ed.setTextMode(run % 8 != 7);
        ed.setWrapCols(run % 2 ? 24 : 0);
        Label err;
        gProg.clear();
        const char* start = run % 3 == 0 ? "" : run % 3 == 1 ? "d1 $ every 4 (fast 2) $ s \"bd [sd hh]*2 <cp bd>\" # gain 0.8" : "m1 $ n \"0 .. 7\" # legato 0.5";
        if (*start) ed.loadText(start, (int)strlen(start), err);
        std::string typed;
        for (int k = 0; k < 120; k++) {
            r = r * 1664525 + 1013904223;
            const char c = kKeys[(r >> 12) % (sizeof kKeys - 1)];
            if (ed.menuOpen() && run % 2) ed.act(Action::Cancel);
            key(ed, c);

            typed += c;
            const std::string f = fileOf(ed);
            Error e;
            gAgain.clear();
            bool hole = false;
            if (!parseFile(gAgain, f.c_str(), (int)f.size(), e) || !checkProgram(gAgain, e) || [&] {
                    for (int i = 1; i < gAgain.nodeEnd(); i++) hole |= gAgain.at((uint16_t)i).kind == Kind::Hole;
                    return hole;
                }()) {
                printf("FAIL text: run %d invalid after %d keys: %s\n  %s\n  keys:", run, k + 1, e.msg, f.c_str());
                for (char x : typed) printf(x < ' ' ? "\\x%02x" : "%c", x);
                printf("\n");
                bad++;
                break;
            }
        }
    }
    bad ? fail++ : pass++;
}
