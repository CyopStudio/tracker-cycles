// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See typing.h.
#include "typing.h"

#include "editor.h"
#include "cold.h"

namespace tc {

static inline void typingBarrier() { __asm__ volatile("" ::: "memory"); }  // one core: the compiler must keep the order

bool TypingQueue::receive(uint8_t channel, uint8_t cc, uint8_t value) {
    if (channel != kTypingChannel || cc < kTypingCcChar || cc > kTypingCcMods) return false;
    if (cc == kTypingCcMods) {
        mods_ = value;
        return true;
    }
    const uint32_t h = head_;
    if (h - tail_ >= kSize) return true;  // full: the key is lost
    TypedKey& k = keys_[h % kSize];
    k.cc = cc;
    k.value = value;
    k.mods = mods_;
    typingBarrier();
    head_ = h + 1;
    return true;
}

bool TypingQueue::peek(TypedKey& k) const {
    if (tail_ == head_) return false;
    typingBarrier();
    k = keys_[tail_ % kSize];
    return true;
}

void TypingQueue::pop() {
    typingBarrier();
    if (tail_ != head_) tail_ = tail_ + 1;
}

void TypingQueue::clear() { tail_ = head_; }

void NoteQueue::receive(uint8_t note, bool on) {
    const uint32_t h = head_;
    if (h - tail_ >= kSize) {
        lost_ = true;
        return;
    }
    keys_[h % kSize] = (uint8_t)((note & 127) | (on ? 128 : 0));
    typingBarrier();
    head_ = h + 1;
}

bool NoteQueue::take(uint8_t& note, bool& on) {
    if (tail_ == head_) return false;
    typingBarrier();
    const uint8_t k = keys_[tail_ % kSize];
    note = k & 127, on = k & 128;
    typingBarrier();
    tail_ = tail_ + 1;
    return true;
}

bool NoteQueue::lost() {
    if (!lost_ || tail_ != head_) return false;  // after those that came before
    lost_ = false;
    return true;
}

bool EncoderInput::receive(uint8_t channel, uint8_t cc, uint8_t value) {
    if (channel != kTypingChannel || cc < kEncoderCcTurn || cc >= kEncoderCcPush + kEncoders) return false;
    const int i = (cc - kEncoderCcTurn) % kEncoders;
    const uint8_t bit = (uint8_t)(1u << i);
    if (cc < kEncoderCcPush) {
        volatile uint16_t& t = total_[i][held_ & bit ? 1 : 0];
        t = (uint16_t)(t + value - 64);
        turned_ |= bit;
    } else if (value >= 64) {
        held_ |= bit;
        turned_ &= (uint8_t)~bit;
    } else {
        if ((held_ & bit) && !(turned_ & bit)) total_[i][2] = (uint16_t)(total_[i][2] + 1);
        held_ &= (uint8_t)~bit;
    }
    return true;
}

bool EncoderInput::take(int i, Moved& m) {
    int d[3];
    for (int k = 0; k < 3; k++) {
        const uint16_t t = total_[i][k];
        d[k] = (int16_t)(t - seen_[i][k]);
        seen_[i][k] = t;
    }
    m.clicks = d[0], m.fine = d[1], m.pushes = d[2];
    return d[0] || d[1] || d[2];
}

}  // namespace tc

TC_COLD_BEGIN
namespace tc {
namespace {

constexpr char kBackspaceCh = 8, kTabCh = 9, kEnterCh = 13, kEscCh = 27, kDeleteCh = 127;

TypedAction typedPress(Control c, bool shift = false) {
    TypedAction a;
    a.type = TypedAction::Press;
    a.ctl = c;
    a.shift = shift;
    return a;
}

// the control that does `act` here, if any
TypedAction intentOf(const Editor& ed, Action act) {
    Control c;
    bool shift;
    return controlFor(ed, act, c, shift) ? typedPress(c, shift) : TypedAction();
}

TypedAction navKey(const Editor& ed, uint8_t v, bool ctrl) {
    if (ed.keyboardOpen()) {  // the text cursor (the letters are typed, not picked)
        if (v == kNavLeft) return typedPress(Control::JogDown);
        if (v == kNavRight) return typedPress(Control::JogUp);
        return {};
    }
    // Shift isn't sent with these keys: Ctrl stands in for the Tracker's Shift
    switch (v) {
        case kNavUp: return typedPress(Control::Up, ctrl);
        case kNavDown: return typedPress(Control::Down, ctrl);
        case kNavLeft: return typedPress(Control::Left, ctrl);
        case kNavRight: return typedPress(Control::Right, ctrl);
        case kNavPageUp: return typedPress(Control::JogUp, ctrl);
        case kNavPageDown: return typedPress(Control::JogDown, ctrl);
        case kNavHome: return intentOf(ed, Action::Home);
        default: break;
    }
    if (v >= kNavF1 && v < kNavF1 + 8) return typedPress((Control)((int)Control::Screen0 + (v - kNavF1)), ctrl);
    return {};
}

TypedAction ctrlKey(const Editor& ed, char c) {
    switch (c) {
        case 'c': return intentOf(ed, Action::Copy);
        case 'v': return intentOf(ed, Action::Paste);
        case 'z': return intentOf(ed, Action::Undo);
        case 's': return intentOf(ed, Action::Save);
        case 'e': return typedPress(Control::Perform);
        case kEnterCh: return intentOf(ed, Action::Evaluate);
        case kTabCh: return intentOf(ed, Action::PrevSlot);
        case '.': {
            TypedAction a;
            a.type = TypedAction::Hush;
            return a;
        }
        default: return {};
    }
}

TypedAction letterKey(const Editor& ed, char c, bool shift) {
    switch (c) {
        case 'c': return typedPress(Control::Fx2, shift);
        case 'e': return typedPress(Control::Play, shift);
        case 'f': return typedPress(Control::Fx1, shift);
        case 'h': return ctrlKey(ed, '.');
        case 'i': return typedPress(Control::Insert, shift);
        case 'l': return typedPress(Control::Song, shift);
        case 'm': return typedPress(Control::Rec);
        case 'n': return typedPress(Control::Note, shift);
        case 'p': return intentOf(ed, Action::EditComment);
        case 's': return typedPress(Control::Instr, shift);
        case 't': return intentOf(ed, Action::ToggleTrackerMode);
        case 'x': return typedPress(Control::Delete, shift);
        case 'z': return intentOf(ed, Action::Undo);
        default: return {};
    }
}

TypedAction symbolKey(const Editor& ed, char c) {
    switch (c) {
        case '$': return typedPress(Control::Screen0);
        case '#': return typedPress(Control::Screen1);
        case '[': return typedPress(Control::Screen2);
        case '<': return typedPress(Control::Screen3);
        case '{': return typedPress(Control::Screen4);
        case '(': return typedPress(Control::Screen5);
        case '|': return typedPress(Control::Screen6);
        case '*': return typedPress(Control::Screen0, true);
        case '/': return typedPress(Control::Screen1, true);
        case '!': return typedPress(Control::Screen2, true);
        case '@': return typedPress(Control::Screen3, true);
        case ',': return typedPress(Control::Screen4, true);
        case '"': return typedPress(Control::Screen5, true);
        case '?': return typedPress(Control::Screen6, true);  // by context: ? | .. | a line break
        case '~': {
            const Control pad = padCtl(kRestPad);
            const Command k = controlCommand(ed, pad, false);
            if (k.type == Command::Number && k.rest) return typedPress(pad);
            return {};
        }
        default: return {};
    }
}

// ---- free typing: the desktop app's keys (apps/desktop/keymaps/iso-uk.txt) ----

TypedAction typed(TypedAction::Type t, char ch = 0) {
    TypedAction a;
    a.type = t;
    a.ch = ch;
    return a;
}

TypedAction typedAct(Action act) {
    TypedAction a = typed(TypedAction::Act);
    a.act = act;
    return a;
}

TypedAction typedJump(Editor::TextJump to, bool select) {
    TypedAction a = typed(TypedAction::Jump);
    a.jump = to;
    a.shift = select;
    return a;
}

TypedAction textNav(const Editor& ed, uint8_t v, bool ctrl, bool shift) {
    using J = Editor::TextJump;
    const bool menu = ed.menuOpen();
    switch (v) {
        case kNavUp:
        case kNavDown:
            if (shift && !ctrl && !menu) return typedPress(v == kNavUp ? Control::JogUp : Control::JogDown);
            return typedPress(v == kNavUp ? Control::Up : Control::Down, ctrl && !menu);
        case kNavLeft:
        case kNavRight:
            if (ctrl && !menu) return typedJump(v == kNavLeft ? J::PrevItem : J::NextItem, shift);
            return typedPress(v == kNavLeft ? Control::Left : Control::Right, shift && !menu);
        case kNavHome:
        case kNavEnd: return menu ? TypedAction() : typedJump(v == kNavHome ? J::Home : J::End, shift);
        case kNavPageUp: return typedPress(Control::JogUp, ctrl || shift);
        case kNavPageDown: return typedPress(Control::JogDown, ctrl || shift);
        case kNavInsert: return typedPress(Control::Insert, shift);
        default: break;
    }
    static const Control kF[12] = {Control::Screen0, Control::Screen1, Control::Screen2, Control::Screen3,
                                   Control::Screen4, Control::Screen5, Control::Screen6, Control::Screen7,
                                   Control::Note,    Control::Instr,   Control::Fx1,     Control::Fx2};
    if (v >= kNavF1 && v < kNavF1 + 12) return typedPress(kF[v - kNavF1], ctrl || shift);
    return {};
}

TypedAction textKey(const Editor& ed, char c, uint8_t mods) {
    const bool ctrl = mods & kModCtrl, alt = mods & kModAlt, menu = ed.menuOpen();
    if (ctrl || alt) {
        static const char kDigits[] = "12345678!@#$%^&*";  // with Shift the box sends the signs
        for (int i = 0; i < 16 && !menu; i++)
            if (c == kDigits[i]) {  // Ctrl: go to d1-d8, Alt: mute them; with Shift m1-m8
                TypedAction a = typedPress(slotPad(i % 8 + (i >= 8 || (mods & kModShift) || (ctrl && alt) ? kSampleSlots : 0)), true);
                if (alt) a.type = TypedAction::Mute;
                return a;
            }
        if (alt) return {};
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c == '\\' || c == '|') return typed(TypedAction::Bar);
        if (menu) return {};
        switch (c) {
            case ' ': return typed(TypedAction::Here);
            case 'a': return typedJump(Editor::TextJump::All, true);
            case 'x': return typed(TypedAction::Cut);
            case 'l': return typedPress(Control::Song);
            case 'r': return typedPress(Control::Rec);
            case 't': return intentOf(ed, Action::ToggleTrackerMode);
            case '/': return intentOf(ed, Action::EditComment);
            default: return ctrlKey(ed, c);  // C V Z S Enter . Tab
        }
    }
    switch (c) {
        case kEnterCh: return !menu && ed.textBusy() ? typedAct(Action::Confirm) : intentOf(ed, Action::Confirm);
        case kEscCh: return !menu && ed.textBusy() ? typedAct(Action::Cancel) : intentOf(ed, Action::Cancel);
        case kTabCh:
            if (menu) return {};
            return mods & kModShift ? typedAct(Action::PrevSlot) : typed(TypedAction::Tab);
        case kBackspaceCh: return typed(TypedAction::Back);
        case kDeleteCh: return typedPress(Control::Delete);
        case '\\': return typed(TypedAction::Text, '~');  // no sign in code; the box's keyboard has no ` ~ key
        default: return c >= ' ' && c < 127 ? typed(TypedAction::Text, c) : TypedAction();
    }
}

TypedAction charKey(const Editor& ed, char c, uint8_t mods) {
    const bool ctrl = mods & kModCtrl, alt = mods & kModAlt;
    if (mods & kModMeta) return {};
    if (ed.keyboardOpen()) {
        if (ctrl || alt) return {};
        if (c == kEnterCh) return typedPress(Control::Screen7);
        if (c == kEscCh) return typedPress(Control::Screen6);
        if (c == kBackspaceCh || c == kDeleteCh) return typedPress(Control::Delete);
        TypedAction a;
        a.type = TypedAction::Char;
        a.ch = c;
        return a;
    }
    if (ed.menuOpen()) {  // only the menu's keys: a letter mustn't act behind it
        if (ctrl || alt) return {};
        switch (c) {
            case kEnterCh:
            case ' ': return intentOf(ed, Action::Confirm);
            case kEscCh: return intentOf(ed, Action::Cancel);
            case '+':
            case '=': return typedPress(Control::JogUp);
            case '-': return typedPress(Control::JogDown);
            default: return {};
        }
    }
    if (c >= '1' && c <= '8') {  // the slots: d1-d8, with Ctrl m1-m8; Alt mutes
        const Control pad = slotPad(c - '1' + (ctrl ? kSampleSlots : 0));
        TypedAction a = typedPress(pad, true);
        if (alt) a.type = TypedAction::Mute;
        return a;
    }
    if (alt) return {};
    if (ctrl) return ctrlKey(ed, c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c);
    if (c >= 'a' && c <= 'z') return letterKey(ed, c, false);
    if (c >= 'A' && c <= 'Z') return letterKey(ed, (char)(c - 'A' + 'a'), true);
    switch (c) {
        case kBackspaceCh: return typedPress(Control::Delete, ed.cursorMode());  // tree mode: Shift+Delete unwraps
        case kDeleteCh: return typedPress(Control::Delete);
        case kTabCh: return intentOf(ed, Action::NextSlot);
        case '+':
        case '=': return typedPress(Control::JogUp);
        case '-': return typedPress(Control::JogDown);
        default: return symbolKey(ed, c);
    }
}

// The numpad with Num off, as on the PC (apps/desktop/keymaps/iso-uk.txt).
TypedAction padKey(const Editor& ed, uint8_t v, uint8_t mods) {
    const bool ctrl = mods & kModCtrl, alt = mods & kModAlt, shift = mods & kModShift;
    if (ed.keyboardOpen()) {  // a comment, a name: it types
        const char c = "0123456789./*-+"[v - kNavPad];
        return ctrl || alt ? TypedAction() : typed(TypedAction::Char, c);
    }
    if (v > kNavPad && v <= kNavPad + 8) {
        const int s = v - kNavPad - 1 + (ctrl ? kSampleSlots : 0);
        if (!alt) return typed(TypedAction::Slot, (char)s);
        TypedAction a = typedPress(slotPad(s), true);
        a.type = TypedAction::Mute;
        return a;
    }
    if (alt) return {};
    switch (v) {
        case kNavPad:
            if (ctrl || shift) return typedPress(Control::Insert);
            return typedPress(Control::Play);
        case kNavPadDot: {
            if (ctrl || shift) return typedPress(Control::Delete);
            if (ed.slot() >= kSlots) return {};  // the lets
            TypedAction a = typedPress(slotPad(ed.slot()), true);  // the block the cursor is in
            a.type = TypedAction::Mute;
            return a;
        }
        case kNavPadPlus: return typedPress(Control::JogUp, ctrl || shift);
        case kNavPadMinus: return typedPress(Control::JogDown, ctrl || shift);
        case kNavPadSlash:
        case kNavPadStar: {
            TypedAction a = typed(ctrl ? TypedAction::Bank : TypedAction::Page);
            a.shift = v == kNavPadSlash;
            return a;
        }
        default: return {};  // 9
    }
}

// Perform mode: the letter rows are the pads by position (with Shift: a
// prepared move), F1-F8 the tracks (Ctrl: m1-m8), F9-F12 the Whens, Tab = Rec. The box
// tells no key ups: a move stays on.
TypedAction performKey(const Editor& ed, const TypedKey& k) {
    if (k.mods & (kModAlt | kModMeta)) return {};
    const bool ctrl = k.mods & kModCtrl;
    if (k.cc == kTypingCcNav) {
        const uint8_t v = k.value;
        if (v >= kNavF1 && v < kNavF1 + 8) return typedPress((Control)((int)Control::Screen0 + (v - kNavF1)), ctrl || (k.mods & kModShift));
        if (v >= kNavF1 + 8 && v < kNavF1 + 12) return typedPress((Control)((int)Control::Note + (v - kNavF1 - 8)));
        const bool up = v == kNavUp || v == kNavPageUp, arrow = v == kNavUp || v == kNavDown;
        if (up || v == kNavDown || v == kNavPageDown) {  // Launch: rows, Time: tracks; else the wheel
            if (ed.launchOpen() || (arrow && ed.timeOpen())) return typedPress(up ? Control::Up : Control::Down, !arrow);
            return typedPress(up ? Control::JogUp : Control::JogDown, ctrl);
        }
        return v == kNavInsert ? typedPress(Control::Insert) : TypedAction();
    }
    const char c = (char)k.value;
    if (c == kEscCh) return typedPress(Control::Perform, true);  // back to the code
    if (ctrl && (c == 'e' || c == 'l')) return typedPress(c == 'e' ? Control::Perform : Control::Song);
    if (ctrl) return ctrlKey(ed, c == '.' ? c : 0);
    if (c == ' ') return typedPress(Control::Play);
    if (c == kTabCh) return typedPress(Control::Rec);
    if (c == kDeleteCh || c == kBackspaceCh) return typedPress(Control::Delete);
    static const char kPlain[] = "1234567890-=qwertyuiop[]asdfghjkl;'\\\1zxcvbnm,./`";
    static const char kShifted[] = "!@#$%^&*()_+QWERTYUIOP{}ASDFGHJKL:\"|\1ZXCVBNM<>?~";
    for (const char* row : {kPlain, kShifted})
        if (const char* at = c > ' ' ? strchr(row, c) : nullptr) return typedPress(padCtl((int)(at - row)), row == kShifted);
    return {};
}

}  // namespace

TypedAction typedAction(const Editor& ed, const TypedKey& k) {
    if (ed.playHeld()) return {};  // Pattern is held on the Tracker: its keys mean something else
    if (ed.performOpen()) return performKey(ed, k);
    if (k.cc == kTypingCcNav && k.value >= kNavPad && k.value <= kNavPadPlus) return k.mods & kModMeta ? TypedAction() : padKey(ed, k.value, k.mods);
    if (ed.textMode() && !ed.keyboardOpen() && !(k.mods & kModMeta)) {
        if (k.cc == kTypingCcChar) return textKey(ed, (char)k.value, k.mods);
        if (k.cc == kTypingCcNav && !(k.mods & kModAlt)) return textNav(ed, k.value, k.mods & kModCtrl, k.mods & kModShift);
        return {};
    }
    if (k.cc == kTypingCcChar) return charKey(ed, (char)k.value, k.mods);
    if (k.cc == kTypingCcNav && !(k.mods & (kModAlt | kModMeta))) return navKey(ed, k.value, k.mods & kModCtrl);
    return {};
}

void typingStart(Editor& ed) {
#if TC_FREE_TYPING
    if (ed.performOpen() || ed.textMode() || ed.menuOpen() || ed.keyboardOpen() || ed.playHeld()) return;
    if (!ed.cursorMode()) ed.setCursorMode(true);
    ed.setTextMode(true);
#else
    (void)ed;
#endif
}

bool runTyped(Editor& ed, const TypedAction& a) {
    switch (a.type) {
        case TypedAction::Press: {
            const bool did = press(ed, a.ctl, a.shift);
            // (these keys tell no key ups: Time's pads stay down until the next press)
            if (!ed.timeOpen() || !isPad(a.ctl)) release(ed, a.ctl);
            return did;
        }
        case TypedAction::Slot:
        case TypedAction::Page: {
            if (ed.menuOpen()) ed.act(Action::Cancel);
            const int n = ed.pageCount();
            if (a.type == TypedAction::Slot) ed.gotoSlot(a.ch);
            else if (n > 1) ed.gotoPage((ed.page() + (a.shift ? n - 1 : 1)) % n);
            return true;
        }
        case TypedAction::Bank:
            if (ed.menuOpen()) ed.act(Action::Cancel);
            ed.stepBank(a.shift ? -1 : 1);
            return true;
        case TypedAction::Mute: {
            if (ed.menuOpen()) ed.act(Action::Cancel);
            press(ed, Control::Pattern, false);
            const bool did = press(ed, a.ctl, false);
            release(ed, Control::Pattern);
            return did;
        }
        case TypedAction::Hush:
            press(ed, Control::Pattern, true);
            release(ed, Control::Pattern);
            return true;
        case TypedAction::Char: return typeChar(ed, a.ch);
        case TypedAction::Text: return ed.typeText(a.ch);
        case TypedAction::Bar: return ed.typeText('|');
        case TypedAction::Tab:
            if (!ed.typeTab()) ed.act(Action::NextSlot);
            return true;
        case TypedAction::Back: {
            if (ed.menuOpen()) return ed.menuFilterBack();
            const bool did = press(ed, Control::Delete, true);
            release(ed, Control::Delete);
            return did;
        }
        case TypedAction::Here: return ed.openHere(), true;
        case TypedAction::Cut: return ed.textCutOut();
        case TypedAction::Jump: return ed.textJump(a.jump, a.shift), true;
        case TypedAction::Act: return ed.act(a.act), true;
        default: return false;
    }
}

}  // namespace tc
TC_COLD_END
