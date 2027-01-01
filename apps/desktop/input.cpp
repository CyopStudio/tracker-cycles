// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
#include "input.h"

namespace desk {

using tc::Action;
using tc::Control;

// Keys that repeat when held (OS key repeat); everything else acts once.
static bool repeats(Control c) {
    switch (c) {
        case Control::Left:
        case Control::Right:
        case Control::Up:
        case Control::Down:
        case Control::JogUp:
        case Control::JogDown:
        case Control::Delete:
            return true;
        default:
            return false;
    }
}

bool KeyInput::pressed(Control c, bool shift) {
    if (onControl) onControl(c, shift, c == Control::JogDown ? -1 : 1);
    return tc::press(ed_, c, shift);
}

void KeyInput::released(Control c) {
    if (onControl && c != Control::JogUp && c != Control::JogDown) onControl(c, false, 0);
    tc::release(ed_, c);
}

bool KeyInput::pressCtl(Control c, bool shift, const std::string& via, uint32_t ms) {
    const tc::Command cmd = tc::controlCommand(ed_, c, shift);
    bool did;
    if (tc::isPad(c)) {
        // the chord window: a pad joins the held pads only if it went down
        // soon enough after the chord's first pad; otherwise those count as
        // released (a rolled-over key is the next step, not a chord)
        // (perform mode has no chords: each pad is held as long as its key)
        if (!ed_.performOpen() && !pads_.empty() && (chordMs <= 0 || ms - chordStart_ > (uint32_t)chordMs)) releasePads();
        if (pads_.empty()) chordStart_ = ms;
        did = pressed(c, shift);
        pads_.push_back({0, c});  // released on its key up (or by the chord window)
    } else {
        did = pressed(c, shift);
        if (c != Control::Pattern) released(c);
    }
    lit = c;
    litAt = ms;
    last = via + " -> " + (shift ? "Shift+" : "") + tc::ctlName(c) + " -> " +
           (did ? std::string(cmd.label.c_str()) : std::string("(nothing here)"));
    return did;
}

void KeyInput::releasePads() {
    for (const auto& p : pads_) released(p.pad);
    pads_.clear();
}

bool KeyInput::runTarget(const Target& t, bool passShift, bool repeat, const std::string& via, uint32_t ms) {
    switch (t.kind) {
        case Target::Ctl: {
            if (repeat && !repeats(t.ctl)) return true;  // held: acts once
            const bool shift = t.shift || passShift;
            pressCtl(t.ctl, shift, via, ms);
            return true;
        }
        case Target::Act: {
            Control c;
            bool sh;
            if (!tc::controlFor(ed_, t.action, c, sh)) return false;  // try the next alternative
            if (repeat && !repeats(c)) return true;
            pressCtl(c, sh, via, ms);
            return true;
        }
        case Target::App: {
            if (typing && textCommand(t.app)) {
                last = via + " -> " + t.app;
                return true;
            }
            if (t.app == "valueup" || t.app == "valuedown") {  // Shift+Up / Down: the jog wheel (a menu: just Up / Down)
                if (ed_.menuOpen() || ed_.keyboardOpen()) return false;
                pressCtl(t.app == "valueup" ? Control::JogUp : Control::JogDown, false, via, ms);
                return true;
            }
            if (repeat) return true;
            if (trackCommand(t.app, via, ms)) return true;
            if (t.app == "hush") {  // = Shift+Pattern pressed and released alone
                pressed(Control::Pattern, true);
                released(Control::Pattern);
                last = via + " -> Shift+Pattern (alone) -> hush";
                return true;
            }
            if (t.app == "pads") {
                typing = !typing;
                ed_.setTextMode(typing);
                last = via + (typing ? " -> keys type code" : " -> keys are pads");
                return true;
            }
            if (t.app == "bar") {
                if (!typesText()) return false;
                text("|");
                return true;
            }
            if (t.app == "nextslot" || t.app == "prevslot") {
                ed_.act(t.app == "nextslot" ? Action::NextSlot : Action::PrevSlot);
                last = via + " -> " + (t.app == "nextslot" ? "next slot" : "previous slot");
                return true;
            }
            if (onApp && onApp(t.app)) {
                last = via + " -> " + t.app;
                return true;
            }
            return false;
        }
    }
    return false;
}

// The numpad's: `d1` .. `d8`, `m1` .. `m8` go to a block (with Pattern held they
// mute it), `mute` the block the cursor is in, `pageprev` / `pagenext`.
bool KeyInput::trackCommand(const std::string& app, const std::string& via, uint32_t ms) {
    (void)ms;
    if (app == "numpad") {
        numpad = !numpad;
        last = via + (numpad ? " -> numpad: tracks" : " -> numpad: numbers");
        return true;
    }
    if (app == "bankprev" || app == "banknext") {  // the page's instrument bank
        if (ed_.menuOpen()) ed_.act(Action::Cancel);
        ed_.stepBank(app == "banknext" ? 1 : -1);
        last = via + " -> bank " + tc::bankLetter(ed_.bank());
        return true;
    }
    if (app.find("encoder") != std::string::npos) {  // a knob's push; Ctrl + wheel turns it after that
        const bool shift = app[0] == 's';
        encoder_ = app.back() - '1';
        ed_.pushEncoder(encoder_, shift, ms);
        last = via + (shift ? " -> Shift + push encoder " : " -> push encoder ") + app.back();
        return true;
    }
    const bool slot = app.size() == 2 && (app[0] == 'd' || app[0] == 'm') && app[1] >= '1' && app[1] <= '8';
    if (!slot && app != "mute" && app != "pageprev" && app != "pagenext") return false;
    if (ed_.menuOpen()) ed_.act(Action::Cancel);
    if (slot || app == "mute") {
        const int s = slot ? (app[0] == 'm' ? 8 : 0) + app[1] - '1' : ed_.slot();
        const std::string name = (s < 8 ? "d" : "m") + std::to_string(s % 8 + 1);
        if (slot && !ed_.playHeld() && ed_.performOpen()) {
            pressCtl((Control)((int)Control::Screen0 + s % 8), s >= 8, via, ms);
        } else if (slot && !ed_.playHeld()) {
            ed_.gotoSlot(s);
            last = via + " -> " + name;
        } else {
            const bool was = ed_.muted(s);
            const bool held = ed_.playHeld();
            if (!held) pressed(Control::Pattern, false);  // muting is Pattern + a pad
            ed_.mutePad(s);
            if (!held) released(Control::Pattern);
            last = via + " -> " + name + (ed_.muted(s) == was ? "" : was ? " unmuted" : " muted");
        }
        return true;
    }
    const int n = ed_.pageCount(), to = (ed_.page() + (app == "pagenext" ? 1 : n - 1)) % n;
    last = via + (n > 1 ? app == "pagenext" ? " -> next page" : " -> previous page" : " -> (only one page)");
    if (n > 1) ed_.gotoPage(to);
    return true;
}

bool KeyInput::textCommand(const std::string& app) {
    using J = tc::Editor::TextJump;
    static const struct {
        const char* app;
        J to;
        bool select;
    } kJumps[] = {
        {"linestart", J::Home, false},   {"lineend", J::End, false},      {"prevword", J::PrevItem, false},
        {"nextword", J::NextItem, false}, {"selstart", J::Home, true},     {"selend", J::End, true},
        {"selprevword", J::PrevItem, true}, {"selnextword", J::NextItem, true}, {"selectall", J::All, true},
    };
    if (ed_.menuOpen() || ed_.keyboardOpen() || ed_.playHeld()) return false;
    for (const auto& j : kJumps)
        if (app == j.app) return ed_.textJump(j.to, j.select), true;
    if (app == "here") return ed_.openHere(), true;
    return app == "cut" && ed_.textCutOut();
}

// The keys that make a character (USB HID usages, as SDL's scancodes)
static bool charKey(int sc) {
    return (sc >= 4 && sc <= 39) || (sc >= 44 && sc <= 56) || sc == 100;
}

bool KeyInput::typesText() const { return ed_.keyboardOpen() || (typing && !ed_.playHeld() && !ed_.performOpen()); }

void KeyInput::keyDown(int sc, uint8_t mods, bool repeat, uint32_t ms) {
    if (sc == 41 && !mods && !repeat && ed_.performOpen()) return void(pressCtl(Control::Perform, true, "key Esc", ms));
    if (numpadKey(sc) && typesText() && (!numpad || ed_.keyboardOpen()) && !(mods & (kModCtrl | kModAlt))) {
        const char s[2] = {sc < 88 ? "/*-+"[sc - 84] : "1234567890."[sc - 89], 0};  // whatever Num Lock says
        return text(s);
    }
    if (typing && typesText() && !ed_.keyboardOpen() && !(mods & (kModCtrl | kModAlt))) {
        if (charKey(sc)) return;  // its character comes as text
        if (ed_.menuOpen()) {
            if (sc == 42 && ed_.menuFilterBack()) return void(last = "key Bksp -> the menu's filter");
        }
        const bool held = !ed_.menuOpen() && ed_.textBusy();
        const Action a = sc == 40 || sc == 88 ? Action::Confirm : sc == 41 ? Action::Cancel : Action::Left;
        if (held && a != Action::Left) {
            ed_.act(a);
            last = a == Action::Confirm ? "key Enter -> done typing" : "key Esc -> back";
            return;
        }
        if (sc == 43 && !(mods & kModShift) && ed_.typeTab()) {
            last = "key Tab -> take the suggestion";
            return;
        }
    }
    if (const Binding* h = km_.holdFor(sc)) {
        if (repeat) return;
        for (const auto& k : holds_)
            if (k.scancode == sc) return;
        const Control c = h->alts[0].ctl;
        const bool inMenu = ed_.menuOpen();
        pressCtl(c, h->alts[0].shift || (mods & kModShift), "key " + bindingName(*h), ms);
        // Pattern in a menu is OK (acts on press); out of one it's held
        if (!inMenu) holds_.push_back({sc, c});
        return;
    }
    bool passShift;
    const Binding* b = km_.find(sc, mods, passShift);
    std::string via = "key ";
    {
        Binding shown;
        shown.scancode = sc;
        shown.mods = mods & (uint8_t)~km_.holdMods();
        via += bindingName(shown);
    }
    if (!b) {
        if (!repeat) last = via + " -> (not mapped)";
        return;
    }
    for (const auto& t : b->alts)
        if (runTarget(t, passShift, repeat, via, ms)) return;
    if (!repeat) last = via + " -> (nothing here)";
}

void KeyInput::keyUp(int sc, uint32_t ms) {
    (void)ms;
    for (size_t i = 0; i < holds_.size(); i++)
        if (holds_[i].scancode == sc) {
            released(holds_[i].ctl);
            holds_.erase(holds_.begin() + (long)i);
            return;
        }
    // a pad key: released only if it's still part of the chord (else the
    // chord window already let it go)
    bool passShift;
    for (uint8_t mods : {(uint8_t)0, (uint8_t)kModShift}) {
        const Binding* b = km_.find(sc, mods, passShift);
        if (!b) continue;
        for (const auto& t : b->alts) {
            if (t.kind != Target::Ctl || !tc::isPad(t.ctl)) continue;
            for (size_t i = 0; i < pads_.size(); i++)
                if (pads_[i].pad == t.ctl) {
                    released(pads_[i].pad);
                    pads_.erase(pads_.begin() + (long)i);
                    return;
                }
        }
    }
}

// The encoder at the cursor, else the one last pushed.
void KeyInput::turnEncoder(int clicks, bool fine, uint32_t ms) {
    const int here = ed_.encoderAtCursor();
    ed_.turnEncoder(here >= 0 ? here : encoder_, clicks, fine, ms);
    last = std::string("Ctrl+wheel -> encoder ") + (char)('1' + (here >= 0 ? here : encoder_));
}

void KeyInput::wheel(int steps, bool shift) {
    const Control c = steps > 0 ? Control::JogUp : Control::JogDown;
    for (int n = 0; n < (steps > 0 ? steps : -steps); n++) pressCtl(c, shift, "wheel", litAt);
}

void KeyInput::text(const char* s) {
    for (; *s; s++) {
        char c = *s;
        // A US keyboard under the UK layout has no key for |: what its Shift+`
        // and Shift+3 give there (not signs in code) stand for | and #.
        if (c == '\xC2' && s[1]) {
            const char b = *++s;
            c = b == '\xAC' || b == '\xA6' ? '|' : b == '\xA3' ? '#' : 0;  // U+00AC, U+00A6, U+00A3
            if (!c) continue;
        }
        if (!ed_.keyboardOpen()) {
            if (c == '\\') c = '~';  // no sign in code; small US keyboards have no ` ~ key
            if (typesText()) ed_.typeText(c), last = std::string("type '") + c + "'";
            continue;
        }
        if (tc::typeChar(ed_, c)) last = std::string("type '") + c + "' -> its pad";
        else last = std::string("no Tracker key types '") + c + "'";
    }
}

bool KeyInput::usKey(int sc, bool shift, bool caps) {
    static const char kPlain[] = "1234567890", kShifted[] = "!@#$%^&*()";
    static const char kSigns[] = "-=[]\\\\;'`,./", kSignsShifted[] = "_+{}||:\"~<>?";  // usages 45-56
    char c = 0;
    if (sc >= 4 && sc <= 29) c = (char)((shift != caps ? 'A' : 'a') + sc - 4);
    else if (sc >= 30 && sc <= 39) c = shift ? kShifted[sc - 30] : kPlain[sc - 30];
    else if (sc == 44) c = ' ';
    else if (sc >= 45 && sc <= 56) c = shift ? kSignsShifted[sc - 45] : kSigns[sc - 45];
    else if (sc == 100) c = shift ? '|' : '\\';
    if (!c || !typesText()) return false;
    const char s[2] = {c, 0};
    text(s);
    return true;
}

void KeyInput::releaseAll() {
    releasePads();
    for (const auto& k : holds_) released(k.ctl);
    holds_.clear();
}

}  // namespace desk
