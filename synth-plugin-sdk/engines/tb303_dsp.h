#pragma once

// The sound of the CP303 engine, without anything of the plugin SDK, so that it also builds on a
// PC (synth-plugin-sdk/tests/tb303). It follows CyopStudio's SuperCollider synth `tb303` parameter by
// parameter; the filters are written from the published models, not from SuperCollider's or
// TBFF's source.
//
// Differences from the SynthDef, which starts a new synth for every note: here one voice plays on,
// so the oscillator and the filter keep running across notes, a slide needs no crossfade, and the
// envelopes go on falling in the rests. And a held note dies away by itself, as on the TB-303, where
// the SynthDef's sustains.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace tb303
{

struct Params
{
    // Oscillator
    bool square = false;
    float tune = 0.0f;      // semitones
    float sawCurve = 0.3f;  // 0 straight ramp .. 0.5 strongly bent
    float sqBias = 0.2f;    // -0.5..0.5, where the square switches
    float sqSlope = 0.25f;  // 0..0.5, how much its tops slope
    // Filter
    bool diode = false;     // false: transistor ladder, true: diode ladder
    float cutoff = 200.0f;  // Hz
    float res = 0.8f;       // 0..1
    float resMax = 0.1f;    // diode: 0.4 mild .. 0.03 howling, at full resonance
    float filterDrive = 1.2f; // diode: level into the ladder
    // Filter envelope
    float envMod = 0.2f;    // 0..1
    float decay = 0.9f;     // seconds to fall ~95 %
    float attack = 0.004f;  // seconds to rise ~95 %
    // Accent and slide
    float accent = 0.8f;
    float accentBuild = 0.7f;
    float slideTime = 0.06f; // seconds for ~95 % of the way
    // For single steps of a pattern, as they are when a note starts
    bool slide = false; // from the note before, if that one hasn't ended earlier
    bool accentStep = false;
    int octave = 0;
    bool tie = false; // the gate time doesn't end this note
    // Ends notes after this many seconds, if their key is held for longer. 0 = never.
    float gateTime = 0.0f;
    // Output
    float drive = 1.8f;
    float asym = 0.6f;      // 0..0.6
    float volume = 1.0f;
    // Imperfection
    float drift = 0.5f;     // 0..1 slow wander, and a little per note
    float quirk = 0.8f;     // 0..1 fixed offsets of this unit
    int unit = 0;           // which unit
};

// The C library's exp and log cost about 60 instructions each, and the square needs both for every
// sample. These polynomials are as exact as a float is, or close (2e-7).
inline float expOf(float x)
{
    const float turns = std::clamp(x * 1.44269504f, -120.0f, 120.0f);
    const int32_t whole = static_cast<int32_t>(turns + 128.5f) - 128; // the nearest
    const float f = turns - static_cast<float>(whole);
    const float mantissa =
      1.00000008f +
      f * (0.693147207f +
           f * (0.240221074f + f * (0.0555032721f + f * (0.0096760371f + f * 0.00134004322f))));
    const uint32_t bits = static_cast<uint32_t>(whole + 127) << 23;
    float scale;
    __builtin_memcpy(&scale, &bits, sizeof(scale));
    return mantissa * scale;
}

// log(1 + z) for z from 0 to 1.
inline float log1pOf(float z)
{
    return z * (0.999994272f +
                z * (-0.499838562f +
                     z * (0.331548617f +
                          z * (-0.23982616f +
                               z * (0.165822753f +
                                    z * (-0.093252039f +
                                         z * (0.0348497125f + z * -0.00615147096f)))))));
}

inline float tanhOf(float x)
{
    return 1.0f - 2.0f / (expOf(2.0f * x) + 1.0f);
}

inline float logCosh(float x)
{
    const float a = __builtin_fabsf(x);
    return a - 0.69314718f + log1pOf(expOf(-2.0f * a));
}

inline float semitones(float s)
{
    return expOf(s * 0.057762265f);
}

struct Random
{
    uint32_t state = 0x2545F491u;
    float bipolar()
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(static_cast<int32_t>(state)) * (1.0f / 2147483648.0f);
    }
};

// Wanders between random points, `rate` of them in a second.
struct Wander
{
    float from = 0.0f;
    float to = 0.0f;
    float phase = 1.0f;

    float next(Random& random, float step)
    {
        phase += step;
        if (phase >= 1.0f)
        {
            phase -= static_cast<float>(static_cast<int32_t>(phase));
            from = to;
            to = random.bipolar();
        }
        return from + (to - from) * phase * phase * (3.0f - 2.0f * phase);
    }
};

struct DcBlock
{
    float x1 = 0.0f;
    float y1 = 0.0f;
    float next(float x, float keep)
    {
        y1 = x - x1 + keep * y1;
        x1 = x;
        return y1;
    }
};

// Four one-pole lowpasses in a loop, trapezoidal, with the loop solved without a delay.
struct TransistorLadder
{
    float s[4] = {};

    float next(float x, float g, float k)
    {
        const float G = g / (1.0f + g);
        const float rest = 1.0f - G;
        const float S = rest * (G * (G * (G * s[0] + s[1]) + s[2]) + s[3]);
        const float G2 = G * G;
        float y = (x - k * S) / (1.0f + k * G2 * G2);
        for (float& state : s)
        {
            const float v = (y - state) * G;
            y = v + state;
            state = y + v;
        }
        return y;
    }
};

// The CP303's ladder: the stages load each other. With w the cutoff (2 pi f):
//   y1' = w (u - y1 + y2), y2' = w/2 (y1 - 2 y2 + y3), y3' = w/2 (y2 - 2 y3 + y4),
//   y4' = w/2 (y3 - 2 y4), u = tanh(x - k y4)
// Trapezoidal, solved from y4 up: each y is c + b * (the one before). It oscillates from k = 17.
struct DiodeLadder
{
    float s[4] = {};

    float next(float x, float g, float k)
    {
        const float h = 0.5f * g;
        const float a4 = 1.0f / (1.0f + g);
        const float b4 = h * a4;
        const float c4 = s[3] * a4;
        const float a3 = 1.0f / (1.0f + g - h * b4);
        const float b3 = h * a3;
        const float c3 = (s[2] + h * c4) * a3;
        const float a2 = 1.0f / (1.0f + g - h * b3);
        const float b2 = h * a2;
        const float c2 = (s[1] + h * c3) * a2;
        const float a1 = 1.0f / (1.0f + g - g * b2);
        const float b1 = g * a1;
        const float c1 = (s[0] + g * c2) * a1;

        const float b43 = b4 * b3;
        const float b432 = b43 * b2;
        const float rest = c4 + b4 * c3 + b43 * c2 + b432 * c1;
        const float u = tanhOf((x - k * rest) / (1.0f + k * b432 * b1));

        const float y1 = c1 + b1 * u;
        const float y2 = c2 + b2 * y1;
        const float y3 = c3 + b3 * y2;
        const float y4 = c4 + b4 * y3;
        s[0] = 2.0f * y1 - s[0];
        s[1] = 2.0f * y2 - s[1];
        s[2] = 2.0f * y3 - s[2];
        s[3] = 2.0f * y4 - s[3];
        return y4;
    }
};

class Voice
{
  public:
    Params params;
    float pitchBend = 0.0f; // semitones

    explicit Voice(float sampleRate = 44100.0f)
      : rate(sampleRate)
      , invRate(1.0f / sampleRate)
      , dcKeep(1.0f - 24.0f / sampleRate) // a corner of about 4 Hz
    {
    }

    // `overlaps`: the note before it is still held, which makes a slide, as over MIDI.
    void noteOn(float note, bool accentOn, bool overlaps)
    {
        event.note = note;
        event.accent = accentOn;
        event.overlaps = overlaps && pressed;
        event.follows = pressed || ((amp > 0.0f || cut) && sinceOff < kGrace);
        event.rested = cut;
        pressed = true;
        cut = false;
        gateTime = 0.0f;
        before = now;
        sinceOn = 0;
        start();
    }

    void noteOff()
    {
        if (pressed)
        {
            sinceOff = 0;
        }
        pressed = false;
        gate = false;
    }

    bool sounding() const { return gate || amp > 0.0f; }

    // Also while the envelope or the accents still die away unheard: the next note needs them.
    bool active() const { return pressed || sounding() || accentCharge > 0.01f || envelope() > 0.01f; }

    // Any length; the parameters are followed every kStep samples and in between by ramps.
    void render(float* out, size_t length)
    {
        // A pattern of the Tracker sends its macros just after the note that they are for.
        if (sinceOn < kGrace && steps != Steps{ params.slide, params.accentStep, params.octave, params.tie })
        {
            const bool held = gate;
            now = before;
            start();
            gate = held;
        }
        sinceOn = std::min(sinceOn + length, kGrace);
        sinceOff = std::min(sinceOff + length, kGrace);
        while (length > 0)
        {
            const size_t n = std::min(length, kStep);
            step(out, n);
            out += n;
            length -= n;
        }
    }

  private:
    static constexpr size_t kStep = 32;
    static constexpr size_t kGrace = 384; // samples, 9 ms

    // What the parameters for single steps were when the note started.
    struct Steps
    {
        bool slide = false;
        bool accent = false;
        int octave = 0;
        bool tie = false;
        bool operator==(const Steps&) const = default;
    };
    // What a new note changes.
    struct State
    {
        float target = 36.0f;
        float glide = 0.0f; // still to go, in semitones
        bool accented = false;
        float accentAmount = 0.0f;
        float envFall = 0.0f;
        float envGap = 0.0f;
        float envRise = 0.0f;
        float ampFall = 0.0f; // the volume of a held note
    };

    // Starts the note of `event`. In a slide the pitch glides and nothing is triggered again, unless
    // the note before was cut short by the gate time: then only the pitch slides.
    void start()
    {
        steps = { params.slide, params.accentStep, params.octave, params.tie };
        const float note = event.note + 12.0f * static_cast<float>(steps.octave);
        const bool slid = event.overlaps || (steps.slide && event.follows);
        now.glide = slid ? now.target + now.glide - note : 0.0f;
        now.target = note;
        now.accented = event.accent || steps.accent;
        now.accentAmount =
          now.accented ? params.accent * (1.0f + params.accentBuild * accentCharge) : 0.0f;
        jitter[0] = random.bipolar();
        jitter[1] = random.bipolar();
        if (slid && !event.rested)
        {
            now.envFall = envelope();
            now.envGap = 0.0f;
        }
        else
        {
            // A capacitor that charges from what is left of the last note.
            now.envGap = params.attack > 0.0005f ? 1.0f - std::min(envelope(), 1.0f) : 0.0f;
            now.envFall = 1.0f;
            now.envRise = params.attack > 0.0005f ? params.attack : 0.0f;
            now.ampFall = 1.0f;
        }
        if (amp <= 0.0f)
        {
            // Nothing sounds, so nothing can click.
            jump = true;
        }
        gate = true;
    }

    float envelope() const { return now.envFall * (1.0f - now.envGap); }

    void advanceEnvelopes(float seconds)
    {
        if (now.envGap > 0.0f)
        {
            now.envGap *= expOf(-3.0f * seconds / std::max(params.attack, 0.0001f));
            now.envGap = now.envGap < 1e-5f ? 0.0f : now.envGap;
        }
        const float falling = std::max(seconds - now.envRise, 0.0f); // it falls when the rise is done
        now.envRise = std::max(now.envRise - seconds, 0.0f);
        const float decay = std::max((now.accented ? std::min(params.decay, 0.2f) : params.decay) *
                                       decayScale,
                                     0.01f);
        now.envFall *= expOf(-3.0f * falling / decay);

        accentCharge = gate && now.accented
                         ? 1.0f - (1.0f - accentCharge) * expOf(-seconds / 0.1f)
                         : accentCharge * expOf(-seconds / 0.3f);
        now.glide *= expOf(-3.0f * seconds / std::max(params.slideTime, 0.001f));
    }

    void advanceDrift(float seconds, float& cents, float& cutoffShift, float& resScale)
    {
        // The first is the unit of the SynthDef's seed 303.
        static constexpr float kUnits[8][4] = {
            { 0.048f, -0.993f, 0.743f, 0.619f }, { -0.62f, 0.35f, 0.71f, -0.28f },
            { 0.44f, -0.81f, -0.15f, 0.66f },   { 0.93f, 0.12f, -0.57f, -0.74f },
            { -0.21f, 0.88f, 0.39f, 0.95f },    { 0.17f, -0.46f, 0.98f, 0.24f },
            { -0.97f, -0.29f, -0.83f, 0.51f },  { 0.68f, 0.63f, 0.05f, -0.92f },
        };
        const float* unit = kUnits[std::clamp(params.unit, 0, 7)];
        const float pitch = 0.8f * wander[0].next(random, 0.13f * seconds) +
                            0.2f * wander[1].next(random, 1.1f * seconds);
        const float cut = wander[2].next(random, 0.21f * seconds);
        const float fall = wander[3].next(random, 0.17f * seconds);
        cents = params.drift * 8.0f * pitch + params.quirk * 6.0f * unit[0];
        cutoffShift = params.drift * (0.4f * cut + 0.15f * jitter[0]) + params.quirk * 0.5f * unit[1];
        decayScale = 1.0f + params.drift * (0.1f * fall + 0.03f * jitter[1]) +
                     params.quirk * 0.1f * unit[2];
        resScale = 1.0f + params.quirk * 0.05f * unit[3];
    }

    // Where the diode ladder's cutoff has to be for the same setting to sound alike (from the
    // SynthDef's table): at high resonance the peak sits on the cutoff.
    static float diodeCutoffScale(float res)
    {
        static constexpr float kAt[] = { 0.0f, 0.1f, 0.2f, 0.3f, 0.5f, 1.0f };
        static constexpr float kScale[] = { 2.6f, 1.56f, 1.0f, 0.82f, 0.72f, 0.72f };
        int i = 0;
        while (i < 4 && res > kAt[i + 1])
        {
            ++i;
        }
        const float t = (res - kAt[i]) / (kAt[i + 1] - kAt[i]);
        return kScale[i] + (kScale[i + 1] - kScale[i]) * t;
    }

    void step(float* out, size_t n)
    {
        const float seconds = static_cast<float>(n) * invRate;
        float cents = 0.0f;
        float cutoffShift = 0.0f;
        float resScale = 1.0f;
        advanceDrift(seconds, cents, cutoffShift, resScale);
        if (gate && params.gateTime > 0.0f && !steps.tie)
        {
            cut = gateTime >= params.gateTime;
            gate = !cut;
        }
        gateTime += seconds;
        advanceEnvelopes(seconds);

        if (!sounding())
        {
            std::fill(out, out + n, 0.0f);
            return;
        }

        // ---- where everything is at the end of this step ----
        const float note = now.target + now.glide + params.tune + pitchBend + cents * 0.01f;
        const float newDt = std::min(440.0f * semitones(note - 69.0f) * invRate, 0.45f);

        const float res = std::clamp(params.res * resScale, 0.0f, 1.0f);
        const float amount = std::min(params.envMod + now.accentAmount, 1.5f);
        float hz = params.cutoff * semitones(cutoffShift + amount * envelope() * 54.0f);
        hz = std::clamp(hz, 20.0f, std::min(18000.0f, 0.45f / invRate));
        float newG = 0.0f;
        float newK = 3.5f * res;
        float newMakeup = 1.0f;
        if (params.diode)
        {
            const float top = std::max(res - 0.75f, 0.0f) * 4.0f;
            const float resMax = std::clamp(params.resMax, 0.03f, 0.4f);
            const float rq = (1.0f - 0.72f * std::min(res, 0.75f)) *
                             expOf(top * std::log(resMax / 0.46f));
            // Measured from TBFF: these give the same curves within half a dB up to about 1 kHz.
            newK = 20.2f * (1.0f - rq);
            newMakeup = 0.7f * (0.92f + 0.506f * newK) / (1.0f + top);
            newG = 6.2831853f * std::min(hz * diodeCutoffScale(res) * invRate, 0.45f);
        }
        else
        {
            newG = std::tan(3.14159265f * hz * invRate);
        }
        const float newLevel = kLevel * params.volume * (1.0f + 0.8f * now.accentAmount);
        if (jump)
        {
            dt = newDt;
            g = newG;
            k = newK;
            makeup = newMakeup;
            level = newLevel;
            jump = false;
        }
        const float per = 1.0f / static_cast<float>(n);
        const float dtStep = (newDt - dt) * per;
        const float gStep = (newG - g) * per;
        const float kPer = (newK - k) * per;
        const float makeupStep = (newMakeup - makeup) * per;
        // An accent in a slide changes the level: in about 3 ms, not at once.
        const float levelStep = (newLevel - level) * per * (1.0f - expOf(-seconds / 0.0015f));

        const float curve = std::clamp(params.sawCurve, 0.0f, 0.5f);
        const float curveScale = 1.0f / (1.0f + curve * (2.0f / 3.0f));
        const float sqBias = std::clamp(params.sqBias, -0.5f, 0.5f);
        const float sqSlope = std::clamp(params.sqSlope, 0.0f, 0.5f);
        const float sqScale = 0.85f / (1.0f + sqSlope);
        const float bias = std::clamp(params.asym, 0.0f, 0.6f);
        const float biasOut = tanhOf(bias);
        const float satScale = 1.0f / (1.0f - biasOut * biasOut);
        const float ampUp = invRate / 0.002f;
        const float ampDown = invRate / 0.004f;
        const float ampKeep = 1.0f - invRate / kAmpFall;
        const size_t hold = static_cast<size_t>(kAmpHold * rate);

        for (size_t i = 0; i < n; ++i)
        {
            dt += dtStep;
            g += gStep;
            k += kPer;
            makeup += makeupStep;
            level += levelStep;

            // A ramp with a smoothed step (polyBLEP), bent like a charging capacitor.
            phase += dt;
            if (phase >= 1.0f)
            {
                phase -= 1.0f;
            }
            float saw = 2.0f * phase - 1.0f;
            if (phase < dt)
            {
                const float t = phase / dt;
                saw -= t + t - t * t - 1.0f;
            }
            else if (phase > 1.0f - dt)
            {
                const float t = (phase - 1.0f) / dt;
                saw -= t * t + t + t + 1.0f;
            }
            saw = (saw + curve * ((1.0f / 3.0f) - saw * saw)) * curveScale;

            float osc = saw * 0.6f;
            if (params.square)
            {
                // The square is that ramp, clipped hard. The mean of tanh between two samples
                // instead of its value at one: less aliasing.
                const float u = 6.0f * (saw - sqBias);
                const float uLog = logCosh(u);
                const float du = u - shaperIn;
                const float shaped = __builtin_fabsf(du) < 0.001f ? tanhOf(0.5f * (u + shaperIn))
                                                             : (uLog - shaperLog) / du;
                shaperIn = u;
                shaperLog = uLog;
                osc = (shaped + sqSlope * saw) * sqScale;
            }

            const float filtered = params.diode
                                     ? diode.next(osc * params.filterDrive, g, k) * makeup
                                     : transistor.next(osc, g, k);

            // More on one side than on the other: even harmonics.
            float sat = tanhOf(dcIn.next(filtered, dcKeep) * params.drive + bias) - biasOut;
            sat = dcOut.next(std::clamp(sat * satScale, -1.0f, 1.0f), dcKeep);

            // A slide goes on with the volume of the note before it.
            now.ampFall *= ampKeep;
            if (gate || ended < hold)
            {
                ended = gate ? 0 : ended + 1;
                amp = amp < now.ampFall ? std::min(amp + ampUp, now.ampFall)
                                        : std::max(amp - ampDown, now.ampFall);
                ampEnd = amp * invRate / kAmpEnd;
            }
            else
            {
                amp = amp > ampEnd ? amp - ampEnd : 0.0f;
            }
            out[i] = sat * amp * level;
        }
    }

    static constexpr float kLevel = 0.6f;
    // The TB-303's volume envelope takes a fixed 3 to 4 seconds (R. Whittle, Devil Fish manual),
    // whatever Decay is: this time constant is 5 % after 3.7 s.
    static constexpr float kAmpFall = 1.23f;
    // It ends a note in 16 ms: 8 as loud as before, and 8 of a straight fall (the same manual).
    static constexpr float kAmpHold = 0.008f;
    static constexpr float kAmpEnd = 0.008f;

    float rate;
    float invRate;
    float dcKeep;
    Random random;
    Wander wander[4];
    float jitter[2] = {};

    bool gate = false;
    bool pressed = false; // the key, which may be held for longer than the gate is open
    bool cut = false;     // the gate has closed before the key was let go
    float gateTime = 0.0f; // since the note started
    bool jump = true;
    struct
    {
        float note = 36.0f;
        bool accent = false;
        bool overlaps = false;
        bool follows = false; // the note before it has only just ended, or not at all
        bool rested = false;  // the gate had closed while its key was held
    } event;
    Steps steps;
    State now;
    State before;
    size_t sinceOn = kGrace;
    size_t sinceOff = kGrace;
    float accentCharge = 0.0f;
    float decayScale = 1.0f;

    float phase = 0.0f;
    float dt = 0.0f;
    float g = 0.0f;
    float k = 0.0f;
    float makeup = 1.0f;
    float level = 0.0f;
    float amp = 0.0f;
    float ampEnd = 0.0f;       // how much it falls in a sample at the end of a note
    size_t ended = SIZE_MAX / 2; // samples since the gate closed, up to the hold
    float shaperIn = 0.0f;
    float shaperLog = 0.0f;
    TransistorLadder transistor;
    DiodeLadder diode;
    DcBlock dcIn;
    DcBlock dcOut;
};

} // namespace tb303
