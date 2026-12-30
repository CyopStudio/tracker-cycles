// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Following an outside MIDI clock (docs/tidal_midi_clock.md). The scheduler's
// clock is a count of audio blocks; while a clock comes in, step() says how
// many of its blocks to play in each real one (0, 1 or 2), so everything that
// is queued already moves with the outside tempo. Start / Stop / Continue hold
// that clock and ask the main loop to queue the music again from a position.
//
// Everything runs in the audio interrupt but wanted() / ready() / release()
// and the getters (main loop). Positions are MIDI clock pulses: 24 per beat,
// 96 per cycle. Portable, no heap.
#pragma once
#include <stdint.h>

namespace tc {

class ClockFollow {
public:
    // ---- interrupt: the messages, then step() once per block ----
    void clock();
    void start() { go(0); }
    void stop();
    void resume();                  // MIDI Continue
    void songPosition(int beats);   // 1/16 notes
    // The music is `pos` pulses after pulse `base` and moves `perBlock` pulses
    // per block at its own tempo; `lead`: pulses to be early by. clockOn /
    // transportOn: the Config settings listen to one. Returns the scheduler
    // blocks to play now.
    int step(int32_t base, float pos, float perBlock, float lead, bool clockOn, bool transportOn);
    // true once each time the music stops or jumps: end the notes that sound
    bool takeCut() {
        const bool c = cut_;
        cut_ = false;
        return c;
    }
    bool frozen() const { return held_ || wait_ || asked_ != done_; }

    // ---- main loop ----
    // the music is to be queued from pulse `at`: do that, then ready(id)
    bool wanted(uint32_t& id, int32_t& at) const {
        id = asked_;
        at = at_;
        return id != done_;
    }
    void ready(uint32_t id) { done_ = id; }
    void release() {  // play without the outside transport
        align_ = true;
        held_ = wait_ = false;
    }
    bool held() const { return held_; }        // stopped from outside
    bool following() const { return k_ >= 2; }
    bool settled() const { return k_ >= kSettled; }  // perBlock() is good to 0.1 %
    float perBlock() const { return f_; }

    static constexpr int kSettled = 48;      // pulses the tempo is taken over (2 beats)
    static constexpr int kLostBlocks = 172;  // no pulse for 0.5 s: the clock is gone

private:
    void go(int32_t at);
    void ask(int32_t at);

    volatile int k_ = 0;       // pulses seen, up to kSettled; 0: no clock
    volatile float f_ = 0;     // pulses per block
    float ph_ = 0;             // where the clock is now, from pulse n_
    int32_t n_ = 0;            // the last pulse
    int since_ = 0;            // blocks since it
    volatile bool align_ = false;       // n_ isn't known yet: the pulse nearest to the music
    float slip_ = 0;           // blocks the music is to move by, -1..1
    int32_t stopped_ = 0;      // where Continue goes on
    bool placed_ = false;      // a song position came since the last start
    bool cut_ = false;
    volatile bool held_ = false;
    volatile bool wait_ = false;  // started: the next pulse is the first
    volatile int32_t at_ = 0;     // where the music is (to be) queued from
    volatile uint32_t asked_ = 0, done_ = 0;
};

}  // namespace tc
