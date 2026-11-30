// tracker-polix engine: pitch accumulator (ACCUM lane + LIM screen, manual p.100-102, 126-134).
//
// Values are in scale degrees relative to the stage pitch. Behaviour transcribed from the
// manual's graphs (limits +9 / -5):
//  * Wrap: modulo over the allowed range. Unipolar +4: 0 4 8 2 6 0 ...; Bipolar +4:
//    0 4 8 -3 1 5 9 -2 ...
//  * Pendulum: reflects off the limits. Unipolar +4: 0 4 8 6 2 2 6 8 4 0 4 ...;
//    Bipolar +4: 0 4 8 6 2 -2 -4 0 ...
//  * Hold: clamps at the limit until reset.
//  * Random: drunk walk (50% with the amount's sign, 30% against, 20% stay), step size
//    1..|amount|, wrapped into the range (manual p.133 says bipolar wraps; unipolar wrap is an
//    assumption).
// Unipolar range is [0, +limit] for a positive amount and [-limit, 0] for a negative one.
//
// Timing: the first trigger after a reset plays the stage pitch; every later trigger moves
// first, then plays. That matches both examples on p.126-127 (Stage mode C D E F | D D E F,
// Track mode C D E F | D E F G).
#pragma once
#include "polix_rng.h"
#include "polix_types.h"

namespace polix
{

struct AccumLimits
{
    int8_t positive = 7; // +1..+28 scale degrees (default: assumption, manual gives no default)
    int8_t negative = 7; // 1..28 (applied as -negative)
    AccumOrder order = AccumOrder::Wrap;
    AccumPolarity polarity = AccumPolarity::Unipolar;
};

class Accumulator
{
  public:
    void reset()
    {
        value = 0;
        dir = 1;
        armed = false;
    }

    // One accumulation trigger (stage play / pulse / ratchet, as decided by the caller).
    // Returns the value to play.
    int trigger(int amount, const AccumLimits& lim, Rng& rng)
    {
        if (armed)
            step(amount, lim, rng);
        armed = true;
        return value;
    }

    // Moves one step regardless of the first-trigger rule (used by tests and by Track mode).
    void step(int amount, const AccumLimits& lim, Rng& rng);

    int current() const { return value; }

  private:
    int value = 0;
    int dir = 1; // Pendulum travel direction (multiplies amount)
    bool armed = false;
};

} // namespace polix
