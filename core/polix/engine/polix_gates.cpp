#include "polix_gates.h"

namespace polix
{

namespace
{

int clampInt(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

// gate% of a span, at least one tick
int percentOf(int span, int percent)
{
    const int v = span * percent / 100;
    return v < 1 ? 1 : v;
}

} // namespace

int computeStageGates(const GateParams& p, Gate* out)
{
    const int pulseCount = clampInt(p.pulseCount, 1, kMaxPulseCount);
    const int stageLen = pulseCount * kTicksPerPulse;
    const int lastTick = stageLen - 1; // untied gates end one tick before the boundary
    int n = 0;

    if (p.type == GateType::Rest)
        return 0;

    if (p.type == GateType::Hold)
    {
        out[n++] = Gate{ 0, static_cast<uint16_t>(stageLen), 0, 0, true };
        return n;
    }

    const int div = p.type == GateType::Multi ? clampInt(p.pulseDiv, 1, kMaxPulseCount) : pulseCount;
    const int ratchets = clampInt(p.ratchets, 1, kMaxRatchets);
    const bool hold = p.gatePercent >= 100;
    const int percent = clampInt(p.gatePercent, 1, 100);

    for (int pulse = 0; pulse < pulseCount; pulse += div)
    {
        const int noteStart = pulse * kTicksPerPulse;
        // A note always lasts `div` pulses, even past the stage end; its gate is then cut one tick
        // before the boundary (p.167 rows 4 and 6).
        const int notePulses = div;
        const int noteLen = notePulses * kTicksPerPulse;
        const int noteEnd = noteStart + noteLen;

        // Gate window of the un-ratcheted gate.
        const int basis = p.stretch ? noteLen : kTicksPerPulse;
        const int window = hold ? noteLen : percentOf(basis, percent);

        auto emit = [&](int s, int e, int r)
        {
            bool tied = false;
            if (hold && e >= noteEnd)
            {
                e = noteEnd < stageLen ? noteEnd : stageLen;
                tied = (noteEnd >= stageLen);
            }
            if (!tied && e > lastTick)
                e = lastTick;
            if (e <= s || n >= kMaxStageGates)
                return;
            out[n++] = Gate{ static_cast<uint16_t>(s), static_cast<uint16_t>(e), static_cast<uint8_t>(pulse),
                             static_cast<uint8_t>(r), tied };
        };

        if (ratchets == 1)
        {
            emit(noteStart, noteStart + window, 0);
            continue;
        }

        // Ratchet slots: span is split into `ratchets` equal slots (integer positions, so 5 and 7
        // ratchets do not drift).
        int span = kTicksPerPulse; // Stretch Off, Pulse, Gated
        if (p.stretch && p.ratchetMode == RatchetMode::Multiply)
            span = noteLen;

        const bool gated = p.stretch && p.ratchetMode == RatchetMode::Gated;
        const int slots = gated ? ratchets * notePulses : ratchets;

        for (int k = 0; k < slots; k++)
        {
            const int s = noteStart + (k * span) / ratchets;
            const int e = noteStart + ((k + 1) * span) / ratchets;
            if (gated && s - noteStart >= window)
                break;
            const int len = hold ? (e - s) : percentOf(e - s, percent);
            emit(s, s + len, k);
        }
    }
    return n;
}

} // namespace polix
