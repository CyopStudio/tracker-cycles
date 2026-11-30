// tracker-polix engine: shared types and constants.
// Portable C++17, no heap, no tracker headers (see TRACKER_POLIX_PLAN.md §5.3.1).
#pragma once
#include <stdint.h>

namespace polix
{

static constexpr int kStages = 8;
// Gate/ratchet time grid: 96 ticks per pulse (manual p.167). The tracker runs 576 ticks per
// step, so one Polix tick = 6 tracker ticks when one pulse = one step.
static constexpr int kTicksPerPulse = 96;
static constexpr int kMaxPulseCount = 8;
static constexpr int kMaxRatchets = 8;

enum class GateType : uint8_t
{
    Hold,
    Multi,
    Single,
    Rest,
};

enum class RatchetMode : uint8_t // Track Menu "Ratchets" (only used when Gate Stretching = On)
{
    Multiply,
    Pulse,
    Gated,
};

enum class Direction : uint8_t
{
    Forward,
    Reverse,
};

enum class Order : uint8_t // ORDER screen, manual p.71-74, in the manual's list order
{
    Linear,
    PingPong,
    Pendulum,
    OddEven,
    JumpBy2,
    JumpBy3,
    JumpBy4,
    JumpBy5,
    Hopscotch,
    Arp3Shift1,
    Arp4Shift2,
    Arp4Shift1,
    Converge,
    Diverge,
    Growing,
    Shrinking,
    PedalPoint,
    Brownian,
    Shuffle,
    QuasiRandom,
    Random,
    Count
};

inline bool isGenerativeOrder(Order o)
{
    return o == Order::Brownian || o == Order::QuasiRandom || o == Order::Random;
}

enum class AccumOrder : uint8_t // LIM screen "Order"
{
    Wrap,
    Pendulum,
    Random,
    Hold,
};

enum class AccumPolarity : uint8_t
{
    Unipolar,
    Bipolar,
};

} // namespace polix
