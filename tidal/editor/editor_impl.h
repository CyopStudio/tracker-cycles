// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Internal to the editor's sources (editor*.cpp, cursor.cpp): the includes
// they share and the helpers more than one of them uses. Not part of the
// editor's interface (that is editor.h).
//
// The device builds all of them as one translation unit
// (core/tidal/tc_editor.cpp), so a file-static name must be unique across
// these files; anything used by two files is declared here, in namespace
// tc::ed, and defined once.
#pragma once

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "../core/check.h"
#include "../core/library.h"
#include "../core/mapping.h"
#include "../core/midi_ident.h"
#include "../core/parse.h"
#include "../core/render.h"
#include "../core/sample_pool.h"
#include "editor.h"
#include "keyboard.h"

namespace tc {
// parseExpr for code an edit brings in (a menu item, the clipboard): the values
// in its E1(4) are left out, the encoders stay where they stand
inline uint16_t parseCode(Program& p, const char* s, int n, Error& e) {
    const uint16_t x = parseExpr(p, s, n, e);
    encodersTyped(p, x, nullptr, 0);
    return x;
}
uint16_t stepOf(const Program& p, uint16_t n);  // editor_pads.cpp (also used by cursor.cpp)

// editor_perform.cpp
const char* perfCode(int col, const PerfMove& m, bool& suffix);  // both: valid until the next call
const char* perfLabel(int col, int row, const PerfMove* m);
const char* perfColumn(int col);
const char* perfWhenName(int when);
const char* launchWhenName(const Editor& ed, int when);
int perfByOrder(const PerfMove* mv, int slot, int8_t* cols);
bool timeFn(const TimePart& t, int i, Str<24>& out);  // editor_time.cpp
const char* timeWhenName(const Editor& ed, int when);
const char* timeColumn(int col);

namespace ed {
uint16_t firstNumber(const Program& p, uint16_t n);  // editor_edits.cpp
EditSpec spec(EditKind k, uint16_t target, const Text& code);  // editor.cpp
uint16_t valueOf(const Program& p, uint16_t step);  // editor_pads.cpp
const char* controlDefault(const char* name);  // editor.cpp
uint16_t findControlApp(const Program& p, uint16_t n, const char* name);  // editor_pads.cpp
int menuKeyCmp(const char* a, const char* b);  // editor_menus.cpp: the order of the menus
bool nameIn(const char* n, std::initializer_list<const char*> names);  // editor_jog.cpp
bool usesLet(const Program& p, uint16_t n, uint16_t let, int depth = 0);  // editor_lets.cpp: n's code names it
// characters of a text (free typing)
inline bool chAlnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
inline bool chSpace(char c) { return c == ' ' || c == '\n'; }
inline bool isSection(Kind k) { return k == Kind::SectionL || k == Kind::SectionR; }  // (|+ n 12), (0.25 ~>)
inline Text slotName(int s) {  // d1..d8, m1..m8 (the lets page: let)
    Text r;
    if (s == kLetSlot) return r = "let", r;
    return r.printf("%c%d", slotPrefix(s), slotNumber(s)), r;
}
}  // namespace ed
using namespace ed;
}  // namespace tc
