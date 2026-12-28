// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Free typing (tidal/editor/editor_draft.cpp): what a run of keys makes, and
// that the code is valid after every one of them (random keys).
#include <stdio.h>
#include <string.h>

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
// \x03 / \x04 Up / Down, \x05 undo, \x06 the block's $, else typed
void key(Editor& ed, char c) {
    switch (c) {
        case '\t': ed.draftTab(); break;
        case '\n': ed.act(Action::Confirm); break;
        case '\b': ed.act(Action::Backspace); break;
        case '\x1b': ed.act(Action::Cancel); break;
        case '\x01': ed.act(Action::Left); break;
        case '\x02': ed.act(Action::Right); break;
        case '\x03': ed.act(Action::Up); break;
        case '\x04': ed.act(Action::Down); break;
        case '\x05': ed.act(Action::Undo); break;
        case '\x06': ed.act(Action::Home), ed.act(Action::Right); break;
        default: ed.typeText(c);
    }
}

}  // namespace

void testDraft(int& pass, int& fail) {
    struct Case {
        const char* start;
        const char* keys;
        const char* want;  // the file after them
    };
    static const Case kCases[] = {
        // the plan's table
        {"", "s\t", "d1 $ s \"kick\""},
        {"", "s\tsn\t", "d1 $ s \"snare\""},
        {"", "s\tsn\t [", "d1 $ s \"snare [~]\""},
        {"", "s\tsn\t [hat hat]", "d1 $ s \"snare [hat hat]\""},
        {"", "s\tsn\t [hat hat]*2 ", "d1 $ s \"snare [hat hat]*2\""},
        // typed out in full, with the closing quote
        {"", "s \"kick*2 snare(3,8) ~ <hat kick>\"", "d1 $ s \"kick*2 snare(3,8) ~ <hat kick>\""},
        {"", "n \"0 .. 7\" # s \"kick\"", "d1 $ n \"0 .. 7\" # s \"kick\""},
        {"", "s \"kick:3 hat?\" # gain 0.8 # room 0.2 ", "d1 $ s \"kick:3 hat?\" # gain 0.8 # room 0.2"},
        {"", "s \"hat*<2 3> kick!2\" # n \"-1 3\"", "d1 $ s \"hat*<2 3> kick!2\" # n \"-1 3\""},
        // | and , : a new layer, typed over its ~; the rest of the group moves into it
        {"", "s \"kick | snare\"", "d1 $ s \"[kick | snare]\""},
        {"", "s \"kick|snare|hat hat\"", "d1 $ s \"[kick | snare | hat hat]\""},
        {"", "s \"[kick|snare] hat\"", "d1 $ s \"[kick | snare] hat\""},
        {"", "s \"[kick | snare]*2 hat\" # gain 0.8 ", "d1 $ s \"[kick | snare]*2 hat\" # gain 0.8"},
        {"", "s \"[kick|[snare hat]]\"", "d1 $ s \"[kick | [snare hat]]\""},
        {"", "n \"0, 7\"", "d1 $ n \"[0, 7]\" # voices 2"},
        {"", "n \"<0 1, 7>\"", "d1 $ n \"<0 1, 7>\" # voices 2"},
        {"d1 $ s \"kick hat\"", "\x06\x02\x02\x02\x02|", "d1 $ s \"[kick | hat]\""},
        {"", "s \"[kick, snare | ", "d1 $ s \"[kick, snare]\" # voices 2"},  // not both in one group
        {"", "s \"| kick\"", "d1 $ s \"kick\""},
        // a bracket first in the string, and one in another
        {"", "s \"[kick snare] hat\"", "d1 $ s \"[kick snare] hat\""},
        {"", "s \"<[kick snare] hat>\"", "d1 $ s \"<[kick snare] hat>\""},
        // operators after the closing quote
        {"", "n \"0 3\" |+| n \"12\"", "d1 $ n \"0 3\" |+| n \"12\""},
        {"", "n \"0 3\" |+ n 12 ", "d1 $ n \"0 3\" |+ n \"12\""},
        {"", "n \"0 3\" + n 12 ", "d1 $ n \"0 3\" + n \"12\""},
        // functions in front, one after the other
        {"d1 $ s \"kick\"", "\x06" "fas\t4 rev\t", "d1 $ fast 4 $ rev $ s \"kick\""},
        {"d1 $ fast 2 $ s \"kick\"", "\x06\x02slow\t3\n", "d1 $ slow 3 $ s \"kick\""},
        {"d1 $ s \"kick\" # gain 1", "\x06\x02\x02\x02\x02\x02\x02\x02\x02\x02room\t", "d1 $ s \"kick\" # room 0.3"},
        // an example the track can't play gives way to one it can
        {"m1 $ n \"0 3\"", "\x06off\t", "m1 $ off 0.25 (|+ n 12) $ n \"0 3\""},
        // Down picks another suggestion; Backspace edits; Esc drops
        {"d1 $ s \"kick\"", "\x06" "fas\x1b", "d1 $ s \"kick\""},
        {"d1 $ s \"kick\"", "\x06" "fasx\b\t", "d1 $ fast 2 $ s \"kick\""},
        // one that doesn't fit changes nothing
        {"d1 $ s \"kick\"", "\x06zzz\n\t", "d1 $ s \"kick\""},
        // brackets: Right takes steps in, Left lets them go, Esc drops it
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x02[", "d1 $ s \"[kick] hat snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x02[\x02]", "d1 $ s \"[kick hat] snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x02[\x02\x02\x01\n*2 ", "d1 $ s \"[kick hat]*2 snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x02[\x02\x02\x02\x02\x1b", "d1 $ s \"kick hat snare\""},
        {"d1 $ s \"kick hat snare\"", "\x06\x02\x02\x02\x02\x02\x02\x02]\x01\n", "d1 $ s \"[kick hat] snare\""},
        {"d1 $ s \"kick hat\"", "\x06\x02\x02\x02\x02<\x02\x05", "d1 $ s \"kick hat\""},
    };
    for (const Case& t : kCases) {
        Editor ed(gProg, gCp, gUndo, sizeof gUndo);
        for (int i = 0; i < kInstrumentSlots; i++) ed.setInstrument(i, i == 0 ? "kick" : i == 1 ? "snare" : i == 2 ? "hat" : "");
        ed.setCursorMode(true);
        Label err;
        gProg.clear();
        if (*t.start) ed.loadText(t.start, (int)strlen(t.start), err);
        for (const char* k = t.keys; *k; k++) key(ed, *k);
        const std::string got = fileOf(ed);
        if (got == t.want) {
            pass++;
        } else {
            fail++;
            printf("FAIL draft [%s]\n  got  %s\n  want %s\n  msg  %s\n", t.keys, got.c_str(), t.want, ed.message().c_str());
        }
    }

    // random keys: the file always loads (parses and type-checks) as it stands
    static const char kKeys[] = "sngf 0123.-~*/!@?(),|[]<>{}\"#$+'katherowlds\t\t\n\n\b\b\x1b\x01\x01\x02\x02\x02\x03\x04\x05\x06";
    uint32_t r = 12345;
    int bad = 0;
    for (int run = 0; run < 150 && !bad; run++) {
        Editor ed(gProg, gCp, gUndo, sizeof gUndo);
        ed.setCursorMode(run % 4 != 3);
        Label err;
        gProg.clear();
        const char* start = run % 3 == 0 ? "" : run % 3 == 1 ? "d1 $ every 4 (fast 2) $ s \"bd [sd hh]*2 <cp bd>\" # gain 0.8" : "m1 $ n \"0 .. 7\" # legato 0.5";
        if (*start) ed.loadText(start, (int)strlen(start), err);
        std::string typed;
        for (int k = 0; k < 120; k++) {
            r = r * 1664525 + 1013904223;
            const char c = kKeys[(r >> 12) % (sizeof kKeys - 1)];
            if (ed.menuOpen()) ed.act(Action::Cancel);
            key(ed, c);
            typed += c;
            const std::string f = fileOf(ed);
            Error e;
            gAgain.clear();
            if (!parseFile(gAgain, f.c_str(), (int)f.size(), e) || !checkProgram(gAgain, e) || f.find("??") != std::string::npos) {
                printf("FAIL draft: run %d invalid after %d keys: %s\n  %s\n  keys:", run, k + 1, e.msg, f.c_str());
                for (char x : typed) printf(x < ' ' ? "\\x%02x" : "%c", x);
                printf("\n");
                bad++;
                break;
            }
        }
    }
    bad ? fail++ : pass++;
}
