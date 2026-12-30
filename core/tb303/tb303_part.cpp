#include "tb303_part.h"

#include <cstdio>
#include <cstring>

namespace tb303
{

namespace
{

using I = ParamInfo;

const ParamInfo kParams[kParamCount] = {
    { "Wave", 0.0f, 1.0f, 0.0f, 20, I::kWaveName },
    { "Tune", -24.0f, 24.0f, 0.0f, 24, I::kSemitones },
    { "Saw Curve", 0.0f, 0.5f, 0.3f, 21, I::kPercent },
    { "Sq Bias", -0.5f, 0.5f, 0.2f, 22, I::kPercent },
    { "Sq Slope", 0.0f, 0.5f, 0.25f, 23, I::kPercent },
    { "Filter", 0.0f, 1.0f, 0.0f, 70, I::kFilterName },
    { "Cutoff", 20.0f, 10000.0f, 200.0f, 74, I::kHertz },
    { "Resonance", 0.0f, 1.0f, 0.8f, 71, I::kPercent },
    { "Diode Drv", 0.1f, 10.0f, 1.2f, 30, I::kTimes },
    { "Res Limit", 0.03f, 0.4f, 0.1f, 31, I::kPlain },
    { "Env Mod", 0.0f, 1.0f, 0.2f, 77, I::kPercent },
    { "Decay", 0.02f, 2.0f, 0.9f, 81, I::kSeconds },
    { "Attack", 0.0f, 0.05f, 0.004f, 80, I::kSeconds },
    { "Accent", 0.0f, 1.0f, 0.8f, 25, I::kPercent },
    { "Acc Build", 0.0f, 1.0f, 0.7f, 26, I::kPercent },
    { "Acc From", 1.0f, 128.0f, 101.0f, 87, I::kVelocity },
    { "Slide Time", 0.001f, 0.5f, 0.06f, 27, I::kSeconds },
    { "Drive", 0.1f, 10.0f, 1.8f, 28, I::kTimes },
    { "Asymmetry", 0.0f, 0.6f, 0.6f, 29, I::kPercent },
    { "Drift", 0.0f, 1.0f, 0.5f, 54, I::kPercent },
    { "Quirk", 0.0f, 1.0f, 0.8f, 85, I::kPercent },
    { "Unit", 0.0f, 7.0f, 0.0f, 86, I::kNumber },
    { "Volume", 0.0f, 2.0f, 1.0f, 84, I::kPercent },
    { "Step Slide", 0.0f, 1.0f, 0.0f, 88, I::kOnOff },
    { "Step Accent", 0.0f, 1.0f, 0.0f, 89, I::kOnOff },
    { "Step Octave", -2.0f, 2.0f, 0.0f, 90, I::kOctaves },
};

struct MacroInfo
{
    const char* name;
    uint8_t param;
    bool bothWays; // around the middle, 63 or 64
};
const MacroInfo kMacros[kMacroCount] = {
    { "Cutoff", kCutoff, true },     { "Resonance", kResonance, true },
    { "Env Mod", kEnvMod, true },    { "Slide", kStepSlide, false },
    { "Accent", kStepAccent, false }, { "Octave", kStepOctave, true },
};

float inRange(const ParamInfo& p, float value)
{
    if (!(value >= p.min)) // also for what isn't a number
    {
        return p.min;
    }
    value = value > p.max ? p.max : value;
    return p.whole() ? static_cast<float>(static_cast<int>(value - p.min + 0.5f)) + p.min : value;
}

int nearest(float value)
{
    return static_cast<int>(value + (value < 0.0f ? -0.5f : 0.5f));
}

// ---- the patch files are protobuf messages ----

class Reader
{
  public:
    Reader(const uint8_t* data, size_t size)
      : at(data)
      , end(data + size)
    {
    }

    bool done() const { return at >= end; }

    bool varint(uint32_t& value)
    {
        value = 0;
        for (int shift = 0; shift < 70 && at < end; shift += 7)
        {
            const uint8_t byte = *at++;
            if (shift < 32)
            {
                value |= static_cast<uint32_t>(byte & 127) << shift;
            }
            if (byte < 128)
            {
                return true;
            }
        }
        return false;
    }

    bool number(float& value)
    {
        if (end - at < 4)
        {
            return false;
        }
        memcpy(&value, at, 4); // little endian, like the chips it runs on
        at += 4;
        return true;
    }

    bool message(Reader& inner)
    {
        uint32_t size = 0;
        if (!varint(size) || size > static_cast<size_t>(end - at))
        {
            return false;
        }
        inner = Reader(at, size);
        at += size;
        return true;
    }

    bool skip(uint32_t type)
    {
        uint32_t ignored;
        Reader inner(nullptr, 0);
        switch (type)
        {
            case 0: return varint(ignored);
            case 1: return bytes(8);
            case 2: return message(inner);
            case 5: return bytes(4);
            default: return false;
        }
    }

  private:
    bool bytes(int count)
    {
        if (end - at < count)
        {
            return false;
        }
        at += count;
        return true;
    }

    const uint8_t* at;
    const uint8_t* end;
};

class Writer
{
  public:
    Writer(uint8_t* data, size_t size)
      : data(data)
      , room(size)
    {
    }

    void byte(int value)
    {
        if (used < room)
        {
            data[used] = static_cast<uint8_t>(value);
        }
        used++;
    }
    void varint(uint32_t value)
    {
        while (value > 127)
        {
            byte((value & 127) | 128);
            value >>= 7;
        }
        byte(static_cast<int>(value));
    }
    void number(int field, float value)
    {
        uint8_t raw[4];
        memcpy(raw, &value, 4);
        byte(field << 3 | 5);
        for (uint8_t b : raw)
        {
            byte(b);
        }
    }

    size_t size() const { return used <= room ? used : 0; }

  private:
    uint8_t* data;
    size_t room;
    size_t used = 0;
};

} // namespace

const ParamInfo& paramInfo(int id)
{
    return kParams[id >= 0 && id < kParamCount ? id : 0];
}

float toKnob(int id, float value)
{
    const ParamInfo& p = paramInfo(id);
    const float part = (inRange(p, value) - p.min) / (p.max - p.min);
    return p.unit == I::kHertz ? std::log(part * 999.0f + 1.0f) * (1.0f / 6.90775528f) : part;
}

float fromKnob(int id, float knob)
{
    const ParamInfo& p = paramInfo(id);
    knob = std::clamp(knob, 0.0f, 1.0f);
    const float part = p.unit == I::kHertz ? (expOf(knob * 6.90775528f) - 1.0f) / 999.0f : knob;
    return inRange(p, p.min + part * (p.max - p.min));
}

float dbToAmplitude(float db)
{
    return db <= -96.0f ? 0.0f : expOf(db * 0.115129255f);
}

// Without %f, which the small C library may take from the heap.
void formatParam(int id, float value, char* text, size_t size)
{
    const ParamInfo& p = paramInfo(id);
    const int whole = nearest(value);
    const int hundredths = nearest(value * 100.0f);
    switch (p.unit)
    {
        case I::kPercent: snprintf(text, size, "%d %%", hundredths); break;
        case I::kWaveName: snprintf(text, size, "%s", whole ? "Square" : "Saw"); break;
        case I::kFilterName: snprintf(text, size, "%s", whole ? "Diode" : "Ladder"); break;
        case I::kSemitones: snprintf(text, size, "%+d st", whole); break;
        case I::kHertz: snprintf(text, size, "%d Hz", whole); break;
        case I::kTimes: snprintf(text, size, "%d.%02d x", hundredths / 100, hundredths % 100); break;
        case I::kPlain: snprintf(text, size, "%d.%02d", hundredths / 100, hundredths % 100); break;
        case I::kSeconds:
        {
            const int tenths = nearest(value * 10000.0f); // of a millisecond
            if (tenths < 1000)
            {
                snprintf(text, size, "%d.%d ms", tenths / 10, tenths % 10);
            }
            else
            {
                snprintf(text, size, "%d.%02d s", hundredths / 100, hundredths % 100);
            }
            break;
        }
        case I::kVelocity:
            if (whole > 127)
            {
                snprintf(text, size, "Off");
            }
            else
            {
                snprintf(text, size, "vel %d", whole);
            }
            break;
        case I::kNumber: snprintf(text, size, "No. %d", whole + 1); break;
        case I::kOnOff: snprintf(text, size, "%s", whole ? "On" : "Off"); break;
        case I::kOctaves: snprintf(text, size, "%+d oct", whole); break;
    }
}

bool readPatch(const uint8_t* data, size_t size, Patch& patch)
{
    Patch result;
    for (int id = 0; id < kParamCount; id++)
    {
        result.values[id] = kParams[id].init;
    }
    int count = 0;
    Reader in(data, size);
    while (!in.done())
    {
        uint32_t key = 0;
        if (!in.varint(key))
        {
            return false;
        }
        const uint32_t field = key >> 3;
        const uint32_t type = key & 7;
        if (field == 0)
        {
            break; // the end
        }
        if (field == 1 && type == 0)
        {
            uint32_t id = 0;
            if (!in.varint(id))
            {
                return false;
            }
            result.typeId = static_cast<int>(id);
        }
        else if (field == 6 && type == 2)
        {
            Reader inner(nullptr, 0);
            if (!in.message(inner) || count >= kParamCount)
            {
                return false;
            }
            float value = 0.0f; // a zero may be left out
            while (!inner.done())
            {
                uint32_t innerKey = 0;
                if (!inner.varint(innerKey) ||
                    !(innerKey == (1 << 3 | 5) ? inner.number(value) : inner.skip(innerKey & 7)))
                {
                    return false;
                }
            }
            // Another engine's patch has as many parameters only by chance, and then hardly in the
            // same ranges.
            const ParamInfo& p = kParams[count];
            const float slack = (p.max - p.min) * 0.001f;
            if (!(value >= p.min - slack && value <= p.max + slack))
            {
                return false;
            }
            result.values[count++] = inRange(p, value);
        }
        else if (!in.skip(type))
        {
            return false;
        }
    }
    if (count != kParamCount && count != kOldParamCount)
    {
        return false;
    }
    patch = result;
    return true;
}

size_t writePatch(const Patch& patch, uint8_t* data, size_t size)
{
    Writer out(data, size);
    if (patch.typeId != 0)
    {
        out.byte(1 << 3);
        out.varint(static_cast<uint32_t>(patch.typeId));
    }
    for (float value : patch.values)
    {
        out.byte(6 << 3 | 2);
        out.byte(5);
        out.number(1, value);
    }
    for (int slot = 0; slot < 4; slot++) // samples, none
    {
        out.byte(7 << 3 | 2);
        out.byte(0);
    }
    for (int i = 0; i < kMacroCount + 2; i++)
    {
        const MacroInfo* m = i < kMacroCount ? &kMacros[i] : nullptr;
        const char* name = m ? m->name : (i == kMacroCount ? "Velocity" : "Pressure");
        const int length = static_cast<int>(strlen(name));
        const int modifier = m ? 7 : 0;
        out.byte(8 << 3 | 2);
        out.byte(2 + length + (m ? (m->bothWays ? 4 : 2) : 0) + 6 * 2 + modifier);
        out.byte(1 << 3 | 2);
        out.byte(length);
        for (int c = 0; c < length; c++)
        {
            out.byte(name[c]);
        }
        if (m)
        {
            if (m->bothWays)
            {
                out.byte(2 << 3);
                out.byte(1);
            }
            out.byte(3 << 3);
            out.byte(1);
        }
        for (int slot = 0; slot < 6; slot++)
        {
            out.byte(4 << 3 | 2);
            out.byte(slot == 0 ? modifier : 0);
            if (slot == 0 && m)
            {
                out.byte(1 << 3);
                out.byte(m->param);
                out.number(2, 1.0f);
            }
        }
    }
    return out.size();
}

Part::Part(float sampleRate)
  : voice(sampleRate)
{
    for (int id = 0; id < kParamCount; id++)
    {
        patch.values[id] = kParams[id].init;
        apply(id);
    }
}

void Part::setParam(int id, float value)
{
    if (id < 0 || id >= kParamCount)
    {
        return;
    }
    patch.values[id] = inRange(kParams[id], value);
    apply(id);
}

void Part::setPatch(const Patch& from)
{
    patch.typeId = from.typeId;
    for (int id = 0; id < kParamCount; id++)
    {
        setParam(id, from.values[id]);
    }
}

void Part::noteOn(uint8_t note, uint8_t velocity)
{
    if (velocity == 0)
    {
        noteOff(note);
        return;
    }
    // The same note again starts it again; another one that is still held makes a slide.
    int kept = 0;
    for (int i = 0; i < heldCount; i++)
    {
        if (held[i].note != note)
        {
            held[kept++] = held[i];
        }
    }
    if (kept == kMaxHeld)
    {
        memmove(held, held + 1, sizeof(held[0]) * (kMaxHeld - 1));
        kept--;
    }
    const bool accent = static_cast<float>(velocity) > accentFrom - 0.5f;
    held[kept] = { note, accent };
    heldCount = kept + 1;
    voice.noteOn(static_cast<float>(note), accent, kept > 0);
}

void Part::noteOff(uint8_t note)
{
    int at = heldCount - 1;
    while (at >= 0 && held[at].note != note)
    {
        at--;
    }
    if (at < 0)
    {
        return;
    }
    const bool sounding = at == heldCount - 1;
    for (int i = at; i < heldCount - 1; i++)
    {
        held[i] = held[i + 1];
    }
    heldCount--;
    if (!sounding)
    {
        return;
    }
    if (heldCount > 0) // back to the note that is still held
    {
        const Held& last = held[heldCount - 1];
        voice.noteOn(static_cast<float>(last.note), last.accent, true);
    }
    else
    {
        voice.noteOff();
    }
}

void Part::allNotesOff()
{
    heldCount = 0;
    voice.noteOff();
}

void Part::controlChange(uint8_t cc, uint8_t value)
{
    value = value > 127 ? 127 : value;
    if (cc >= kMacroCc && cc < kMacroCc + kMacroCount)
    {
        const int i = cc - kMacroCc;
        const float part = static_cast<float>(value) * (1.0f / 127.0f);
        macro[i] = !kMacros[i].bothWays ? part : (value == 63 || value == 64 ? 0.0f : part - 0.5f);
        apply(kMacros[i].param);
        return;
    }
    if (cc == 120 || cc == 123) // all sound off, all notes off
    {
        allNotesOff();
        return;
    }
    for (int id = 0; id < kParamCount; id++)
    {
        if (kParams[id].cc == cc)
        {
            setParam(id, fromKnob(id, static_cast<float>(value) * (1.0f / 127.0f)));
            return;
        }
    }
}

void Part::pitchBend(int value)
{
    voice.pitchBend = static_cast<float>(value) * (2.0f / 8192.0f);
}

void Part::apply(int id)
{
    float value = patch.values[id];
    for (int i = 0; i < kMacroCount; i++)
    {
        if (kMacros[i].param == id && macro[i] != 0.0f)
        {
            value = fromKnob(id, toKnob(id, value) + macro[i]);
        }
    }
    Params& p = voice.params;
    switch (id)
    {
        case kWave: p.square = value > 0.5f; break;
        case kTune: p.tune = value; break;
        case kSawCurve: p.sawCurve = value; break;
        case kSquareBias: p.sqBias = value; break;
        case kSquareSlope: p.sqSlope = value; break;
        case kFilterType: p.diode = value > 0.5f; break;
        case kCutoff: p.cutoff = value; break;
        case kResonance: p.res = value; break;
        case kFilterDrive: p.filterDrive = value; break;
        case kResonanceMax: p.resMax = value; break;
        case kEnvMod: p.envMod = value; break;
        case kDecay: p.decay = value; break;
        case kAttack: p.attack = value; break;
        case kAccent: p.accent = value; break;
        case kAccentBuild: p.accentBuild = value; break;
        case kAccentFrom: accentFrom = value; break;
        case kSlideTime: p.slideTime = value; break;
        case kDrive: p.drive = value; break;
        case kAsymmetry: p.asym = value; break;
        case kDrift: p.drift = value; break;
        case kQuirk: p.quirk = value; break;
        case kUnit: p.unit = nearest(value); break;
        case kVolume: p.volume = value; break;
        case kStepSlide: p.slide = value > 0.5f; break;
        case kStepAccent: p.accentStep = value > 0.5f; break;
        case kStepOctave: p.octave = nearest(value); break;
        default: break;
    }
}

} // namespace tb303
