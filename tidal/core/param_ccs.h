// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The CCs of a device's named parameters (`# cutoff 40 # res 0.5`), on time:
// a MIDI cable takes ~1 ms per message, so eight of them in front of every
// note made it, and the notes of the other tracks behind it, 8 ms late. Only
// what changed is sent, and just before the note is due (Voice::ahead) rather
// than with it. Audio interrupt only. Portable, no heap.
#pragma once
#include <string.h>

#include "mapping.h"
#include "scheduler.h"

namespace tc {

class ParamCcs {
public:
    static constexpr int kBytes = 16 * 128;
    // `mem`: kBytes of caller storage (may be slow memory)
    void init(uint8_t* mem) {
        last_ = mem;
        forget();
    }
    // the devices may have other values now: everything is sent again
    void forget() {
        if (last_) memset(last_, kUnknown, kBytes);
    }
    void forget(uint8_t chan) {  // (a program change loads a patch)
        if (last_) memset(last_ + (chan & 15) * 128, kUnknown, 128);
    }
    // a CC that went out some other way
    void sent(uint8_t chan, uint16_t v) {
        if (last_) at(chan, v) = (uint8_t)(v & 0x7F);
    }
    // A note that is due soon: send(chan, number << 8 | value) what changed,
    // and one that didn't, a different one each time, so that a knob turned on
    // the device (or a device switched on later) comes back to the code's value.
    template <class F>
    void ahead(const Entry& e, F send) {
        if (program(e)) return;  // that comes first, with the note
        const int again = count(e);
        run(e, again ? (int)(turn_++ % (unsigned)again) : -1, send);
    }
    // the note itself: what ahead() didn't send
    template <class F>
    void now(const Entry& e, F send) {
        run(e, -1, send);
    }

private:
    static constexpr uint8_t kUnknown = 0xFF;
    uint8_t& at(uint8_t chan, uint16_t v) { return last_[(chan & 15) * 128 + (v >> 8 & 0x7F)]; }
    static bool isParam(uint8_t id) { return id == (uint8_t)TMod::ParamCc || id == (uint8_t)TMod::ParamCcB; }
    static bool program(const Entry& e) {
        for (int i = 0; i < e.nmods; i++)
            if (e.modId[i] == (uint8_t)TMod::Program) return true;
        return false;
    }
    static int count(const Entry& e) {
        int n = 0;
        for (int i = 0; i < e.nmods; i++) n += isParam(e.modId[i]);
        return n;
    }
    template <class F>
    void run(const Entry& e, int again, F send) {
        uint8_t chanB = e.chan;
        int k = 0;
        for (int i = 0; i < e.nmods; i++) {
            const uint16_t v = e.modVal[i];
            if (e.modId[i] == (uint8_t)TMod::ChanB) chanB = (uint8_t)(v & 15);
            if (!isParam(e.modId[i])) continue;
            const uint8_t chan = e.modId[i] == (uint8_t)TMod::ParamCcB ? chanB : e.chan;
            const bool same = last_ && at(chan, v) == (v & 0x7F);
            if (k++ != again && same) continue;
            sent(chan, v);
            send(chan, v);
        }
    }
    uint8_t* last_ = nullptr;  // per channel and CC number: the value sent last
    unsigned turn_ = 0;
};

}  // namespace tc
