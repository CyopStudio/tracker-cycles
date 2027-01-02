// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
#include "controls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor_impl.h"
#include "../core/tree.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {

namespace {
struct CtlInfo {
    const char* name;
    const char* id;
    const char* fw;
};
const CtlInfo kInfo[] = {
    {"Screen 1", "s1", "interfaceButton0"},        {"Screen 2", "s2", "interfaceButton1"},
    {"Screen 3", "s3", "interfaceButton2"},        {"Screen 4", "s4", "interfaceButton3"},
    {"Screen 5", "s5", "interfaceButton4"},        {"Screen 6", "s6", "interfaceButton5"},
    {"Screen 7", "s7", "interfaceButton6"},        {"Screen 8", "s8", "interfaceButton7"},
    {"Params", "params", "interfaceButtonParams"}, {"Perform", "perform", "interfaceButtonPerformance"},
    {"File", "file", "interfaceButtonFile"},       {"Config", "config", "interfaceButtonConfig"},
    {"Master", "master", "interfaceButtonMaster"}, {"Smp Load", "smpload", "interfaceButtonSampleLoad"},
    {"Smp Play", "smpplay", "interfaceButtonSamplePlay"}, {"Smp Edit", "smpedit", "interfaceButtonSampleEdit"},
    {"Smp Rec", "smprec", "interfaceButtonSampleRec"},    {"Song", "song", "interfaceButtonSong"},
    {"Note", "note", "interfaceButtonNote"},       {"Instrument", "instr", "interfaceButtonInstr"},
    {"FX1", "fx1", "interfaceButtonVol (FX1)"},          {"FX2", "fx2", "interfaceButtonFx (FX2)"},
    {"Pattern", "pattern", "interfaceButtonPattern"}, {"Play", "play", "interfaceButtonPlay"},
    {"Copy", "copy", "interfaceButtonCopy"},       {"Insert", "insert", "interfaceButtonInsert"},
    {"Up", "up", "interfaceButtonUp"},             {"Delete", "delete", "interfaceButtonDelete"},
    {"Rec", "rec", "interfaceButtonRec"},          {"Shift", "shift", "interfaceButtonShift"},
    {"Left", "left", "interfaceButtonLeft"},       {"Down", "down", "interfaceButtonDown"},
    {"Right", "right", "interfaceButtonRight"},    {"Jog +", "jog+", "interfacePot0 (+)"},
    {"Jog -", "jog-", "interfacePot0 (-)"},
};
static_assert(sizeof kInfo / sizeof kInfo[0] == (size_t)Control::Pad0, "kInfo must cover every button");

// pad names are formatted on demand (no 48-entry tables in RAM): the
// result is valid until the next few calls (callers use it at once)
const char* padText(const char* fmt, int i) {
    static char buf[4][8];
    static int next = 0;
    char* b = buf[next++ & 3];
    snprintf(b, sizeof buf[0], fmt, i + 1);
    return b;
}

Command act(Action a, const char* label) {
    Command c;
    c.type = Command::Act;
    c.action = a;
    c.label = label;
    return c;
}
}  // namespace

const char* ctlName(Control c) {
    if (isPad(c)) return padText("Pad %d", padIndex(c));
    return c < Control::Pad0 ? kInfo[(int)c].name : "?";
}
const char* ctlId(Control c) {
    if (isPad(c)) return padText("pad%d", padIndex(c));
    return c < Control::Pad0 ? kInfo[(int)c].id : "?";
}
const char* ctlFwName(Control c) {
    if (isPad(c)) return "interfacePad";
    return c < Control::Pad0 ? kInfo[(int)c].fw : "?";
}
bool ctlFromId(const char* s, Control& out) {
    if (!strncmp(s, "pad", 3) && s[3] >= '1' && s[3] <= '9') {
        const int n = atoi(s + 3);
        if (n < 1 || n > kPadCols * kPadRows) return false;
        out = padCtl(n - 1);
        return true;
    }
    for (int i = 0; i < (int)Control::Pad0; i++)
        if (!strcmp(s, ctlId((Control)i))) {
            out = (Control)i;
            return true;
        }
    return false;
}

// Pads depend on context. On a number / note / rest in a numeric pattern
// they enter values (-12 top left .. 34, then a rest pad bottom right; 0
// starts the second row, so for n/note it's a keyboard from c4). Elsewhere, and
// always with Shift, the first 8 pads of the top row select d1..d8 (sample
// tracks) and the first 8 of the second row d9..d16 (MIDI). In an s /
// sound pattern they are the 48 instrument slots (no rest pad there).
Control slotPad(int s) {
    if (s < 0 || s >= tc::kSlots) return Control::Count;
    int row = s / tc::kSampleSlots, col = s % tc::kSampleSlots;
    return padCtl(row * kPadCols + col);
}

Control patternPad(int s, bool silence) {
    if (s < 0 || s >= tc::kSlots) return Control::Count;
    return padCtl((s / tc::kSampleSlots * 2 + silence) * kPadCols + s % tc::kSampleSlots);
}

// Perform mode: pads = moves (Shift: prepared), Screen keys = the tracks,
// Note / Instrument / FX1 / FX2 = when, the wheel = how much. Rec: the Screen
// keys mute instead.
static Command performCommand(const Editor& ed, Control c, bool shift) {
    Command k;
    const char* l = "";
    if (isPad(c)) {
        const int i = padIndex(c), col = i % kPadCols, row = i / kPadCols;
        if (ed.launchOpen()) {
            k.type = ed.launchCell(i, k.label) == LaunchCell::None ? Command::None : Command::Perf;
            k.key = i;
            return k;
        }
        k.key = kPerfPad0 + i;
        if (ed.timeOpen()) {
            if (ed.timeRow(row) < 0) return k;
            l = timeColumn(col);
        } else {
            const PerfMove& m = (shift ? ed.perfPrepared() : ed.perfMoves())[col];
            l = perfLabel(col, row, m.row == row ? &m : nullptr);
        }
    } else if (c <= Control::Screen7) {
        k.slot = (int)c + (shift != ed.launchMidi() ? kSampleSlots : 0);
        k.key = kPerfTrack0 + k.slot;
        const bool page = ed.launchOpen() || ed.timeOpen(), held = ed.perfMuting() || page;
        k.type = held ? Command::Mute : Command::Perf;
        k.label.printf("%s%s%s", !held ? "" : ed.muted(k.slot) ? "unmute "
                       : page && ed.slotState(k.slot) != SlotState::Playing ? "" : "mute ", slotName(k.slot).c_str(),
                       !held && ed.perfIn(k.slot) ? " in" : "");
        return k;
    } else {
        static constexpr struct {
            Control c;
            uint8_t key;
            const char* label;
        } kKeys[] = {{Control::Play, kPerfDrop, "DROP"},         {Control::Insert, kPerfKeep, "keep in code"},
                     {Control::Delete, kPerfClear, "clear all"}, {Control::Perform, kPerfToggle, "Time"},
                     {Control::JogUp, kPerfMore, "more"},        {Control::JogDown, kPerfLess, "less"},
                     {Control::Rec, kPerfMute, "mute"},          {Control::Song, kPerfLaunch, "Launch"},
                     // from here on: Launch
                     {Control::Play, kPerfDrop, "now"},          {Control::Insert, kPerfKeep, "save"},
                     {Control::Copy, kPerfKeep, "save"},         {Control::Delete, kPerfClear, "cancel"},
                     {Control::JogUp, kPerfMore, "down"},        {Control::JogDown, kPerfLess, "up"},
                     {Control::Down, kPerfMore, "down"},         {Control::Up, kPerfLess, "up"},
                     {Control::Rec, kPerfMute, "m tracks"},      {Control::Song, kPerfLaunch, "exit"},
                     {Control::Perform, kPerfToggle, "Moves"},
                     // and Time
                     {Control::Play, kPerfDrop, "in time"},      {Control::Insert, kPerfKeep, "keep in code"},
                     {Control::Delete, kPerfClear, "in time"},   {Control::Perform, kPerfToggle, "Moves"},
                     {Control::JogUp, kPerfMore, "longer"},      {Control::JogDown, kPerfLess, "shorter"},
                     {Control::Down, kPerfNext, "tracks"},       {Control::Up, kPerfPrev, "tracks"},
                     {Control::Song, kPerfLaunch, "Launch"}};
        constexpr uint8_t kFrom[] = {0, 8, 19, sizeof kKeys / sizeof *kKeys};  // by PerfPage
        const bool launch = ed.launchOpen(), time = ed.timeOpen();
        const int page = time ? 2 : launch;
        for (int i = kFrom[page]; i < kFrom[page + 1]; i++)
            if (kKeys[i].c == c) k.key = kKeys[i].key, l = kKeys[i].label;
        if (c == Control::Rec && ed.perfMuting()) l = "tracks";
        if (c == Control::Rec && ed.launchMidi()) l = "d tracks";
        if (c == Control::Perform && shift) k.key = kPerfClose, l = "exit";  // (what a keyboard's Esc is)
        if (c >= Control::Note && c <= Control::Fx2) {
            const int w = (int)c - (int)Control::Note;
            k.key = kPerfWhen0 + w;
            l = launch ? launchWhenName(ed, w) : time ? timeWhenName(ed, w) : perfWhenName(w);
        }
        if (k.key < 0) return k;
    }
    k.type = Command::Perf;
    k.label = l;
    return k;
}

bool leavesPerform(const Editor& ed, Control c) {
    return ed.performOpen() && c != Control::Perform && ((c >= Control::Params && c < Control::Song) || c == Control::Pattern);
}

Command controlCommand(const Editor& ed, Control c, bool shift) {
    const bool menu = ed.menuOpen();
    if (ed.keyboardOpen()) {
        // the Tracker's naming keyboard (keyboard.h): pads are keys, arrows
        // move the lit key, Screen 1 / Insert type it, Delete = Backspace,
        // jog moves the text cursor; Screen 2 clears, 7 cancels, 8 is OK
        if (isPad(c)) {
            Command k;
            k.type = Command::Key;
            k.key = kbd::kPadKey[padIndex(c)];
            const char ch = ed.kbdCaps() ? kbd::kBig[k.key] : kbd::kSmall[k.key];
            k.label = k.key == kbd::kKeyBackspace ? "Bksp" : k.key == kbd::kKeyCaps ? "Caps"
                    : k.key == kbd::kKeySpace     ? "Space" : Str<24>(&ch, 1);
            return k;
        }
        switch (c) {
            case Control::Left: return act(Action::Left, "key left");
            case Control::Right: return act(Action::Right, "key right");
            case Control::Up: return act(Action::Up, "key up");
            case Control::Down: return act(Action::Down, "key down");
            case Control::JogUp: return act(Action::WheelUp, "cursor >");
            case Control::JogDown: return act(Action::WheelDown, "cursor <");
            case Control::Screen0:
            case Control::Insert: return act(Action::KbdType, "Enter key");
            case Control::Screen1: return act(Action::KbdClear, "Clear");
            case Control::Delete: return act(Action::Delete, "Backspace");
            case Control::Screen6: return act(Action::KbdCancel, "Cancel");
            case Control::Screen7: return act(Action::KbdOk, "OK");
            default: return {};
        }
    }
    if (ed.playHeld()) {
        // Pattern held: a row each to mute / unmute (Shift: solo) and to silence d1-d8, then m1-m8 (patternPad()); Delete cancels
        if (isPad(c)) {
            int i = padIndex(c), row = i / kPadCols, col = i % kPadCols;
            if (col < tc::kSampleSlots) {
                const bool silence = row & 1;
                Command k;
                k.type = silence ? Command::Silence : Command::Mute;
                k.slot = row / 2 * tc::kSampleSlots + col;
                k.label.printf(silence ? "silence %c%d" : "mute %c%d", tc::slotPrefix(k.slot), tc::slotNumber(k.slot));
                return k;
            }
            if (i == kUnmuteAllPad) return act(Action::UnmuteAll, "unmute all");
            return {};
        }
        if (c == Control::Delete) {  // Pattern held
            if (shift) return act(Action::PageDelete, "delete page");
            return act(Action::PlayCancel, "cancel");
        }
        if (c == Control::Config && shift) return act(Action::PageRename, "rename page");
        // the soft keys: the pages (Screen 1 / 8 scroll past 8), "+ page" after the last
        if (c >= Control::Screen0 && c <= Control::Screen7) {
            Command k;
            k.key = ed.pageKey((int)c - (int)Control::Screen0);
            if (k.key == Editor::kPageKeyNone) return k;
            k.type = Command::Page;
            if (k.key == Editor::kPageKeyNew) k.label = "+ page";
            else if (k.key == Editor::kPageKeyPrev) k.label = "<";
            else if (k.key == Editor::kPageKeyNext) k.label = ">";
            else  // [the page shown], * = something of it plays
                k.label.printf(k.key == ed.page() ? "[%s]%s" : "%s%s", ed.pageName(k.key), ed.pagePlaying(k.key) ? " *" : "");
            return k;
        }
        return {};
    }
    if (ed.performOpen() && !leavesPerform(ed, c)) return performCommand(ed, c, shift);
    if (ed.instrHeld()) {  // Instrument held: Screen 1-8 = banks A-H, the pads = the bank's slots
        Command k;
        if (c >= Control::Screen0 && c <= Control::Screen7) {
            k.type = Command::Bank;
            k.key = (int)c - (int)Control::Screen0;
            const int used = ed.bankUsed(k.key);
            k.label.printf(k.key == ed.bank() ? "[Bank %c]" : "Bank %c", bankLetter(k.key));
            if (used) k.label += " " + Str<24>(tnum(used).c_str());
        } else if (isPad(c)) {
            k.type = Command::Instrument;
            k.instrument = padIndex(c);
            k.label = ed.midiSlot() ? ed.midiName(k.instrument) : ed.instrument(k.instrument);
        }
        return k;
    }
    if (isPad(c)) {
        int i = padIndex(c), row = i / kPadCols, col = i % kPadCols;
        if (!shift && ed.padInstruments()) {
            // instrument mode (s / sound patterns): pad N = instrument slot N
            Command k;
            k.type = Command::Instrument;
            k.instrument = i;
            k.label = ed.padSound(i);
            return k;
        }
        if (!shift && ed.padBool()) {
            // Bool patterns (acc, slid, time, struct): pad 1 = 0, pad 2 = 1,
            // the bottom right pad (48) = a rest; the others do nothing
            if (i != 0 && i != 1 && i != kRestPad) return {};
            Command k;
            k.type = Command::Number;
            k.rest = i == kRestPad;
            k.number = i;
            k.label = k.rest ? "~" : i ? "1" : "0";
            return k;
        }
        if (!shift && ed.padNumeric()) {
            Command k;
            k.type = Command::Number;
            k.rest = i == kRestPad;
            k.number = padNumber(i);
            if (k.rest) k.label = "~";
            else k.label.printf("%d", k.number);
            return k;
        }
        if (row < 2 && col < tc::kSampleSlots) {
            Command k;
            k.type = Command::Slot;
            k.slot = row * tc::kSampleSlots + col;
            k.label.printf("%c%d", tc::slotPrefix(k.slot), tc::slotNumber(k.slot));
            return k;
        }
        return {};
    }
    if (menu) {
        // Menus: jog or arrows move, Play / Screen 8 apply, Screen 1 closes.
        switch (c) {
            case Control::JogUp: return shift ? act(Action::WheelUpFast, "+8 items") : act(Action::WheelUp, "next item");
            case Control::JogDown:
                return shift ? act(Action::WheelDownFast, "-8 items") : act(Action::WheelDown, "prev item");
            case Control::Up: return act(Action::Up, "prev item");
            case Control::Left: return act(Action::Left, "prev item");
            case Control::Down: return act(Action::Down, "next item");
            case Control::Right: return act(Action::Right, "next item");
            case Control::Play: return act(Action::Confirm, "OK");
            case Control::Pattern: return act(Action::Confirm, "OK");
            case Control::Screen7: return act(Action::Confirm, "OK");
            case Control::Screen0: return act(Action::Cancel, "Cancel");
            default: return {};
        }
    }
    switch (c) {
        case Control::Left:
            if (shift && ed.canSelect()) return act(Action::SelLeft, "select <");
            return act(Action::Left, ed.cursorMode() ? "prev token" : "prev sibling");
        case Control::Right:
            if (shift && ed.canSelect()) return act(Action::SelRight, "select >");
            return act(Action::Right, ed.cursorMode() ? "next token" : "next sibling");
        case Control::Up:
            return shift ? act(Action::BlockUp, "block up") : act(Action::Up, ed.cursorMode() ? "line up" : "parent");
        case Control::Down:
            return shift ? act(Action::BlockDown, "block down")
                         : act(Action::Down, ed.cursorMode() ? "line down" : "first child");
        // Rec: cursor mode <-> tree mode (UI v3 D)
        case Control::Rec: return act(Action::ToggleCursorMode, ed.cursorMode() ? "tree mode" : "cursor mode");
        case Control::JogUp: return shift ? act(Action::WheelUpFast, "value ++") : act(Action::WheelUp, "value +");
        case Control::JogDown: return shift ? act(Action::WheelDownFast, "value --") : act(Action::WheelDown, "value -");
        // Play acts as a modifier (press / release, see press()); the label
        // says what releasing it alone does
        // Pattern is the mute modifier (press / release, see press()), Play
        // evaluates (RC14 user: swapped, Play on a block is "evaluate");
        // the label says what releasing Pattern alone does
        case Control::Pattern: {
            Command k;  // no action: press() / release() handle it
            k.label = shift ? "solo / hush" : "mute / unmute all";
            return k;
        }
        case Control::Insert: return shift ? act(Action::Home, "Home") : act(Action::Insert, "Insert");
        case Control::Delete:
            if (shift) return ed.cursorMode() ? act(Action::Backspace, "Backspace") : act(Action::Unwrap, "Unwrap");
            return act(Action::Delete, "Delete");
        case Control::Copy: return shift ? act(Action::Paste, "Paste") : act(Action::Copy, "Copy");
        case Control::Note: return shift ? act(Action::MenuChords, "chord") : act(Action::JumpNotes, "n pattern");
        case Control::Instr:  // on a sample name: pick another (Mini RC3 notes); else to the s pattern
            if (shift && ed.onEmptySlot()) return act(Action::MenuTemplates, "templates");  // Templates.txt
            if (shift) return act(Action::NextSounds, "next voice");  // the next s / drum pattern (stack voices)
            if (ed.cursorOnSample()) return act(Action::MenuSamples, "samples");
            return act(Action::JumpSamples, "s pattern");
        // Shift+FX1: the lets that fit here; Shift+FX2: the lets page <-> the code
        case Control::Fx1: return shift ? act(Action::MenuLets, "lets") : act(Action::MenuModifiers, "functions");
        case Control::Fx2:
            if (shift) return act(Action::LetsPage, ed.letsPage() ? "code" : "lets page");
            return act(Action::MenuFx, "effects");
        case Control::Play:
            if (shift && !ed.onCps() && !ed.letsPage()) return act(Action::SilenceSlot, "Silence dN");
            return act(Action::Evaluate, ed.onCps() ? "Send tempo" : "Evaluate");
        // Params stays free (the instrument parameters); comments are on
        // Shift+Config
        // Song: launch menu; Shift+Song: setcps (the Tracker's tempo is on
        // its Song screen); Master stays for the master settings
        // Sample Loader opens the stock loader (the device leaves the editor)
        case Control::Song:
            if (shift) return act(Action::JumpCps, ed.onCps() ? "back" : "setcps");
            return act(Action::MenuLaunch, "launch");
        // Screen 1-8: $ # [] <> {} () | |+ (functions, controls, brackets at
        // once, | menu, operators); with Shift the step marks (below)
        case Control::Screen0:
        case Control::Screen1:
        case Control::Screen2:
        case Control::Screen3:
        case Control::Screen4:
        case Control::Screen5:
        case Control::Screen6:
        case Control::Screen7:
            if (!shift) {
                static const char* const kLabel[8] = {"$", "#", "[ ]", "< >", "{ }", "( )", "|", "|+"};
                const int q = (int)c - (int)Control::Screen0;
                return act((Action)((int)Action::Struct1 + q), kLabel[q]);
            }
            break;
        default: break;
    }
    switch (c) {
        // RC19 notes: Shift+Screen 1-8 = * / ! @ , "" (?|..|\n) Ctrl+Z
        // (the quick controls # gain / room / delay / shape and the context
        // buttons keep their actions, no key)
        case Control::Screen0: return act(Action::StepFast, "*");
        case Control::Screen1: return act(Action::StepSlow, "/");
        case Control::Screen2: return act(Action::StepRepeat, "!");
        case Control::Screen3: return act(Action::StepWeight, "@");
        case Control::Screen4: return act(Action::StepStack, ",");
        case Control::Screen5: return act(Action::ToPattern, "\"\"");
        case Control::Screen6: return act(Action::Shift7, ed.shift7Label().c_str());
        case Control::Screen7: return act(Action::Undo, "Ctrl+Z");
        case Control::Perform: {
            Command k;
            k.type = Command::Perf;
            k.key = shift ? kPerfLaunch : kPerfToggle;
            k.label = shift ? "launch" : "perform";
            return k;
        }
        case Control::File: return act(Action::Save, "Save");
        case Control::Config:
            if (shift) return act(Action::EditComment, ed.letsPage() ? "rename let" : "comment");
            return act(Action::ToggleTrackerMode, "Trk mode");
        default: return {};
    }
}

bool controlFor(const Editor& ed, Action a, Control& c, bool& shift) {
    if (a == Action::NextSlot || a == Action::PrevSlot) {
        int s = (ed.slot() + (a == Action::NextSlot ? 1 : tc::kSlots - 1)) % tc::kSlots;
        c = slotPad(s);
        shift = true;
        return true;
    }
    for (int sh = 0; sh < 2; sh++)
        for (int i = 0; i < (int)Control::Pad0; i++) {
            Command k = controlCommand(ed, (Control)i, sh);
            if (k.type == Command::Act && k.action == a) {
                c = (Control)i;
                shift = sh;
                return true;
            }
        }
    return false;
}

bool press(Editor& ed, Control c, bool shift) {
    if (leavesPerform(ed, c)) ed.perfKey(kPerfClose, false);
    if (c == Control::Pattern && !ed.menuOpen() && !ed.playHeld()) {  // the mute modifier
        ed.playDown(shift);
        return true;
    }
    if (c == Control::Instr && !shift && !ed.performOpen() && !ed.menuOpen() && !ed.keyboardOpen() && !ed.playHeld() && !ed.instrHeld()) {
        ed.instrDown();  // what it did before 1.2 on release, if nothing was picked
        return true;
    }
    Command k = controlCommand(ed, c, shift);
    switch (k.type) {
        case Command::Act: ed.act(k.action); return true;
        case Command::Slot: ed.gotoSlot(k.slot); return true;
        case Command::Number:
            ed.enterNumber(k.number, k.rest);
            if (!k.rest) ed.entryPadDown(padIndex(c));  // held: the next pads make a chord
            return true;
        case Command::Instrument:
            if (ed.instrHeld()) ed.borrowInstrument(k.instrument);
            else ed.enterInstrument(k.instrument);
            ed.entryPadDown(padIndex(c));
            return true;
        case Command::Mute: ed.mutePad(k.slot); return true;
        case Command::Silence: ed.silencePad(k.slot); return true;
        case Command::Page: ed.pressPageKey(k.key); return true;
        case Command::Bank: ed.pressBankKey(k.key); return true;
        case Command::Key: ed.kbdKey(k.key); return true;
        case Command::Perf: ed.perfKey(k.key, shift); return true;
        default: return false;
    }
}

void release(Editor& ed, Control c) {
    if (c == Control::Pattern) ed.playUp();
    if (c == Control::Instr) ed.instrUp();
    if (isPad(c)) ed.entryPadUp(padIndex(c)), ed.perfRelease(padIndex(c));
}

PadLight padLight(const Editor& ed, int pad, bool shift) {
    const Command k = controlCommand(ed, padCtl(pad), shift);
    switch (k.type) {
        case Command::Slot:
        case Command::Mute: {
            const SlotState s = ed.slotState(k.slot);
            if (s == SlotState::Error) return PadLight::Blink;
            if (k.type == Command::Slot && k.slot == ed.slot()) return PadLight::Front;
            if (ed.muted(k.slot)) return PadLight::Dim;
            if (s == SlotState::Playing) return PadLight::Back;
            return s == SlotState::Edited ? PadLight::Dim : PadLight::Off;
        }
        case Command::Silence: return ed.slotPlays(k.slot) ? PadLight::Front : PadLight::Off;
        case Command::Number: {
            int v;
            if (k.rest ? ed.cursorRest() : (ed.cursorInt(v) && v == k.number)) return PadLight::Front;
            return k.number == 0 && !k.rest ? PadLight::Dim : PadLight::Off;
        }
        case Command::Instrument:
            if (ed.cursorInstrument() == k.instrument) return PadLight::Front;
            return k.label.empty() ? PadLight::Off : PadLight::Dim;
        case Command::Perf:
            if (ed.launchOpen()) {
                Str<24> name;
                const LaunchCell l = ed.launchCell(pad, name);
                return l == LaunchCell::Playing ? PadLight::Front : l == LaunchCell::Queued ? PadLight::Blink
                     : l == LaunchCell::Ready ? PadLight::Dim : PadLight::Off;
            }
            if (ed.timeOpen()) {
                const int row = pad / kPadCols, cell = ed.timeHead(row) >> 2, col = pad % kPadCols;
                return ed.timeLit(pad) ? PadLight::Front : col == cell ? PadLight::Back
                     : col < kSampleSlots && ed.timeNotes(row) >> (col * 4) & 15 ? PadLight::Dim : PadLight::Off;
            }
            if (ed.perfMoves()[pad % kPadCols].row == pad / kPadCols) return PadLight::Front;
            return ed.perfPrepared()[pad % kPadCols].row == pad / kPadCols ? PadLight::Dim : PadLight::Off;
        case Command::Key: return k.key == ed.kbdSel() ? PadLight::Front : PadLight::Dim;
        case Command::Act:
            if (k.action != Action::UnmuteAll) return PadLight::Off;
            for (int s = 0; s < kSlots; ++s)
                if (ed.muted(s)) return PadLight::Back;
            return PadLight::Dim;
        default: return PadLight::Off;
    }
}

bool typeChar(Editor& ed, char ch) {
    if (!ed.keyboardOpen()) return false;
    bool caps = false;
    const int key = kbd::keyFor(ch, caps);
    if (key < 0) return false;
    const bool letter = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
    const bool flip = letter && caps != ed.kbdCaps();
    if (flip) press(ed, padCtl(kbd::kKeyPad[kbd::kKeyCaps]), false);
    press(ed, padCtl(kbd::kKeyPad[key]), false);
    if (flip) press(ed, padCtl(kbd::kKeyPad[kbd::kKeyCaps]), false);
    return true;
}

}  // namespace tc
TC_COLD_END
