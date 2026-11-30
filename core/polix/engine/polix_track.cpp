#include "polix_track.h"

namespace polix
{

void TrackPlayer::rebuildPool()
{
    poolLen = 0;
    const int stages = cfg.stages < 1 ? 1 : (cfg.stages > kStages ? kStages : cfg.stages);
    for (int i = 0; i < stages; i++)
    {
        const int s = (cfg.offset + i) % kStages;
        if (!(cfg.skipMask & (1u << s)))
            pool[poolLen++] = static_cast<uint8_t>(s);
    }
}

void TrackPlayer::configure(const TrackConfig& newCfg, Rng& rng)
{
    const bool poolChange = !configured || newCfg.stages != cfg.stages || newCfg.offset != cfg.offset ||
                            newCfg.skipMask != cfg.skipMask;
    const bool orderChange = !configured || newCfg.order != cfg.order || newCfg.direction != cfg.direction;
    cfg = newCfg;
    if (poolChange)
        rebuildPool();
    if (!configured)
    {
        walker.configure(cfg.order, cfg.direction, poolLen, rng);
        configured = true;
        return;
    }
    if (!poolChange && !orderChange)
        return;
    // Keep playing from the current stage (if it is still in the pool).
    int pos = -1;
    for (int i = 0; i < poolLen; i++)
        if (pool[i] == stage)
            pos = i;
    walker.reconfigure(cfg.order, cfg.direction, poolLen, rng, pos);
}

void TrackPlayer::reset(Rng& rng)
{
    divCounter = 0;
    restartSequence(rng);
}

// Restart of the stage sequence; the clock divider keeps its phase (a PULSES-length reset
// happens on a divided pulse, so the divider is already in step).
void TrackPlayer::restartSequence(Rng& rng)
{
    walker.restart(rng);
    stage = -1;
    remaining = 0;
    pulseInStage = 0;
    pulsesSinceReset = 0;
    atStart = true;
}

PulseEvent TrackPlayer::onGlobalPulse(Rng& rng)
{
    const int div = cfg.clockDiv < 1 ? 1 : cfg.clockDiv;
    const bool fire = divCounter == 0;
    divCounter = (divCounter + 1) % div;
    if (!fire)
        return PulseEvent{};
    PulseEvent ev = onTrackPulse(rng);
    ev.fired = true;
    return ev;
}

PulseEvent TrackPlayer::onTrackPulse(Rng& rng)
{
    PulseEvent ev;
    if (cfg.pulses > 0 && pulsesSinceReset >= cfg.pulses)
        restartSequence(rng);

    ev.firstPulse = atStart;
    atStart = false;

    if (remaining <= 0)
    {
        const int pos = walker.next(rng);
        if (pos < 0)
        {
            stage = -1;
        }
        else
        {
            stage = pool[pos];
            const int pc = cfg.pulseCount[stage];
            remaining = pc < 1 ? 1 : (pc > kMaxPulseCount ? kMaxPulseCount : pc);
            pulseInStage = 0;
            ev.newStage = true;
        }
    }

    pulsesSinceReset++;
    if (stage >= 0)
    {
        ev.played = true;
        ev.stage = static_cast<int8_t>(stage);
        ev.pulseInStage = static_cast<uint8_t>(pulseInStage);
        pulseInStage++;
        remaining--;
    }
    ev.lastPulse = cfg.pulses > 0 && pulsesSinceReset >= cfg.pulses;
    return ev;
}

} // namespace polix
