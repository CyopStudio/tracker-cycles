// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The mirror (docs/tidal_mirror.md): what the Tracker plays and shows, as a
// stream of bytes for a computer: the projector view, Spout and OSC of the
// desktop app. The Tracker sends it over USB serial; the desktop app makes
// the same stream of its own editor and reads it back, so both look alike.
//
// Portable, no heap, main loop only. The rules that protect the music: a
// message goes into the buffer whole or not at all (nothing waits for the
// computer), notes and the clock may use all of it, the rest leaves them room.
// What describes a state (a line of the screen, a block's code) is sent again
// when it changed, or when it found no room before: a slow reader misses
// steps in between, never the last one.
//
// A message: kMirrorSync, type, length (2 bytes), payload, sum of type,
// length and payload bytes (1 byte). Little-endian, floats IEEE 754.
#pragma once
#include <stdint.h>

#include "layout.h"
#include "../core/scheduler.h"

namespace tc {

constexpr uint8_t kMirrorSync = 0xA7;
constexpr uint8_t kMirrorVersion = 2;
constexpr int kMirrorHead = 4, kMirrorTail = 1;

enum class MirrorMsg : uint8_t {
    Hello = 'H',   // u8 version, u8 device (0 Original, 1 desktop app), f32 sample rate: first after a start
    Note = 'N',    // u8 slot, then the Entry as it is (48 bytes), then up to 6 u16: the editor's
                   // nodes that are its steps. Sent up to 0.25 s before it sounds
    Cut = 'X',     // u8 slot, u8 sample, u32 block: its notes sent so far from there on won't sound
    Clock = 'C',   // MirrorClock
    State = 'T',   // MirrorState
    Line = 'L',    // u8 index, u8 LineKind, u8 LineBar, u8 dim, i16 y, u8 n, u8 runs; n characters; runs
                   // of { u8 cells, u8 first column, u16 flags | style << 12 }
    Screen = 'S',  // MirrorScreen, after its lines: a frame is complete
    Block = 'B',   // u8 slot, the text of its block (what plays, if the page shown has it; "" = none), 0, then a u16 per
                   // step in it (atomOrder): its node, as in Note
    Page = 'P',    // u8 page, u8 pages, its name
    Sound = 'I',   // u8 engine slot (Entry::chan of d1-d8), u8 its volume 0-100, the instrument's name
    Eval = 'E',    // u8 slot, u8 accepted
    Move = 'M',    // u16 slots, i32 cycle it starts at (0 = at once; -1 = it is on already, told
                   // to a new listener; else a drop), its code ("" = off)
    Key = 'K',     // u8 Control, u8 Shift held, i8 1 down / 0 up / the wheel's clicks
    Menu = 'U',    // u16 selected, u16 items, u16 first shown, title, 0, the items shown, each with a 0; empty: closed
    Info = 'i',    // u8 it is an error, the message line
};

struct MirrorClock {
    uint32_t block;  // now
    int32_t cycle;
    float part;      // of the cycle
    float cps;
    uint8_t load;    // audio, %
    uint8_t voices, cap;
    uint8_t pad;
};
struct MirrorState {
    uint16_t playing, muted, error;  // a bit per slot
    uint8_t slot;                    // the cursor's
    uint8_t mode;  // 1 cursor mode, 2 perform mode, 4 Launch, 8 Time, 16 typing, 32 the lets page
};
struct MirrorScreen {
    int16_t scroll, contentH, flashY, flashH, lineH, areaH;
    uint8_t lines, cols;
    uint8_t flags;  // 1 cursor mode, 2 the flash is on, 4 it was accepted
    uint8_t pad;
};
static_assert(sizeof(MirrorClock) == 20 && sizeof(MirrorState) == 8 && sizeof(MirrorScreen) == 16, "sent as they are");

class Mirror {
public:
    static constexpr int kScratch = kLayoutText + 64;
    static constexpr int kSpare = 1024;  // bytes of the buffer only notes, the clock and events use
    // The caller's memory (SDRAM on the device): `buf` of `cap` bytes, a power
    // of two over kScratch + kSpare, and `scratch` of kScratch.
    void init(uint8_t* buf, int cap, uint8_t* scratch);
    // Someone listens from now on: what was not read yet goes, everything is sent anew.
    void start(uint8_t device, float sampleRate);
    void moves(const Editor& ed);  // then: Perform mode's that are on already

    // ---- what happens ----
    // the notes queued since the last call, and those taken back; toEd: live node -> the editor's
    void feed(Scheduler& s, const uint16_t* toEd = nullptr);
    void note(int slot, const Entry& e, const uint16_t* steps = nullptr, int n = 0);
    void cut(int slot, int64_t fromSample);
    void clock(const MirrorClock& c) { put(MirrorMsg::Clock, &c, sizeof c); }
    void eval(int slot, bool ok);
    void move(uint32_t slots, int32_t from, const char* code);
    void key(uint8_t control, bool shift, int n);
    void sound(int slot, uint8_t volume, const char* name);  // (the desktop app: a new name, before its notes)

    // ---- what is shown ----
    void screenChanged() { quick_ = 0; }  // a new layout
    void recheck() { slow_ = kBlocks; }   // the blocks and instruments (now and then: only an edit is noticed)
    // Sends the next piece that changed since it was sent; false: nothing to
    // do for now (all sent, or no room). `name` gives an instrument's name
    // and volume.
    bool step(const Editor& ed, const CodeScreen& scr, const CodeGeometry& g, const char* (*name)(int slot, uint8_t& volume));

    // ---- to the computer ----
    int take(uint8_t* out, int max);
    int waiting() const { return (int)(in_ - out_); }

private:
    enum : uint8_t { kState, kPage, kInfo, kMenu, kLines, kScreen = kLines + kCodeLines, kBlocks,
                     kSounds = kBlocks + kSlots, kPieces = kSounds + 48 };
    bool put(MirrorMsg type, const void* data, int n, int spare = 0);
    int line(const CodeLine& l, int index);
    int menu(const Editor& ed);

    uint8_t* buf_ = nullptr;
    uint8_t* tmp_ = nullptr;
    uint32_t cap_ = 0, in_ = 0, out_ = 0;
    uint32_t sent_[kPieces];  // hash of what was sent, 0 = nothing yet
    uint32_t code_ = 0;       // Editor::changes() the slow pieces were looked at for
    uint8_t quick_ = 0, slow_ = kBlocks;  // the next piece of each kind to look at
    bool lines_ = false;                  // some went since the last MirrorScreen
};

}  // namespace tc
