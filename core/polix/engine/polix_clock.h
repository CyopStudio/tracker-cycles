// tracker-polix engine: tick clock. Turns audio-block time + tempo (internal clock) or
// incoming MIDI clock pulses (external) into Polix ticks (96 per pulse, 4 pulses per beat).
// Fixed point (Q32 ticks), no doubles: the MK66 has a single-precision FPU only.
#pragma once
#include <stdint.h>

#include "polix_types.h"

namespace polix
{

class TickClock
{
  public:
    static constexpr int kPulsesPerBeat = 4;
    static constexpr int kTicksPerBeat = kTicksPerPulse * kPulsesPerBeat; // 384
    static constexpr int kMidiPpqn = 24;
    static constexpr int kTicksPerMidiClock = kTicksPerBeat / kMidiPpqn; // 16

    void reset() { fraction = 0; }

    // Internal clock: number of ticks due after `seconds` at `bpm`.
    uint32_t advance(float seconds, float bpm)
    {
        if (!(seconds > 0.0f) || !(bpm > 0.0f))
            return 0;
        // ticks = seconds * bpm / 60 * 384 = seconds * bpm * 6.4
        const float ticks = seconds * bpm * (kTicksPerBeat / 60.0f);
        fraction += static_cast<uint64_t>(ticks * 4294967296.0f);
        const uint32_t whole = static_cast<uint32_t>(fraction >> 32);
        fraction &= 0xFFFFFFFFull;
        return whole;
    }

    // External clock: ticks for one incoming MIDI clock (24 ppqn).
    static constexpr uint32_t midiClockTicks() { return kTicksPerMidiClock; }

  private:
    uint64_t fraction = 0; // Q32 ticks not yet delivered
};

} // namespace polix
