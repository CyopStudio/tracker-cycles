// tracker-polix engine: stage stepping of one track or MOD lane
// (ORDER / LEN / DIV / SKIP / pulse counts, manual p.70-78, 88, 168).
//
//  * The pool of active stages is LEN STAGES stages starting at OFFSET (wrapping past stage 8),
//    minus skipped stages (assumption: the manual says only that a skipped stage is treated as
//    if it did not exist). The play order runs over positions in that pool.
//  * Every track pulse (global pulse after CLOCK DIV) plays one pulse of the current stage;
//    a stage lasts its pulse count, then the order picks the next stage.
//  * PULSES = N resets the track after N pulses, even in the middle of a stage;
//    PULSES = Auto (0) only resets on an external reset.
#pragma once
#include "polix_order.h"
#include "polix_types.h"

namespace polix
{

struct TrackConfig
{
    Order order = Order::Linear;
    Direction direction = Direction::Forward;
    uint8_t stages = kStages;   // LEN STAGES 1..8
    uint8_t offset = 0;         // LEN OFFSET 0..7
    uint8_t pulses = 0;         // LEN PULSES 1..64, 0 = Auto
    uint8_t clockDiv = 1;       // DIV CLOCK DIV 1..64
    uint8_t skipMask = 0;       // bit s = stage s skipped
    uint8_t pulseCount[kStages] = { 1, 1, 1, 1, 1, 1, 1, 1 };
};

struct PulseEvent
{
    bool fired = false;    // a track pulse happened (false between CLOCK DIV pulses)
    bool played = false;   // false: no stage (all stages skipped) or between divided pulses
    int8_t stage = -1;     // 0..7
    uint8_t pulseInStage = 0;
    bool newStage = false; // first pulse of a stage visit
    bool firstPulse = false; // first pulse after a reset ("First Pulse" output)
    bool lastPulse = false;  // last pulse before a PULSES-length reset ("Last Pulse" output)
};

class TrackPlayer
{
  public:
    // Applies a configuration. Structural changes (pool, order) restart the order cycle.
    void configure(const TrackConfig& cfg, Rng& rng);
    // Reset: the next pulse starts the sequence from its first stage.
    void reset(Rng& rng);
    // One global clock pulse (before CLOCK DIV).
    PulseEvent onGlobalPulse(Rng& rng);

    const TrackConfig& config() const { return cfg; }
    int poolSize() const { return poolLen; }
    int currentStage() const { return stage; }
    // Pulses left in the current stage after the last pulse played.
    int remainingPulses() const { return remaining; }

  private:
    PulseEvent onTrackPulse(Rng& rng);
    void restartSequence(Rng& rng);
    void rebuildPool();

    TrackConfig cfg;
    uint8_t pool[kStages] = {};
    int poolLen = 0;
    OrderWalker walker;

    bool configured = false;
    int divCounter = 0;
    int stage = -1;
    int remaining = 0;      // pulses left in the current stage
    int pulseInStage = 0;
    int pulsesSinceReset = 0;
    bool atStart = true;
};

} // namespace polix
