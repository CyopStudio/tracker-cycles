#include "polix_order.h"

namespace polix
{

namespace
{

int forwardCycle(Order order, int n, uint8_t* out, Rng& rng)
{
    int len = 0;
    auto push = [&](int p) { out[len++] = static_cast<uint8_t>(p); };

    switch (order)
    {
        case Order::Linear:
            for (int i = 0; i < n; i++)
                push(i);
            break;
        case Order::PingPong: // ends repeated: 1..8 8..1
            for (int i = 0; i < n; i++)
                push(i);
            for (int i = n - 1; i >= 0; i--)
                push(i);
            break;
        case Order::Pendulum: // ends not repeated: 1..8 7..2
            for (int i = 0; i < n; i++)
                push(i);
            for (int i = n - 2; i >= 1; i--)
                push(i);
            break;
        case Order::OddEven:
            for (int i = 0; i < n; i += 2)
                push(i);
            for (int i = 1; i < n; i += 2)
                push(i);
            break;
        case Order::JumpBy2:
        case Order::JumpBy3:
        case Order::JumpBy4:
        case Order::JumpBy5:
        {
            // p -> (p + k) mod n until it returns to 0 (Jump by 2 over 8 = 1 3 5 7).
            const int k = 2 + (static_cast<int>(order) - static_cast<int>(Order::JumpBy2));
            int p = 0;
            do
            {
                push(p);
                p = (p + k) % n;
            } while (p != 0 && len < n);
            break;
        }
        case Order::Hopscotch: // 1 3 2 4 3 5 ... 7 1 8 2
            for (int i = 0; i < n; i++)
            {
                push(i);
                push((i + 2) % n);
            }
            break;
        case Order::Arp3Shift1: // 123 234 345 ... 812
            for (int i = 0; i < n; i++)
                for (int j = 0; j < 3; j++)
                    push((i + j) % n);
            break;
        case Order::Arp4Shift2: // 1234 2345 ... 8123
            for (int i = 0; i < n; i++)
                for (int j = 0; j < 4; j++)
                    push((i + j) % n);
            break;
        case Order::Arp4Shift1: // 1234 3456 5678 7812
            for (int i = 0; i < n; i += 2)
                for (int j = 0; j < 4; j++)
                    push((i + j) % n);
            break;
        case Order::Converge: // 1 8 2 7 3 6 4 5
            for (int lo = 0, hi = n - 1; lo <= hi; lo++, hi--)
            {
                push(lo);
                if (hi != lo)
                    push(hi);
            }
            break;
        case Order::Diverge: // 4 5 3 6 2 7 1 8
        {
            int lo = (n - 1) / 2;
            int hi = lo + 1;
            while (lo >= 0 || hi < n)
            {
                if (lo >= 0)
                    push(lo--);
                if (hi < n)
                    push(hi++);
            }
            break;
        }
        case Order::Growing: // 1 12 123 ...
            for (int g = 1; g <= n; g++)
                for (int i = 0; i < g; i++)
                    push(i);
            break;
        case Order::Shrinking: // 12345678 1234567 ... 1
            for (int g = n; g >= 1; g--)
                for (int i = 0; i < g; i++)
                    push(i);
            break;
        case Order::PedalPoint: // 1 2 1 3 1 4 ... 1 8
            if (n == 1)
                push(0);
            for (int i = 1; i < n; i++)
            {
                push(0);
                push(i);
            }
            break;
        case Order::Shuffle: // Fisher-Yates permutation
            for (int i = 0; i < n; i++)
                push(i);
            for (int i = n - 1; i > 0; i--)
            {
                const int j = static_cast<int>(rng.below(static_cast<uint32_t>(i + 1)));
                const uint8_t t = out[i];
                out[i] = out[j];
                out[j] = t;
            }
            break;
        default:
            break;
    }
    return len;
}

} // namespace

int buildOrderCycle(Order order, Direction dir, int n, uint8_t* out, Rng& rng)
{
    if (n <= 0 || n > kStages || isGenerativeOrder(order))
        return 0;
    const int len = forwardCycle(order, n, out, rng);
    if (dir == Direction::Reverse)
        for (int i = 0; i < len; i++)
            out[i] = static_cast<uint8_t>(n - 1 - out[i]);
    return len;
}

void OrderWalker::configure(Order order, Direction dir, int n, Rng& rng)
{
    ord = order;
    direction = dir;
    count = n < 0 ? 0 : (n > kStages ? kStages : n);
    restart(rng);
}

void OrderWalker::reconfigure(Order order, Direction dir, int n, Rng& rng, int currentPos)
{
    n = n < 0 ? 0 : (n > kStages ? kStages : n);
    if (order == ord && dir == direction && n == count)
        return;
    const bool keepShuffle = order == Order::Shuffle && ord == Order::Shuffle && n == count;
    ord = order;
    direction = dir;
    count = n;
    if (!keepShuffle)
        cycleLen = buildOrderCycle(ord, direction, count, cycle, rng);
    else if (cycleLen > 0) // direction flip of a shuffle: mirror it
        for (int i = 0; i < cycleLen; i++)
            cycle[i] = static_cast<uint8_t>(count - 1 - cycle[i]);

    if (currentPos < 0 || currentPos >= count)
    {
        index = 0;
        current = -1;
        return;
    }
    current = currentPos;
    index = 0;
    for (int i = 0; i < cycleLen; i++)
    {
        if (cycle[i] == currentPos)
        {
            index = (i + 1) % cycleLen;
            break;
        }
    }
}

void OrderWalker::restart(Rng& rng)
{
    cycleLen = buildOrderCycle(ord, direction, count, cycle, rng);
    index = 0;
    current = -1;
}

int OrderWalker::next(Rng& rng)
{
    if (count == 0)
        return -1;

    if (!isGenerativeOrder(ord))
    {
        if (cycleLen == 0)
            return -1;
        const int p = cycle[index];
        index = (index + 1) % cycleLen;
        return p;
    }

    const bool reverse = direction == Direction::Reverse;
    int p;
    if (current < 0) // first stage after a reset: the order's start (Reverse starts at the end)
    {
        p = (ord == Order::Brownian) ? (reverse ? count - 1 : 0) : static_cast<int>(rng.below(count));
    }
    else if (ord == Order::Brownian) // 50% forward, 25% stay, 25% back (manual p.73)
    {
        const uint32_t r = rng.below(100);
        int step = r < 50 ? 1 : (r < 75 ? 0 : -1);
        if (reverse)
            step = -step;
        p = ((current + step) % count + count) % count;
    }
    else if (ord == Order::QuasiRandom && count > 2) // never the same stage twice in a row
    {
        p = static_cast<int>(rng.below(count - 1));
        if (p >= current)
            p++;
    }
    else
    {
        p = static_cast<int>(rng.below(count));
    }
    current = p;
    return p;
}

} // namespace polix
