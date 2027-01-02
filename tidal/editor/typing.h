// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// A PC keyboard typing into the editor through a TrackerHead box
// (docs/tidal_typing.md): MIDI channel 16, CC 20 = a character (ASCII),
// CC 21 = an arrow / function key, CC 22 = the modifiers held. Every key
// becomes the Tracker control that does the job, as in the prototype window.
#pragma once
#include <stdint.h>

#include "controls.h"

namespace tc {

// The CC mapping is TrackerHead's (firmware-plan.md there): change both or neither.
constexpr uint8_t kTypingChannel = 16;  // 1-16
constexpr uint8_t kTypingCcChar = 20, kTypingCcNav = 21, kTypingCcMods = 22;
constexpr uint8_t kModCtrl = 1, kModAlt = 2, kModMeta = 4, kModShift = 8;
enum TypingNav : uint8_t {
    kNavUp = 1, kNavDown, kNavLeft, kNavRight, kNavHome, kNavEnd, kNavPageUp, kNavPageDown,
    kNavInsert,
    kNavF1 = 16,  // .. F12 = 27
    kNavPad = 32,  // the numpad with Num off: 0-9 = 32-41 (with Num on it sends characters)
    kNavPadDot = 42, kNavPadSlash, kNavPadStar, kNavPadMinus, kNavPadPlus,
};

// Its encoders (docs/tidal_encoders.md): a turn is 64 + the clicks (signed), a
// push 127, letting go 0; encoder 1 to 8 on CCs in a row.
constexpr uint8_t kEncoderCcTurn = 102, kEncoderCcPush = 110;

struct TypedKey {
    uint8_t cc = 0;     // kTypingCcChar or kTypingCcNav
    uint8_t value = 0;
    uint8_t mods = 0;   // the modifiers held when it was pressed
};

// Between the MIDI input (the audio interrupt: receive()) and the main loop
// (peek() / pop()): one writer, one reader, no locks. The modifiers are
// stored with each key, so keys lost to a full queue can't leave Ctrl stuck.
class TypingQueue {
   public:
    static constexpr uint32_t kSize = 32;  // a power of two
    // A control change from the MIDI input; true if it was a typing message.
    bool receive(uint8_t channel, uint8_t cc, uint8_t value);
    bool peek(TypedKey& k) const;
    void pop();
    void clear();  // reader side
    uint8_t mods() const { return mods_; }  // held now

   private:
    TypedKey keys_[kSize];
    uint8_t mods_ = 0;  // writer only
    volatile uint32_t head_ = 0, tail_ = 0;  // written, read
};

// The notes of a MIDI keyboard, the same way: Editor::noteKeyDown / noteKeyUp.
class NoteQueue {
   public:
    static constexpr uint32_t kSize = 64;  // a power of two
    void receive(uint8_t note, bool on);  // writer
    bool take(uint8_t& note, bool& on);   // reader
    bool lost();                          // reader: some didn't fit, so which keys are down isn't known

   private:
    volatile uint8_t keys_[kSize] = {};  // the note, + 128 = pressed
    volatile uint32_t head_ = 0, tail_ = 0;
    volatile bool lost_ = false;
};

// The same for the encoders: totals, which lose nothing however late they are read.
class EncoderInput {
   public:
    bool receive(uint8_t channel, uint8_t cc, uint8_t value);  // writer; true if it was theirs
    struct Moved {
        int clicks = 0, fine = 0;  // turned; while pushed
        int pushes = 0;            // pushed and let go without a turn
    };
    bool take(int i, Moved& m);  // reader: since the last call

   private:
    volatile uint16_t total_[kEncoders][3] = {};
    uint16_t seen_[kEncoders][3] = {};
    uint8_t held_ = 0, turned_ = 0;  // writer only, a bit each
};

// What a key does right now.
struct TypedAction {
    enum Type : uint8_t {
        None,
        Press,  // ctl (+ shift), pressed and released
        Mute,   // Pattern held + the pad `ctl`
        Hush,   // Shift + Pattern alone
        Char,   // keyboard screen: types ch
        // free typing (Editor::textMode())
        Text,     // ch into the code (a menu: its filter)
        Tab,      // takes the suggestion, else the next slot
        Back,     // Backspace: the menu's filter, else Shift + Delete
        Here,     // the menu of what fits here
        Bar,      // a | (Ctrl + backslash)
        Cut,
        Jump,     // the text cursor: `jump`, `shift` selects
        Act,      // `act`: no Tracker control does it here
        Slot,     // to block `ch` (0-15)
        Page,     // the next page (`shift`: the previous one)
        Bank,     // the next instrument bank (`shift`: the previous one)
    } type = None;
    Control ctl = Control::Count;
    bool shift = false;
    char ch = 0;
    Editor::TextJump jump = Editor::TextJump::Home;
    Action act = Action::Left;
};
// A key from the box: from here on they type code (free typing), as in the
// desktop app. Not while a menu, the keyboard screen or Pattern is open / held.
void typingStart(Editor& ed);
TypedAction typedAction(const Editor& ed, const TypedKey& k);
// Runs it; false if the key does nothing here.
bool runTyped(Editor& ed, const TypedAction& a);

}  // namespace tc
