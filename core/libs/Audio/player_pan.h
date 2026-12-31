// Tracker Cycles: the volume and pan of each of a track's sample players
// (docs/tidal_voices.md, "Pan per note"). Portable: tidal/tests/test_pan.cpp.
//
// While all sounding players share one pan, the track stays mono up to its last
// node, which pans it (as the stock engine does). When they differ (`jux`), it is
// split: a left and a right mix, through a chain each.
#pragma once
#include <stdint.h>

template<int N>
class PlayerPan
{
  public:
    static constexpr int32_t kUnity = 65536;  // Q16
    enum Change
    {
        kSame,
        kSplit,  // mono until now: the right chain starts as a copy of the left
        kJoin    // split until now
    };

    PlayerPan()
    {
        for (int i = 0; i < N; i++)
        {
            volume_[i] = kUnity;
            pan_[i][0] = pan_[i][1] = last_[i][0] = last_[i][1] = kUnity;
        }
    }

    // a new note's volume; its pan jumps to its place, it doesn't slide there
    void volume(int i, int32_t v)
    {
        volume_[i] = v;
        fresh_ |= 1u << i;
    }
    // Q16, and as the pan law gives them: at least one side is kUnity
    void pan(int i, int32_t left, int32_t right)
    {
        pan_[i][0] = left;
        pan_[i][1] = right;
    }

    // Each block with sound, before mixing. present: bit i = player i sounds.
    Change plan(uint32_t present)
    {
        const uint32_t jump = fresh_ | ~was_;
        int first = -1;
        bool differ = false;
        int32_t both = 0, sides = 0;
        for (int i = 0; i < N; i++)
        {
            if (!(present & (1u << i)))
                continue;
            if (jump & (1u << i))
                settle(i);
            if (first < 0)
                first = i;
            differ |= pan_[i][0] != pan_[first][0] || pan_[i][1] != pan_[first][1];
            both += volume_[i] >> 6;  // room for N x 16.0 x 2 sides
            sides += (volume_[i] >> 8) * ((pan_[i][0] + pan_[i][1]) >> 8) >> 6;
        }
        Change c = kSame;
        if (differ != split_)
            c = differ ? kSplit : kJoin;
        snap_ = c != kSame || !was_;
        was_ = present;
        fresh_ &= ~present;
        split_ = differ;
        if (!differ)
        {
            track_[0] = pan_[first][0];
            track_[1] = pan_[first][1];
        }
        send_ = differ && sides > both ? (int32_t)(((int64_t)both << 14) / sides) : 1 << 14;
        return c;
    }
    void silent() { was_ = 0; }

    bool split() const { return split_; }
    int32_t volume(int i) const { return volume_[i]; }
    // the track's pan while it is mono (kept during a split: what it was before)
    int32_t track(int side) const { return track_[side]; }
    bool snap() const { return snap_; }  // the track's pan jumps, no slide
    // Q14: left + right x this = every note once, whatever its pan
    int32_t send() const { return send_; }

    // Player i's gain into one side over a block of n samples; mono: its volume
    void ramp(int i, int side, int n, int32_t& from, int32_t& step) const
    {
        from = volume_[i];
        step = 0;
        if (!split_)
            return;
        from = scale(volume_[i], last_[i][side]);
        step = (scale(volume_[i], pan_[i][side]) - from) / n;
    }
    void settle(int i)  // after mixing
    {
        last_[i][0] = pan_[i][0];
        last_[i][1] = pan_[i][1];
    }

  private:
    static int32_t scale(int32_t v, int32_t p) { return (int32_t)(((int64_t)v * p) >> 16); }

    int32_t volume_[N];
    int32_t pan_[N][2];
    int32_t last_[N][2];
    int32_t track_[2] = { kUnity, kUnity };
    int32_t send_ = 1 << 14;
    uint32_t was_ = 0;
    uint32_t fresh_ = 0;
    bool split_ = false;
    bool snap_ = true;
};
