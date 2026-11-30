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

void MidiOut::trigger(Trig trig, int source)
{
    const uint8_t bit = (source >= 0 && source < 8) ? static_cast<uint8_t>(1u << source) : 0;
    switch (trig)
    {
        case Trig::FirstPulse: trigFirst |= bit; break;
        case Trig::LastPulse: trigLast |= bit; break;
        case Trig::NewStage: trigNewStage |= bit; break;
        case Trig::LaneClock: trigLaneClock |= bit; break;
        case Trig::GlobalReset: trigReset = true; break;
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

void MidiOut::allNotesOff()
{
    if (writer)
        for (int o = 0; o < 2; o++)
            outLevel(o, false);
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
    trigFirst = trigLast = trigNewStage = trigLaneClock = 0;
    trigReset = false;
}

} // namespace polix
