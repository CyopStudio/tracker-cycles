#include "polix_engine.h"

#include "polix_scale.h"

namespace polix
{

namespace
{

int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

float stageCvVolts(const StageData& st, CvType type)
{
    const float v = st.cvMillivolts / 1000.0f;
    switch (type)
    {
        case CvType::Bipolar:
            return clampf(v, -5.0f, 5.0f);
        case CvType::Unipolar:
            return clampf(v, 0.0f, 5.0f);
        case CvType::GateToggle:
            return st.cvMillivolts > 0 ? 5.0f : 0.0f;
    }
    return 0.0f;
}

GateType effectiveGateType(GateType panel, GateTypeSource src)
{
    switch (src)
    {
        case GateTypeSource::Switch:
            return panel;
        case GateTypeSource::Single:
            return GateType::Single;
        case GateTypeSource::SingleRest:
            return panel == GateType::Rest ? GateType::Rest : GateType::Single;
        case GateTypeSource::Multi:
            return GateType::Multi;
        case GateTypeSource::MultiRest:
            return panel == GateType::Rest ? GateType::Rest : GateType::Multi;
        case GateTypeSource::Hold:
            return GateType::Hold;
        case GateTypeSource::HoldRest:
            return panel == GateType::Rest ? GateType::Rest : GateType::Hold;
    }
    return panel;
}

} // namespace

void Engine::init(Preset* preset, GlobalSettings* settings, EngineSink* s, uint32_t seed)
{
    p = preset;
    g = settings;
    sink = s;
    rng.reseed(seed);
    running = false;
    now = 0;
    tickInPulse = 0;
    globalPulses = 0;
    resetMask = 0;
    resetGlobal = false;
    for (int t = 0; t < kNoteTracks; t++)
    {
        trk[t] = TrackRt{};
        trk[t].player.configure(trackConfig(t), rng);
        resetTrack(t, true);
    }
    for (int l = 0; l < kModLanes; l++)
        lanes[l] = LaneRt{};
    resetLanes();
}

void Engine::start()
{
    for (int t = 0; t < kNoteTracks; t++)
        closeGate(t); // a Stage Player note still held
    running = true;
}

void Engine::stop(bool resetPosition)
{
    running = false;
    for (int t = 0; t < kNoteTracks; t++)
        closeGate(t);
    if (resetPosition)
    {
        tickInPulse = 0;
        globalPulses = 0;
        resetMask = 0;
        for (int t = 0; t < kNoteTracks; t++)
            resetTrack(t, true);
        resetLanes();
    }
}

void Engine::requestReset(uint8_t mask, bool global)
{
    resetMask |= mask;
    resetGlobal |= global;
}

void Engine::setAuxInput(int input, float volts)
{
    if (input < 0 || input >= kAuxInputs)
        return;
    auxVolts[input] = volts;
}

void Engine::tick()
{
    if (!running)
        return;

    for (int t = 0; t < kNoteTracks; t++)
    {
        TrackRt& r = trk[t];
        if (r.pendingDelay > 0 && --r.pendingDelay == 0)
        {
            r.pendingDelay = -1;
            trackPulse(t, r.pending);
        }
    }

    if (tickInPulse == 0)
        globalPulse();

    for (int t = 0; t < kNoteTracks; t++)
        processEdges(t);

    now++;
    tickInPulse = (tickInPulse + 1) % kTicksPerPulse;
}

// ------------------------------------------------------------------------------- pulses

void Engine::globalPulse()
{
    // Resets are synchronized to the pulse (manual p.38).
    const bool total = p->totalPulses > 0 && globalPulses >= p->totalPulses;
    if (total || resetGlobal || resetMask)
    {
        for (int t = 0; t < kNoteTracks; t++)
        {
            const bool asked = (resetMask >> t) & 1u;
            if (total)
                resetTrack(t, false);
            else if (asked && (!resetGlobal || p->track[t].globalReset))
                resetTrack(t, true);
        }
        if (total || (resetMask & 0x4))
            resetLanes();
        if (total || resetGlobal)
        {
            globalPulses = 0;
            sink->trigger(Trig::GlobalReset, -1);
        }
        resetMask = 0;
        resetGlobal = false;
    }

    // MOD lanes
    for (int l = 0; l < kModLanes; l++)
    {
        const ModLaneData& d = p->lane[l];
        LaneRt& lr = lanes[l];
        TrackConfig c;
        c.order = d.order;
        c.direction = d.direction;
        c.stages = static_cast<uint8_t>(clampi(d.stages, 1, kStages));
        c.offset = static_cast<uint8_t>(clampi(d.offset, 0, kStages - 1));
        c.pulses = d.pulses;
        c.clockDiv = static_cast<uint8_t>(clampi(d.clockDiv, 1, 64));
        lr.player.configure(c, rng);
        const PulseEvent ev = lr.player.onGlobalPulse(rng);
        if (ev.fired)
            sink->trigger(Trig::LaneClock, l);
        if (ev.played && ev.newStage)
        {
            lr.prev = laneVolts(l);
            lr.stage = ev.stage;
            float v = d.millivolts[ev.stage] / 1000.0f;
            v = d.cvType == CvType::Unipolar ? clampf(v, 0.0f, 5.0f) : clampf(v, -5.0f, 5.0f);
            lr.target = v;
            lr.ramp = (d.rampMask >> ev.stage) & 1u;
            lr.start = now;
            lr.ticks = static_cast<uint32_t>(kTicksPerPulse * c.clockDiv);
        }
    }

    buildBuses();

    for (int t = 0; t < kNoteTracks; t++)
    {
        TrackRt& r = trk[t];
        const ModBus& bus = r.bus;

        // Trigger / gate destinations (edge detected per pulse).
        const bool rst = bus.gate(Dest::Reset);
        if (rst && !r.prevReset)
            resetTrack(t, true);
        r.prevReset = rst;

        const bool accRst = bus.gate(Dest::AccumReset);
        if (accRst && !r.prevAccumReset)
        {
            for (Accumulator& a : r.stageAcc)
                a.reset();
            r.trackAcc.reset();
        }
        r.prevAccumReset = accRst;

        const bool skipInv = bus.gate(Dest::SkipInvert);
        if (skipInv != r.prevSkipInvert)
            resetTrack(t, false); // "any time the Skip inverts, the sequence resets"
        r.prevSkipInvert = skipInv;

        const bool muted = p->track[t].muted != bus.gate(Dest::Mute);
        if (muted && !r.mutedNow)
            closeGate(t);
        r.mutedNow = muted;

        r.player.configure(trackConfig(t), rng);
        PulseEvent ev = r.player.onGlobalPulse(rng);
        if (!ev.fired)
            continue;
        ev = loopyStep(t, ev);

        const TrackData& td = p->track[t];
        const int div = clampi(r.player.config().clockDiv, 1, 64);
        const int swing = clampi(td.swing + bus.offset(Dest::Swing), 50, 78);
        const int pulseTicks = kTicksPerPulse * div;
        const int delay = (swing - 50) * 2 * pulseTicks / 100;
        const bool odd = r.trackPulseIndex & 1u;
        r.trackPulseIndex++;
        if (odd && delay > 0)
        {
            r.pending = ev;
            r.pendingDelay = delay;
        }
        else
        {
            trackPulse(t, ev);
        }
    }

    sink->trigger(Trig::Clock, -1);
    globalPulses++;
}

void Engine::resetTrack(int t, bool manual)
{
    TrackRt& r = trk[t];
    r.player.reset(rng);
    r.trackPulseIndex = 0;
    r.pendingDelay = -1;
    closeGate(t);
    r.gateCount = 0;
    r.stage = -1;
    r.acidSlideNext = false;
    r.loopy.idx = 0; // a held loop restarts from its first stage
    r.loopy.remaining = 0;
    r.loopy.pulses = 0;
    const AccumReset mode = p->track[t].accumReset;
    if (mode == AccumReset::Auto || (manual && mode == AccumReset::Manual))
    {
        for (Accumulator& a : r.stageAcc)
            a.reset();
        r.trackAcc.reset();
    }
    r.justReset = true;
}

void Engine::setLoopy(int t, int first, int second)
{
    if (t < 0 || t >= kNoteTracks)
        return;
    trk[t].loopy.reqA = static_cast<int8_t>(first >= 0 && first < kStages ? first : -1);
    trk[t].loopy.reqB = static_cast<int8_t>(first >= 0 && second >= 0 && second < kStages ? second : -1);
}

PulseEvent Engine::loopyStep(int t, const PulseEvent& ev)
{
    TrackRt& r = trk[t];
    TrackRt::Loopy& L = r.loopy;
    const ModBus& bus = r.bus;
    int a = L.reqA, b = L.reqB;
    if (a < 0 && bus.gate(Dest::Loopy)) // hands-free Loopy from stage 1 (manual p.159)
    {
        a = 0;
        b = -1;
    }
    if (a < 0)
    {
        if (!L.active)
            return ev;
        // Released: resume where the sequence is now (mid-stage: restart that stage's gates).
        L.active = false;
        PulseEvent res = ev;
        if (res.played)
            res.newStage = true;
        return res;
    }
    const int off = bus.offset(Dest::LoopyOffset);
    a = clampi(a + off, 0, kStages - 1);
    if (b >= 0)
        b = clampi(b + off, 0, kStages - 1);
    if (!L.active || a != L.a || b != L.b)
    {
        L.active = true;
        L.a = static_cast<int8_t>(a);
        L.b = static_cast<int8_t>(b);
        L.idx = 0;
        L.remaining = 0;
        L.pulses = 0;
    }

    // 2-finger: the linear span between the fingers, left -> right forward, right -> left
    // reverse, wrapping inside the span. 1-finger: from the held stage onwards (wrapping past
    // stage 8) for LOOP PULSES pulses; with Auto just the held stage.
    const TrackConfig& cfg = r.player.config();
    const bool rev = cfg.direction == Direction::Reverse;
    int limit = p->loopy.pulses; // 0 = Auto: every looped stage plays all its pulses
    const int pulseMod = bus.offset(Dest::LoopyPulses);
    if (pulseMod != 0)
    {
        int base = limit;
        if (base == 0)
        {
            const int lo0 = b < 0 ? a : (a < b ? a : b), hi0 = b < 0 ? a : (a < b ? b : a);
            for (int s = lo0; s <= hi0; s++)
                base += cfg.pulseCount[s];
        }
        limit = clampi(base + pulseMod, 1, 64);
    }
    int lo, hi;
    if (b >= 0)
    {
        lo = a < b ? a : b;
        hi = a < b ? b : a;
    }
    else if (limit > 0)
    {
        lo = rev ? a - (kStages - 1) : a; // a whole wrapped cycle starting at the held stage
        hi = rev ? a : a + (kStages - 1);
    }
    else
    {
        lo = hi = a;
    }
    const int len = hi - lo + 1;
    if (limit > 0 && L.pulses >= limit)
    {
        L.idx = 0;
        L.remaining = 0;
        L.pulses = 0;
    }

    PulseEvent le;
    le.fired = true;
    le.played = true;
    if (L.remaining == 0)
    {
        const int i = L.idx % len;
        L.stage = static_cast<int8_t>(((rev ? hi - i : lo + i) % kStages + kStages) % kStages);
        L.idx = static_cast<uint8_t>((i + 1) % len);
        L.remaining = static_cast<uint8_t>(clampi(cfg.pulseCount[L.stage], 1, kMaxPulseCount));
        L.inStage = 0;
        le.newStage = true;
    }
    le.stage = L.stage;
    le.pulseInStage = L.inStage++;
    L.remaining--;
    L.pulses++;
    return le;
}

void Engine::audition(int t, int stage, bool on)
{
    if (running || t < 0 || t >= kNoteTracks || stage < 0 || stage >= kStages)
        return;
    TrackRt& r = trk[t];
    if (!on)
    {
        if (r.stage == stage)
            closeGate(t);
        return;
    }
    closeGate(t);
    const TrackData& td = p->track[t];
    const StageData& sd = td.stage[stage];
    r.stage = stage;
    NoteOut note;
    note.pitch = stagePitch(t, stage);
    note.velocity = velocity(t);
    // Slides are honoured, always as Analog while stopped (manual p.44).
    if ((sd.slide || r.bus.gate(Dest::Slide)) && r.hasPitch)
        note.slideSeconds = slideSeconds(SlideType::Analog, clampi(td.slideAmount, 0, 100),
                                         note.pitch - r.lastPitch, pulseSeconds);
    sink->noteOn(t, note);
    r.gateHigh = true;
    r.openGate = -1;
    r.lastPitch = note.pitch;
    r.hasPitch = true;
    // The stage's CV goes out too.
    r.cvPrev = r.cvTarget = stageCvVolts(sd, td.cvType);
    r.cvRamp = Ramp::Step;
}

void Engine::resetLanes()
{
    for (int l = 0; l < kModLanes; l++)
    {
        lanes[l].player.reset(rng);
        lanes[l].stage = -1;
    }
}

void Engine::buildBuses()
{
    for (int t = 0; t < kNoteTracks; t++)
    {
        ModBus& bus = trk[t].bus;
        bus.clear();
        for (int i = 0; i < kAuxInputs; i++)
        {
            const AuxData& a = p->aux[i];
            if (a.dest != Dest::None && ((a.assign >> t) & 1u))
                bus.add(a.dest, auxVolts[i] * a.amount / 100.0f);
        }
        // CTRL knobs: bipolar parameters offset like AUX (noon = programmed value); tri-state
        // ones drive accumulator gates. Unipolar ones were written into the preset (applyCtrl).
        for (const CtrlData& c : p->ctrl)
        {
            if (!((c.assign >> t) & 1u))
                continue;
            const int zone = ctrlZone(c.value);
            switch (ctrlKind(c.param))
            {
                case CtrlKind::Bipolar:
                {
                    const Dest d = ctrlDest(c.param);
                    if (destInfo(d).kind == DestKind::Gate)
                        // CW = active, except Direction: CW forward, CCW reverse (manual p.150)
                        bus.add(d, (d == Dest::Direction ? zone < 0 : zone > 0) ? 5.0f : 0.0f);
                    else
                        bus.add(d, ctrlVolts(c.value));
                    break;
                }
                case CtrlKind::TriState:
                    if (c.param == CtrlParam::AccumDir)
                    {
                        // CW accumulate, noon freeze, CCW reverse (accumulated values mirrored)
                        bus.add(Dest::Accumulate, zone == 0 ? 0.0f : 5.0f);
                        if (zone < 0)
                            bus.add(Dest::AccumReverse, 5.0f);
                    }
                    else if (c.param == CtrlParam::AccumPolar && zone < 0)
                    {
                        bus.add(Dest::AccumInvert, 5.0f);
                    }
                    break;
                default: break;
            }
        }
        for (int l = 0; l < kModLanes; l++)
        {
            const ModLaneData& d = p->lane[l];
            if (d.dest == Dest::None || !((d.assign >> t) & 1u) || d.muted || lanes[l].stage < 0)
                continue;
            const DestKind kind = destInfo(d.dest).kind;
            const bool gateLike = kind == DestKind::Gate || kind == DestKind::Trigger;
            bus.add(d.dest, gateLike ? (laneGate(l) ? 5.0f : 0.0f) : laneVolts(l));
        }
    }
    outSwap = trk[0].bus.gate(Dest::TrkOutSwap) || trk[1].bus.gate(Dest::TrkOutSwap);
}

TrackConfig Engine::trackConfig(int t) const
{
    const TrackData& d = p->track[t];
    const ModBus& bus = trk[t].bus;
    TrackConfig c;
    c.order = static_cast<Order>(
      clampi(static_cast<int>(d.order) + bus.offset(Dest::PlayOrder), 0, static_cast<int>(Order::Count) - 1));
    c.direction = (d.direction == Direction::Reverse) != bus.gate(Dest::Direction) ? Direction::Reverse
                                                                                    : Direction::Forward;
    c.stages = static_cast<uint8_t>(clampi(d.stages + bus.offset(Dest::StagesLen), 1, kStages));
    c.offset = static_cast<uint8_t>(clampi(d.offset + bus.offset(Dest::StageOffset), 0, kStages - 1));
    c.pulses = d.pulses == 0 ? 0 : static_cast<uint8_t>(clampi(d.pulses + bus.offset(Dest::PulsesLen), 1, 64));
    c.clockDiv = static_cast<uint8_t>(clampi(d.clockDiv + bus.offset(Dest::ClockInDiv), 1, 64));
    uint8_t skip = 0;
    for (int s = 0; s < kStages; s++)
    {
        if (d.stage[s].skip)
            skip |= static_cast<uint8_t>(1u << s);
        const int pc = d.pulseCountOverride ? d.pulseCountOverride : p->panel.pulseCount[s];
        c.pulseCount[s] = static_cast<uint8_t>(clampi(pc + bus.offset(Dest::PulseCount), 1, kMaxPulseCount));
    }
    c.skipMask = bus.gate(Dest::SkipInvert) ? static_cast<uint8_t>(~skip) : skip;
    return c;
}

// ------------------------------------------------------------------------------- stages

void Engine::trackPulse(int t, const PulseEvent& ev)
{
    TrackRt& r = trk[t];
    if (ev.firstPulse)
    {
        if (!r.justReset && p->track[t].accumReset == AccumReset::Auto)
        {
            for (Accumulator& a : r.stageAcc)
                a.reset();
            r.trackAcc.reset();
        }
        sink->trigger(Trig::FirstPulse, t);
    }
    r.justReset = false;
    if (ev.lastPulse)
        sink->trigger(Trig::LastPulse, t);

    if (!ev.played)
    {
        closeGate(t);
        r.gateCount = 0;
        r.stage = -1;
        return;
    }
    if (ev.newStage)
        startStage(t, ev.stage);
}

uint32_t Engine::warp(int t, uint32_t x) const
{
    // Swing: of every pair of track pulses the second starts `delay` ticks late; time inside the
    // pair is stretched / squeezed so gates keep their proportions.
    const TrackRt& r = trk[t];
    const TrackData& td = p->track[t];
    const uint32_t P = static_cast<uint32_t>(kTicksPerPulse * clampi(r.player.config().clockDiv, 1, 64));
    const int swing = clampi(td.swing + r.bus.offset(Dest::Swing), 50, 78);
    const uint32_t d = static_cast<uint32_t>((swing - 50) * 2) * P / 100;
    if (d == 0)
        return x;
    const uint32_t pairs = x / (2 * P);
    const uint32_t rem = x % (2 * P);
    const uint32_t w = rem < P ? rem * (P + d) / P : (P + d) + (rem - P) * (P - d) / P;
    return pairs * 2 * P + w;
}

void Engine::startStage(int t, int stage)
{
    TrackRt& r = trk[t];
    const TrackData& td = p->track[t];
    const StageData& sd = td.stage[stage];
    const ModBus& bus = r.bus;
    const TrackConfig& cfg = r.player.config();

    // An untied gate never crosses a stage boundary (it was cut 1 tick early); a gate cut short
    // by a PULSES reset is closed here.
    if (r.gateHigh && !r.tiedHigh && r.openGate >= 0 && !r.gates[r.openGate].tied)
        closeGate(t);
    if (r.gateHigh && r.openGate >= 0 && r.gates[r.openGate].tied)
    {
        r.tiedHigh = true;
        r.openGate = -1;
    }

    r.stage = stage;
    r.stageStart = now;
    r.firstNoteDone = false;

    // Gate type: panel switch, Track Menu override, Acid slide forces HOLD.
    const bool slideOn = sd.slide || bus.gate(Dest::Slide);
    GateType type = effectiveGateType(p->panel.gateType[stage], td.gateTypeSource);
    if (slideOn && td.slideType == SlideType::Acid && type != GateType::Rest)
        type = GateType::Hold;
    if (sd.gateOverride == kGateOverrideRest)
        type = GateType::Rest;
    r.gateType = type;

    // Probability (a failed roll behaves like REST for the accumulator).
    const int prob = clampi(sd.probability + bus.offset(Dest::Probability), 0, 100);
    bool stagePlays = true;
    uint8_t pulseOk = 0xFF;
    if (sd.probTarget == ProbTarget::Stage)
        stagePlays = rng.chance(static_cast<uint32_t>(prob));
    else
        for (int i = 0; i < kMaxPulseCount; i++)
            if (!rng.chance(static_cast<uint32_t>(prob)))
                pulseOk &= static_cast<uint8_t>(~(1u << i));

    // Gate length: stage override or track length, then Gate Scale.
    int pct = sd.gateOverride > 0 ? sd.gateOverride : clampi(td.gateLength + bus.offset(Dest::GateLength), 0, 100);
    if (pct < 100)
    {
        const int scale = clampi(td.gateScale + bus.offset(Dest::GateScale), 0, 100);
        pct = clampi(pct * scale / 100, 1, 99);
    }

    GateParams gp;
    gp.type = type;
    gp.pulseCount = cfg.pulseCount[stage];
    gp.pulseDiv = static_cast<uint8_t>(clampi(td.pulseDiv + bus.offset(Dest::PulseDiv), 1, 8));
    gp.gatePercent = static_cast<uint8_t>(pct);
    gp.stretch = td.gateStretch;
    gp.ratchetMode = td.ratchetMode;
    gp.ratchets = static_cast<uint8_t>(clampi(sd.ratchets + bus.offset(Dest::Ratchet), 1, kMaxRatchets));

    Gate all[kMaxStageGates];
    const int n = stagePlays ? computeStageGates(gp, all) : 0;
    const int div = clampi(cfg.clockDiv, 1, 64);
    const uint32_t P = static_cast<uint32_t>(kTicksPerPulse * div);
    const uint32_t S = ((r.trackPulseIndex - 1) & 1u) ? P : 0; // this stage starts on an odd pulse?
    const uint32_t base = warp(t, S);
    r.gateCount = 0;
    for (int i = 0; i < n; i++)
    {
        if (!((pulseOk >> all[i].pulse) & 1u))
            continue;
        const int k = r.gateCount++;
        r.gates[k] = all[i];
        r.onAt[k] = static_cast<uint16_t>(warp(t, S + all[i].start * div) - base);
        r.offAt[k] = static_cast<uint16_t>(warp(t, S + all[i].end * div) - base);
    }

    // Accumulator: once per stage play for Stage triggers and HOLD stages.
    if (r.gateCount > 0 && (type == GateType::Hold || sd.accumTrigger == AccumTrigger::Stage))
        accumulate(t, stage);

    // Slide into this stage (Analog / Tempo) or from the previous Acid stage.
    const float pitch = stagePitch(t, stage);
    const int slideAmount = clampi(td.slideAmount + bus.offset(Dest::SlideAmount), 0, 100);
    const float interval = r.hasPitch ? pitch - r.lastPitch : 0.0f;
    r.slideForStage = 0.0f;
    if (td.slideType == SlideType::Acid)
    {
        if (r.acidSlideNext)
            r.slideForStage = slideSeconds(SlideType::Acid, slideAmount, interval, pulseSeconds);
        r.acidSlideNext = slideOn;
    }
    else if (slideOn)
    {
        r.slideForStage = slideSeconds(td.slideType, slideAmount, interval, pulseSeconds);
    }

    // A tied gate continues only if this stage gates at its very start.
    if (r.tiedHigh && (r.gateCount == 0 || r.onAt[0] != 0))
        closeGate(t);

    if (r.gateCount == 0 && td.restPitchUpdate && !r.mutedNow)
    {
        sink->pitchChange(t, pitch, r.slideForStage);
        r.lastPitch = pitch;
        r.hasPitch = true;
    }

    // CV lane
    r.cvPrev = trackCv(t);
    r.cvTarget = stageCvVolts(sd, td.cvType);
    r.cvRamp = td.cvType == CvType::GateToggle ? Ramp::Step : sd.cvRamp;
    r.cvStart = now;
    r.cvPulseTicks = P;
    r.cvStageTicks = P * cfg.pulseCount[stage];

    sink->trigger(Trig::NewStage, t);
}

void Engine::accumulate(int t, int stage)
{
    TrackRt& r = trk[t];
    const TrackData& td = p->track[t];
    const ModBus& bus = r.bus;
    if (bus.isAssigned(Dest::Accumulate) && !bus.gate(Dest::Accumulate))
        return; // paused: keep the last value
    int amount = td.stage[stage].accumAmount;
    if (bus.gate(Dest::AccumInvert))
        amount = -amount;
    AccumLimits lim = td.accum;
    if (bus.gate(Dest::AccumPolar))
        lim.polarity = lim.polarity == AccumPolarity::Unipolar ? AccumPolarity::Bipolar : AccumPolarity::Unipolar;
    const bool trackMode = (td.accumMode == AccumMode::Track) != bus.gate(Dest::AccumMode);
    if (trackMode)
    {
        if (amount != 0)
            r.trackAcc.trigger(amount, lim, rng);
    }
    else
    {
        r.stageAcc[stage].trigger(amount, lim, rng);
    }
}

ScaleRef resolveScale(const Preset& p, const GlobalSettings& g, int userSteps, int shift, int* bottomPitch)
{
    ScaleRef s;
    int root;
    if (p.scaleIndex < kFactoryScales)
    {
        s.mask = factoryScaleMask(p.scaleIndex);
        root = p.root % 12;
    }
    else
    {
        int idx = clampi(p.scaleIndex - kFactoryScales, 0, kUserScales - 1);
        if (userSteps != 0)
        {
            const int bank = idx / kUserScalesPerBank;
            const int in = ((idx % kUserScalesPerBank + userSteps) % kUserScalesPerBank + kUserScalesPerBank) %
                           kUserScalesPerBank;
            idx = bank * kUserScalesPerBank + in;
        }
        s.mask = g.userScale[idx].mask;
        root = g.userScale[idx].root % 12;
    }
    s.root = static_cast<uint8_t>(((root + shift) % 12 + 12) % 12);
    if (bottomPitch)
        *bottomPitch = g.bottomPitch < 0 ? root + shift : g.bottomPitch;
    return s;
}

int displayPitch(const Preset& p, const GlobalSettings& g, int track, int stage)
{
    const TrackData& td = p.track[track];
    PitchSettings ps;
    ps.scale = resolveScale(p, g, 0, 0, &ps.bottomPitch);
    ps.sliderOctaves = clampi(td.sliderOctaves, 1, 4);
    ps.sliderInverted = td.sliderInverted;
    PitchInput in;
    in.slider = p.panel.slider[stage];
    in.pitchOverride = td.stage[stage].pitchOverride;
    return stageBasePitch(in, ps) + td.transpose;
}

ScaleRef Engine::effectiveScale(const ModBus& bus, int* bottomPitch) const
{
    return resolveScale(*p, *g, scaleSteps(bus.get(Dest::ScaleUser)), rootShift(bus.get(Dest::Root)), bottomPitch);
}

float Engine::stagePitch(int t, int stage) const
{
    const TrackRt& r = trk[t];
    const TrackData& td = p->track[t];
    const ModBus& bus = r.bus;
    PitchSettings ps;
    ps.scale = effectiveScale(bus, &ps.bottomPitch);
    ps.sliderOctaves = clampi(td.sliderOctaves + bus.offset(Dest::SliderRange), 1, 4);
    ps.sliderInverted = td.sliderInverted != bus.gate(Dest::SliderInvert);
    ps.transpose = td.transpose;

    PitchInput in;
    in.slider = p->panel.slider[stage];
    in.pitchOverride = td.stage[stage].pitchOverride;
    const bool trackMode = (td.accumMode == AccumMode::Track) != bus.gate(Dest::AccumMode);
    in.accumDegrees = trackMode ? r.trackAcc.current() : r.stageAcc[stage].current();
    // Accum Reverse: the accumulated transposition plays mirrored (+3 degrees -> -3) while high.
    // (Accum Invert instead flips the amount added on each new accumulation.)
    if (bus.gate(Dest::AccumReverse))
        in.accumDegrees = -in.accumDegrees;

    PitchMods m;
    m.preSemis = bus.get(Dest::PitchPre) * 12.0f;
    m.octave = octaveSteps(bus.get(Dest::Octave));
    const float post = bus.get(Dest::PitchPost) * 12.0f;
    m.postSemis = static_cast<int>(post >= 0.0f ? post + 0.5f : post - 0.5f);
    m.offsetSemis = bus.get(Dest::PitchOffset) * 12.0f;
    return outputPitch(in, ps, m);
}

uint8_t Engine::velocity(int t) const
{
    const TrackData& td = p->track[t];
    const int st = trk[t].stage;
    const uint8_t stageVel = (st >= 0 && st < kStages) ? td.stage[st].velocity : 0;
    float v; // 0..1
    if (stageVel > 0)
    {
        v = stageVel / 127.0f; // per-stage Velocity lane overrides the track setting
    }
    else
    {
        switch (td.velocity)
        {
            case VelocitySource::Fixed50: v = 0.5f; break;
            case VelocitySource::Fixed75: v = 0.75f; break;
            case VelocitySource::Fixed100: v = 1.0f; break;
            default:
            {
                const float cv = trackCv(t);
                v = td.cvType == CvType::Bipolar ? (cv + 5.0f) / 10.0f : cv / 5.0f;
                break;
            }
        }
    }
    v += trk[t].bus.offset(Dest::Velocity) / 100.0f;
    return static_cast<uint8_t>(clampf(v, 0.0f, 1.0f) * 127.0f + 0.5f);
}

void Engine::closeGate(int t)
{
    TrackRt& r = trk[t];
    if (r.gateHigh)
        sink->noteOff(t);
    r.gateHigh = false;
    r.tiedHigh = false;
    r.openGate = -1;
}

void Engine::processEdges(int t)
{
    TrackRt& r = trk[t];
    if (r.stage < 0)
        return;
    const uint32_t rel = now - r.stageStart;

    if (r.gateHigh && r.openGate >= 0 && !r.gates[r.openGate].tied && rel >= r.offAt[r.openGate])
        closeGate(t);

    for (int i = 0; i < r.gateCount; i++)
    {
        if (r.onAt[i] != rel)
            continue;
        const StageData& sd = p->track[t].stage[r.stage];
        if (r.gateType != GateType::Hold && r.gates[i].ratchet == 0 && sd.accumTrigger == AccumTrigger::Pulse)
            accumulate(t, r.stage);
        else if (r.gateType != GateType::Hold && sd.accumTrigger == AccumTrigger::Ratchet)
            accumulate(t, r.stage);

        if (r.mutedNow)
            continue;
        const bool legato = r.tiedHigh && rel == 0;
        if (r.gateHigh && !legato)
            closeGate(t);
        NoteOut note;
        note.pitch = stagePitch(t, r.stage);
        note.velocity = velocity(t);
        note.slideSeconds = r.firstNoteDone ? 0.0f : r.slideForStage;
        note.legato = legato;
        sink->noteOn(t, note);
        r.firstNoteDone = true;
        r.gateHigh = true;
        r.tiedHigh = false;
        r.openGate = i;
        r.lastPitch = note.pitch;
        r.hasPitch = true;
    }
}

// ------------------------------------------------------------------------------- CV

float Engine::trackCv(int t) const
{
    const TrackRt& r = trk[t];
    if (r.mutedNow)
        return 0.0f;
    const uint32_t el = now - r.cvStart;
    switch (r.cvRamp)
    {
        case Ramp::Step:
            return r.cvTarget;
        case Ramp::SRamp:
            return el >= r.cvStageTicks ? r.cvTarget
                                        : r.cvPrev + (r.cvTarget - r.cvPrev) * el / static_cast<float>(r.cvStageTicks);
        case Ramp::PRamp:
            return el >= r.cvPulseTicks ? r.cvTarget
                                        : r.cvPrev + (r.cvTarget - r.cvPrev) * el / static_cast<float>(r.cvPulseTicks);
    }
    return r.cvTarget;
}

float Engine::laneVolts(int lane) const
{
    const LaneRt& lr = lanes[lane];
    if (p->lane[lane].muted || lr.stage < 0)
        return 0.0f;
    if (!lr.ramp)
        return lr.target;
    const uint32_t el = now - lr.start;
    return el >= lr.ticks ? lr.target : lr.prev + (lr.target - lr.prev) * el / static_cast<float>(lr.ticks);
}

bool Engine::laneGate(int lane) const
{
    const LaneRt& lr = lanes[lane];
    if (p->lane[lane].muted || lr.stage < 0)
        return false;
    return (p->lane[lane].gateMask >> lr.stage) & 1u;
}

} // namespace polix
