// tracker-polix engine: small deterministic RNG (xorshift32).
// Deterministic so host tests are reproducible; seeded from hardware entropy on the device.
#pragma once
#include <stdint.h>

namespace polix
{

class Rng
{
  public:
    explicit Rng(uint32_t seed = 0x9E3779B9u) { reseed(seed); }
    void reseed(uint32_t seed) { state = seed ? seed : 0x9E3779B9u; }

    uint32_t next()
    {
        uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }

    // Uniform in [0, n). n must be > 0.
    uint32_t below(uint32_t n) { return static_cast<uint32_t>((static_cast<uint64_t>(next()) * n) >> 32); }

    // True with probability percent/100.
    bool chance(uint32_t percent) { return below(100) < percent; }

  private:
    uint32_t state;
};

} // namespace polix
