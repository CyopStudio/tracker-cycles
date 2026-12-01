#include "polix_midi_out.h"

#include <math.h>

namespace polix
{

namespace
{

int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

} // namespace

uint8_t voltsToCc(float volts, bool bipolar)
{
    const float x = bipolar ? (volts + 5.0f) / 10.0f : volts / 5.0f;
    const int v = static_cast<int>(x * 127.0f + 0.5f);
    return static_cast<uint8_t>(clampi(v, 0, 127));
}

int MidiOut::bendValue(float semis) const
{
    const int range = clampi(settings.bendRange, 1, 24);
    const int v = static_cast<int>(semis / range * 8192.0f + (semis >= 0.0f ? 0.5f : -0.5f));
    return clampi(v, -8192, 8191);
}

void MidiOut::sendBend(int t, bool force)
{
    TrackState& s = trk[t];
    const uint8_t ch = settings.trackChannel[t];
    if (!writer || ch == 0)
        return;
    const int v = bendValue(s.bendNow);
    if (v == s.sentBend)
        return;
    if (!force && s.sinceBend * 1000.0f < settings.ccIntervalMs)
        return;
    writer->pitchBend(ch, v);
    s.sentBend = v;
    s.sinceBend = 0.0f;
}

void MidiOut::noteOn(int t, const NoteOut& n)
{
    TrackState& s = trk[t];
    const uint8_t ch = settings.trackChannel[t];
    if (!writer || ch == 0 || t < 0 || t >= kNoteTracks)
        return;

    // Whole semitones go in the note number, the rest (Pitch Offset) in the bend.
    const float rounded = floorf(n.pitch + 0.5f);
    const int note = clampi(static_cast<int>(rounded) + settings.zeroVoltNote, 0, 127);
    const float frac = n.pitch - rounded;
    const float range = static_cast<float>(clampi(settings.bendRange, 1, 24));

    const SlideMidi mode = settings.slide[t];
    s.glideTime = 0.0f;
    s.bendTo = frac;
    s.bendNow = frac;
    if (n.slideSeconds > 0.0f && s.hasPitch && mode == SlideMidi::Bend)
    {
        const float from = (s.lastPitch - n.pitch) + frac; // start at the old pitch
        if (fabsf(from) <= range)
        {
            s.bendFrom = from;
            s.bendNow = from;
            s.glideElapsed = 0.0f;
            s.glideTime = n.slideSeconds;
        }
    }
    if (mode == SlideMidi::Ccs && settings.slideToggleCc[t] != 0)
        writer->controlChange(ch, settings.slideToggleCc[t], n.slideSeconds > 0.0f ? 127 : 0);

    sendBend(t, true); // the bend must be in place before the note starts

    const bool sameHeld = n.legato && s.note == note && s.channel == ch;
    if (!sameHeld)
    {
        writer->noteOn(ch, static_cast<uint8_t>(note), n.velocity ? n.velocity : 1);
        if (s.note >= 0) // legato (or a missed off): release the old note after the new one
            writer->noteOff(s.channel, static_cast<uint8_t>(s.note));
    }
    s.note = note;
    s.channel = ch;
    s.lastPitch = n.pitch;
    s.hasPitch = true;
}

void MidiOut::noteOff(int t)
{
    if (t < 0 || t >= kNoteTracks)
        return;
    TrackState& s = trk[t];
    if (writer && s.note >= 0)
        writer->noteOff(s.channel, static_cast<uint8_t>(s.note));
    s.note = -1;
}

void MidiOut::pitchChange(int t, float pitch, float)
{
    // MIDI has no pitch without a note: remember it so the next slide starts from here.
    if (t < 0 || t >= kNoteTracks)
        return;
    trk[t].lastPitch = pitch;
    trk[t].hasPitch = true;
}

bool MidiOut::chance(uint32_t percent)
{
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return rngState % 100u < percent;
}

uint8_t MidiOut::mxPulseTriggers(uint32_t i) const
{
    struct Div
    {
        uint8_t div, offset;
    };
    static const Div kA[6] = { { 1, 0 }, { 2, 0 }, { 4, 0 }, { 4, 2 }, { 8, 0 }, { 16, 0 } };
    static const Div kB[6] = { { 1, 0 }, { 3, 0 }, { 4, 0 }, { 5, 0 }, { 8, 0 }, { 16, 0 } };
    static const Div kC[4] = { { 1, 0 }, { 2, 0 }, { 4, 0 }, { 8, 0 } }; // outputs 5-8 (x4 / x2 also fire)
    uint8_t bits = 0;
    switch (settings.mxMode)
    {
        case MxMode::TransportA:
        case MxMode::TransportB:
        {
            const Div* d = settings.mxMode == MxMode::TransportA ? kA : kB;
            for (int k = 0; k < 6; k++)
                if (i % d[k].div == d[k].offset)
                    bits |= static_cast<uint8_t>(1u << (k + 2));
            break;
        }
        case MxMode::TransportC:
            bits |= 0x0C; // x4, x2 on the pulse itself
            for (int k = 0; k < 4; k++)
                if (i % kC[k].div == kC[k].offset)
                    bits |= static_cast<uint8_t>(1u << (k + 4));
            break;
        default: break;
    }
    return bits;
}

void MidiOut::trigger(Trig trig, int source)
{
    const uint8_t bit = (source >= 0 && source < 8) ? static_cast<uint8_t>(1u << source) : 0;
    switch (trig)
    {
        case Trig::Clock:
        {
            mxTrig |= mxPulseTriggers(mxPulse);
            if (settings.mxMode == MxMode::ProbClocks)
            {
                static const uint8_t kProb[4] = { 100, 75, 50, 25 };
                for (int k = 0; k < 4; k++)
                {
                    if (chance(kProb[k]))
                        mxTrig |= static_cast<uint8_t>(1u << k);
                    if (mxPulse % 2 == 0 && chance(kProb[k]))
                        mxTrig |= static_cast<uint8_t>(1u << (k + 4));
                }
            }
            mxPulse++;
            const uint32_t div = settings.clkDiv < 1 ? 1 : settings.clkDiv;
            if (clkPulse % div == settings.clkOffset % div)
                clkPending = true;
            clkPulse++;
            break;
        }
        case Trig::GlobalReset:
            trigReset = true;
            mxPulse = 0;
            if (settings.mxMode <= MxMode::TransportC)
                mxTrig |= 0x02; // output 2: reset trigger
            break;
        case Trig::FirstPulse: trigFirst |= bit; break;
        case Trig::LastPulse: trigLast |= bit; break;
        case Trig::NewStage: trigNewStage |= bit; break;
        case Trig::LaneClock:
            trigLaneClock |= bit;
            if (settings.mxMode == MxMode::ModClocks || settings.mxMode == MxMode::ModTrig)
                mxTrig |= bit;
            break;
        default: break;
    }
}

void MidiOut::outLevel(int o, bool high)
{
    OutState& st = out[o];
    if (high == st.high)
        return;
    if (high)
    {
        st.channel = settings.outChannel[o];
        st.note = settings.outNote[o];
        st.cc = settings.outCc[o];
        if (st.channel == 0 || (st.note == 0 && st.cc == 0))
            return;
        if (st.note)
            writer->noteOn(st.channel, st.note, 127);
        else
            writer->controlChange(st.channel, st.cc, 127);
    }
    else if (st.channel != 0)
    {
        if (st.note)
            writer->noteOff(st.channel, st.note);
        else if (st.cc)
            writer->controlChange(st.channel, st.cc, 0);
    }
    st.high = high;
}

void MidiOut::updateOut(int o, float seconds, const Engine& engine, const Preset& preset)
{
    OutState& st = out[o];
    st.since += seconds;
    const OutType type = preset.out[o].type;
    const int src = preset.out[o].source;
    int t = src & 1;
    if (engine.trackOutSwap())
        t ^= 1; // Trk Out Swap swaps the track assignments too (manual p.118)
    const int l = src & 7;

    if (outIsTrigger(type))
    {
        bool fired = false;
        switch (type)
        {
            case OutType::FirstPulse: fired = (trigFirst >> t) & 1u; break;
            case OutType::LastPulse: fired = (trigLast >> t) & 1u; break;
            case OutType::NewStage: fired = (trigNewStage >> t) & 1u; break;
            case OutType::ModClock: fired = (trigLaneClock >> l) & 1u; break;
            case OutType::Reset: fired = trigReset; break;
            case OutType::ModTrigs:
            {
                const bool h = gateHigh(engine.trackCv(t));
                fired = h && !st.cvHigh;
                st.cvHigh = h;
                break;
            }
            default: break;
        }
        // A trigger lasts one update (one audio block, ~3 ms).
        if (st.high)
            outLevel(o, false);
        if (fired)
            outLevel(o, true);
        return;
    }
    if (outIsGate(type)) // Run
    {
        outLevel(o, engine.isRunning());
        return;
    }
    if (st.high)
        outLevel(o, false); // the type changed from a gate / trigger

    const uint8_t ch = settings.outChannel[o], cc = settings.outCc[o];
    if (ch == 0 || cc == 0 || cc >= 128 || st.since * 1000.0f < settings.ccIntervalMs)
        return;
    float volts = 0.0f;
    bool bipolar = false;
    const TrackData& td = preset.track[t];
    const int stage = engine.currentStage(t);
    const float slider = stage >= 0 ? preset.panel.slider[stage] / static_cast<float>(kSliderMax) : 0.0f;
    switch (type)
    {
        case OutType::Ctrl1Bi: volts = ctrlVolts(preset.ctrl[0].value); bipolar = true; break;
        case OutType::Ctrl1Uni: volts = preset.ctrl[0].value * 5.0f / 127.0f; break;
        case OutType::Ctrl2Bi: volts = ctrlVolts(preset.ctrl[1].value); bipolar = true; break;
        case OutType::Ctrl2Uni: volts = preset.ctrl[1].value * 5.0f / 127.0f; break;
        case OutType::Cv:
            volts = engine.trackCv(t);
            bipolar = td.cvType == CvType::Bipolar;
            break;
        case OutType::Mod:
        {
            const ModLaneData& lane = preset.lane[l];
            const DestKind kind = destInfo(lane.dest).kind;
            if (kind == DestKind::Gate || kind == DestKind::Trigger || lane.cvType == CvType::GateToggle)
                volts = engine.laneGate(l) ? 5.0f : 0.0f;
            else
            {
                volts = engine.laneVolts(l);
                bipolar = lane.cvType == CvType::Bipolar;
            }
            break;
        }
        case OutType::Root: volts = (preset.root % 12) / 12.0f; break;
        case OutType::Slider05: volts = slider * 5.0f; break;
        case OutType::SliderRange:
            volts = (td.sliderInverted ? 1.0f - slider : slider) * td.sliderOctaves;
            break;
        case OutType::Velocity: volts = engine.trackVelocity(t) * 5.0f / 127.0f; break;
        default: break;
    }
    const int v = voltsToCc(volts, bipolar);
    if (v != st.sent)
    {
        writer->controlChange(ch, cc, static_cast<uint8_t>(v));
        st.sent = v;
        st.since = 0.0f;
    }
}

void MidiOut::updateMx(const Engine& engine, const Preset& preset)
{
    const uint8_t ch = settings.mxChannel;
    // Transport C: x4 / x2 clocks inside the pulse (ticks 24 / 48 / 72).
    const int tick = engine.pulseTick();
    if (settings.mxMode == MxMode::TransportC && engine.isRunning())
    {
        auto crossed = [&](int th) {
            return tick >= lastPulseTick ? (lastPulseTick < th && th <= tick) : (th > lastPulseTick || th <= tick);
        };
        if (crossed(24) || crossed(72))
            mxTrig |= 0x04;
        if (crossed(48))
            mxTrig |= 0x0C;
    }
    lastPulseTick = tick;

    uint8_t level = 0;
    uint8_t vel[8] = { 127, 127, 127, 127, 127, 127, 127, 127 };
    int t = settings.mxAssign & 1;
    if (engine.trackOutSwap())
        t ^= 1;
    const int lane = settings.mxAssign & 7;
    switch (settings.mxMode)
    {
        case MxMode::TransportA:
        case MxMode::TransportB:
        case MxMode::TransportC:
            if (engine.isRunning())
                level |= 0x01; // output 1: run gate
            break;
        case MxMode::StageNum:
            if (engine.currentStage(t) >= 0 && !engine.trackMuted(t))
                level |= static_cast<uint8_t>(1u << engine.currentStage(t));
            break;
        case MxMode::ModStageNum:
            if (engine.currentLaneStage(lane) >= 0 && !preset.lane[lane].muted)
                level |= static_cast<uint8_t>(1u << engine.currentLaneStage(lane));
            break;
        case MxMode::ModGate:
        case MxMode::ModTrig:
            for (int l = 0; l < kModLanes; l++)
            {
                const ModLaneData& d = preset.lane[l];
                const DestKind k = destInfo(d.dest).kind;
                const bool gateLane = k == DestKind::Gate || k == DestKind::Trigger || d.cvType == CvType::GateToggle;
                const float v = engine.laneVolts(l);
                const bool on = gateLane ? engine.laneGate(l) : (v > 0.05f || v < -0.05f);
                const float a = v < 0 ? -v : v;
                vel[l] = gateLane ? 127 : static_cast<uint8_t>(a >= 5.0f ? 127 : 1 + a * 126.0f / 5.0f);
                if (settings.mxMode == MxMode::ModGate && on)
                    level |= static_cast<uint8_t>(1u << l);
                if (settings.mxMode == MxMode::ModTrig && !on)
                    mxTrig &= static_cast<uint8_t>(~(1u << l)); // trigger only on a non-zero value
            }
            break;
        default: break;
    }
    const uint8_t trig = mxTrig;
    mxTrig = 0;
    if (ch == 0)
    {
        mxTrigLive = 0;
        return;
    }
    for (int b = 0; b < 8; b++)
    {
        const uint8_t bit = static_cast<uint8_t>(1u << b);
        const bool want = (level | trig) & bit;
        const bool retrigger = (trig & bit) && (mxSent & bit) && (mxTrigLive & bit);
        if ((mxSent & bit) && (!want || retrigger))
        {
            if (mxNotesSent)
                writer->noteOff(mxChannelSent, static_cast<uint8_t>(35 + b));
            else
                writer->controlChange(mxChannelSent, static_cast<uint8_t>(102 + b), 0);
            mxSent &= static_cast<uint8_t>(~bit);
        }
        if (want && !(mxSent & bit))
        {
            if (settings.mxNotes)
                writer->noteOn(ch, static_cast<uint8_t>(35 + b), vel[b]);
            else
                writer->controlChange(ch, static_cast<uint8_t>(102 + b), vel[b]);
            mxSent |= bit;
            mxChannelSent = ch;
            mxNotesSent = settings.mxNotes;
        }
    }
    mxTrigLive = trig;
}

void MidiOut::updateClk()
{
    if (clkHigh)
    {
        if (clkNoteSent)
            writer->noteOff(clkChannelSent, clkNoteSent);
        else
            writer->controlChange(clkChannelSent, clkCcSent, 0);
        clkHigh = false;
    }
    const bool fire = clkPending;
    clkPending = false;
    const uint8_t ch = settings.clkChannel;
    if (!fire || ch == 0 || (settings.clkNote == 0 && settings.clkCc == 0))
        return;
    clkChannelSent = ch;
    clkNoteSent = settings.clkNote;
    clkCcSent = settings.clkCc;
    if (clkNoteSent)
        writer->noteOn(ch, clkNoteSent, 127);
    else
        writer->controlChange(ch, clkCcSent, 127);
    clkHigh = true;
}

void MidiOut::allNotesOff()
{
    if (writer)
    {
        for (int o = 0; o < 2; o++)
            outLevel(o, false);
        for (int b = 0; b < 8; b++)
            if ((mxSent >> b) & 1u)
            {
                if (mxNotesSent)
                    writer->noteOff(mxChannelSent, static_cast<uint8_t>(35 + b));
                else
                    writer->controlChange(mxChannelSent, static_cast<uint8_t>(102 + b), 0);
            }
        mxSent = mxTrig = mxTrigLive = 0;
        clkPending = false;
        updateClk(); // releases a clock trigger still high
    }
    clkPulse = 0; // CLK OUT phase restarts with the transport
    mxPulse = 0;
    for (int t = 0; t < kNoteTracks; t++)
    {
        noteOff(t);
        trk[t].glideTime = 0.0f;
        if (trk[t].bendNow != 0.0f)
        {
            trk[t].bendNow = 0.0f;
            sendBend(t, true);
        }
    }
}

void MidiOut::update(float seconds, const Engine& engine, const Preset& preset)
{
    if (!writer)
        return;

    for (int t = 0; t < kNoteTracks; t++)
    {
        TrackState& s = trk[t];
        s.sinceBend += seconds;
        s.sinceCv += seconds;

        if (s.glideTime > 0.0f)
        {
            s.glideElapsed += seconds;
            const float k = s.glideElapsed >= s.glideTime ? 1.0f : s.glideElapsed / s.glideTime;
            s.bendNow = s.bendFrom + (s.bendTo - s.bendFrom) * k;
            if (k >= 1.0f)
            {
                s.glideTime = 0.0f;
                sendBend(t, true); // land exactly on the target
            }
            else
            {
                sendBend(t, false);
            }
        }

        const uint8_t ch = settings.trackChannel[t];
        const uint8_t cc = settings.cvCc[t];
        if (ch != 0 && cc != 0 && cc < 128 && s.sinceCv * 1000.0f >= settings.ccIntervalMs)
        {
            const bool bipolar = preset.track[t].cvType == CvType::Bipolar;
            const int v = voltsToCc(engine.trackCv(t), bipolar);
            if (v != s.sentCv)
            {
                writer->controlChange(ch, cc, static_cast<uint8_t>(v));
                s.sentCv = v;
                s.sinceCv = 0.0f;
            }
        }
    }

    for (int l = 0; l < kModLanes; l++)
    {
        sinceLane[l] += seconds;
        const uint8_t ch = settings.laneChannel[l];
        const uint8_t cc = settings.laneCc[l];
        if (ch == 0 || cc == 0 || cc >= 128 || sinceLane[l] * 1000.0f < settings.ccIntervalMs)
            continue;
        const ModLaneData& lane = preset.lane[l];
        const DestKind kind = destInfo(lane.dest).kind;
        int v;
        if (kind == DestKind::Gate || kind == DestKind::Trigger || lane.cvType == CvType::GateToggle)
            v = engine.laneGate(l) ? 127 : 0;
        else
            v = voltsToCc(engine.laneVolts(l), lane.cvType == CvType::Bipolar);
        if (v != sentLane[l])
        {
            writer->controlChange(ch, cc, static_cast<uint8_t>(v));
            sentLane[l] = v;
            sinceLane[l] = 0.0f;
        }
    }

    for (int o = 0; o < 2; o++)
        updateOut(o, seconds, engine, preset);
    updateMx(engine, preset);
    updateClk();
    trigFirst = trigLast = trigNewStage = trigLaneClock = 0;
    trigReset = false;
}

} // namespace polix
