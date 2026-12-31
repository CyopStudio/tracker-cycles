// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See clock_follow.h.
#include "clock_follow.h"

namespace tc {

// Pulses are seen at block borders (2.9 ms), and a computer's are uneven: a
// straight line through the last ones (least squares over the first kSettled,
// then with the last of its gains: an alpha-beta filter).
void ClockFollow::clock() {
    const bool first = wait_;
    if (first) {
        wait_ = align_ = false;
        n_ = at_;
    } else {
        n_++;
    }
    int k = k_;
    if (k == 0 || (first && k < 2)) {
        align_ = !first;
        k = 1;
        ph_ = 0;
    } else {
        const float err = first ? 0 : 1 - ph_ - (since_ ? f_ : 0);  // early (> 0) or late
        ph_ = 0;
        if (k == 1) {
            f_ = 1.0f / (float)(since_ ? since_ : 1);
        } else {
            if (err > 0.5f || err < -0.5f) k = k < 4 ? k : 4;  // another tempo: learn it fast
            const float d = (float)(k + 1) * (float)(k + 2);
            ph_ = err * (2.0f * (float)(2 * k + 1) / d - 1);
            float f = f_ * (1 + 6 * err / d);
            f_ = f > 0.01f ? f : 0.01f;
        }
        if (k < kSettled) k++;
    }
    k_ = k;
    since_ = 0;
}

void ClockFollow::ask(int32_t at) {
    at_ = at;
    asked_ = asked_ + 1;
    slip_ = 0;
    cut_ = true;
}

void ClockFollow::go(int32_t at) {
    if (!held_ || at_ != at) ask(at);  // (else it is queued already)
    placed_ = false;
    since_ = 0;
    wait_ = true;
    held_ = false;
}

void ClockFollow::stop() {
    if (held_) return;
    stopped_ = wait_ ? at_ : n_ + 1;
    held_ = true;
    wait_ = false;
    ask(0);  // for a Start; what sounds ends
}

void ClockFollow::resume() {
    if (held_ || placed_) go(stopped_);
}

void ClockFollow::songPosition(int beats) {
    stopped_ = beats * 6;
    placed_ = true;
    if (held_ && at_ != stopped_) ask(stopped_);
}

int ClockFollow::step(int32_t base, float pos, float perBlock, float lead, bool clockOn, bool transportOn) {
    if (!transportOn && (held_ || wait_)) release();
    if (++since_ > kLostBlocks || !clockOn) {
        k_ = 0;
        wait_ = false;
    }
    const int k = k_;
    if (k >= 2 && since_ > 1) ph_ += f_;
    if (frozen()) return 0;
    if (!k) {
        n_ = base + (int32_t)pos;  // (for Stop)
        return 1;
    }
    if (align_) {
        align_ = false;
        n_ = base + (int32_t)(pos + 0.5f);
    }
    if (k < 2) return 1;
    // the tempo, and an eighth of the distance
    float rate = (f_ + ((float)(n_ - base) + ph_ + lead - pos - slip_ * perBlock) * 0.125f) / perBlock;
    rate = rate < 0 ? 0 : rate > 2 ? 2 : rate;
    slip_ += rate - 1;
    if (slip_ >= 1) return slip_ -= 1, 2;
    if (slip_ <= -1) return slip_ += 1, 0;
    return 1;
}

}  // namespace tc
