// tracker-polix engine: play orders (ORDER screen, manual p.70-74).
//
// Orders work on positions 0..n-1 in the track's pool of active stages (LEN stages from the
// offset, minus skipped stages). Deterministic orders are expanded into a cycle of positions;
// Reverse mirrors every position (p -> n-1-p), which reproduces every Reverse example in the
// manual. Brownian / Quasi Random / Random pick the next position on the fly; Shuffle is a
// random permutation that repeats until the next reset.
#pragma once
#include "polix_rng.h"
#include "polix_types.h"

namespace polix
{

// Longest deterministic cycle: Growing/Shrinking over 8 stages = 36 positions.
static constexpr int kMaxOrderCycle = 36;

// Expands a deterministic order (or Shuffle, using rng) into a cycle of positions.
// Returns the cycle length (0 if n == 0). Generative orders return 0.
int buildOrderCycle(Order order, Direction dir, int n, uint8_t* out, Rng& rng);

class OrderWalker
{
  public:
    // Sets the order over n positions and restarts it (as a reset does).
    void configure(Order order, Direction dir, int n, Rng& rng);
    // Changes order/direction/size while playing: continues after `currentPos` in the new cycle
    // (so a Direction flip walks back from the current stage). A size change re-draws Shuffle
    // (manual p.73). currentPos < 0 restarts.
    void reconfigure(Order order, Direction dir, int n, Rng& rng, int currentPos);
    // Restarts the cycle (reset). Shuffle draws a new permutation.
    void restart(Rng& rng);
    // Returns the next position (0..n-1), or -1 if n == 0.
    int next(Rng& rng);

    Order order() const { return ord; }
    int size() const { return count; }

  private:
    Order ord = Order::Linear;
    Direction direction = Direction::Forward;
    int count = 0;
    uint8_t cycle[kMaxOrderCycle] = {};
    int cycleLen = 0;
    int index = 0;   // next index into cycle
    int current = -1; // last position returned (generative orders)
};

} // namespace polix
