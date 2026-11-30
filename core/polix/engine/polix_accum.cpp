#include "polix_accum.h"

namespace polix
{

namespace
{

int wrapInto(int v, int lo, int hi)
{
    const int m = hi - lo + 1;
    return lo + (((v - lo) % m) + m) % m;
}

} // namespace

void Accumulator::step(int amount, const AccumLimits& lim, Rng& rng)
{
    if (amount == 0)
        return;

    int lo, hi;
    if (lim.polarity == AccumPolarity::Bipolar)
    {
        lo = -lim.negative;
        hi = lim.positive;
    }
    else if (amount > 0)
    {
        lo = 0;
        hi = lim.positive;
    }
    else
    {
        lo = -lim.negative;
        hi = 0;
    }

    switch (lim.order)
    {
        case AccumOrder::Wrap:
            value = wrapInto(value + amount, lo, hi);
            break;

        case AccumOrder::Pendulum:
            value += amount * dir;
            // Fold back into range; a big step can bounce more than once.
            for (int guard = 0; guard < 8 && (value > hi || value < lo); guard++)
            {
                if (value > hi)
                    value = 2 * hi - value;
                else
                    value = 2 * lo - value;
                dir = -dir;
            }
            if (value > hi)
                value = hi;
            if (value < lo)
                value = lo;
            break;

        case AccumOrder::Hold:
            value += amount;
            if (value > hi)
                value = hi;
            if (value < lo)
                value = lo;
            break;

        case AccumOrder::Random:
        {
            const uint32_t r = rng.below(100);
            if (r >= 80)
                break; // 20%: no accumulation
            const int mag = amount < 0 ? -amount : amount;
            int dist = 1 + static_cast<int>(rng.below(static_cast<uint32_t>(mag)));
            const int sign = amount < 0 ? -1 : 1;
            value = wrapInto(value + (r < 50 ? sign : -sign) * dist, lo, hi);
            break;
        }
    }
}

} // namespace polix
