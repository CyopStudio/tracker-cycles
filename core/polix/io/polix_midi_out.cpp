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

void MidiOut::allNotesOff()
{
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
}

} // namespace polix
