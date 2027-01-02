// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See box_link.h.
#include "box_link.h"

#include <string.h>

#include <initializer_list>

#include "cold.h"

TC_COLD_BEGIN
namespace tc {

constexpr uint32_t kBoxAskMs = 500, kBoxGoneMs = 2000;
constexpr uint8_t kBoxHead[4] = {0xF0, 0x7D, 'T', 'H'};

static inline void boxBarrier() { __asm__ volatile("" ::: "memory"); }  // as in typing.cpp

void BoxLink::receive(const uint8_t* d, size_t n, uint32_t ms) {
    if (n < 7 || memcmp(d, kBoxHead, 4) || d[4] != kBoxStatus || d[n - 1] != 0xF7) return;
    BoxStatus s;
    s.flags = d[5];
    size_t at = 6;
    for (char* text : {s.version, s.keyboard, s.network, s.controllers}) {
        int k = 0;
        for (; at < n - 1 && d[at]; at++)
            if (k < BoxStatus::kText - 1 && d[at] >= ' ' && d[at] < 127) text[k++] = (char)d[at];
        at++;
    }
    in_ = s;
    heard_ = ms;
    boxBarrier();
    count_ = count_ + 1;
}

int BoxLink::send(uint8_t* out, uint32_t ms) {
    int n = 4;
    if (pending_) {
        out[n++] = kBoxDo;
        out[n++] = command_;
        out[n++] = value_;
        boxBarrier();
        pending_ = false;
        asked_ = ms - kBoxAskMs + 50;  // and soon after, what came of it
    } else if (open_ && ms - asked_ >= kBoxAskMs) {
        out[n++] = kBoxAsk;
        asked_ = ms;
    } else {
        return 0;
    }
    memcpy(out, kBoxHead, 4);
    out[n++] = 0xF7;
    return n;
}

void BoxLink::command(BoxCommand what, uint8_t value) {
    if (!here_) return;  // not one for a box that is plugged in later
    pending_ = false;
    boxBarrier();
    command_ = what;
    value_ = value;
    boxBarrier();
    pending_ = true;
}

bool BoxLink::update(uint32_t ms) {
    const uint32_t count = count_;
    if (count != seen_) {
        BoxStatus s;
        uint32_t before;
        do {  // the interrupt may come in between
            before = count_;
            boxBarrier();
            s = in_;
            boxBarrier();
        } while (before != count_);
        seen_ = before;
        const bool same = here_ && s.flags == shown_.flags && !strcmp(s.version, shown_.version) &&
                          !strcmp(s.keyboard, shown_.keyboard) && !strcmp(s.network, shown_.network) &&
                          !strcmp(s.controllers, shown_.controllers);
        here_ = true;
        shown_ = s;
        return !same;
    }
    if (here_ && (int32_t)(ms - heard_) >= (int32_t)kBoxGoneMs) {
        here_ = false;
        shown_ = BoxStatus();
        return true;
    }
    return false;
}

}  // namespace tc
TC_COLD_END
