#ifdef FEATURE_SYNTH
#include "synthScreenDraw.h"

#include "FT812.h"
#include "displayStructs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace synthScreenDraw
{
namespace
{
constexpr int kTop = 32;
constexpr int kBottom = 421;
constexpr int kColumn = 100; // a drum's width, and a screen button's

constexpr int kRowSplit = 224; // between the two rows of the synth's screen
constexpr int kLfoX = 600;
constexpr int kFilterX = 400;
constexpr int kSendsX = 650;
constexpr int kCellHeight = 40; // a parameter's name and value, at the bottom of a panel

enum Font
{
    kLight14,
    kLight17,
    kRegular14,
    kBold17,
    kSmall,
};

struct Colors
{
    uint32_t text = 0xFFFFFF;
    uint32_t dim = 0x777777;
    uint32_t faint = 0x323132;
    uint32_t panel = 0x080808;
    uint32_t accent = 0xCD1818;
    uint32_t wave = 0x00E8BE;
};
Colors colors;

// Curves are drawn in eighths of a pixel.
constexpr int kFraction = 3;
constexpr float kUnit = 1 << kFraction;

void box(int x, int y, int w, int h, uint32_t color)
{
    if (w <= 0 || h <= 0)
    {
        return;
    }
    API_COLOR(color);
    API_LINE_WIDTH(16);
    API_BEGIN(RECTS);
    API_VERTEX2F(x, y);
    API_VERTEX2F(x + w - 1, y + h - 1);
}

void frame(int x, int y, int w, int h, uint32_t color)
{
    API_COLOR(color);
    API_LINE_WIDTH(16);
    API_BEGIN(LINE_STRIP);
    API_VERTEX2F(x, y);
    API_VERTEX2F(x + w - 1, y);
    API_VERTEX2F(x + w - 1, y + h - 1);
    API_VERTEX2F(x, y + h - 1);
    API_VERTEX2F(x, y);
}

void text(int x, int y, Font font, uint32_t color, const char* string, int width = 0, int align = 0)
{
    const strFont& f = fonts[font];
    const int length =
      width > 0 ? getMaxTextLengthThatFitSpecificWidth(&f, string, static_cast<uint16_t>(width)) : 0;
    if (string[0] == '\0' || (width > 0 && length == 0))
    {
        return;
    }
    API_COLOR(color);
    API_CMD_TEXT(x, y, f.handle, align, string, length);
}

void curve(uint32_t color, int width = 20)
{
    API_COLOR(color);
    API_LINE_WIDTH(width);
    API_VERTEX_FORMAT(kFraction);
    API_BEGIN(LINE_STRIP);
}

void point(float x, float y)
{
    API_VERTEX2F(static_cast<int16_t>(x * kUnit), static_cast<int16_t>(y * kUnit));
}

void endCurve()
{
    API_VERTEX_FORMAT(0);
}

void panel(int x, int y, int w, int h, const char* title, const char* right = nullptr)
{
    box(x, y, w, h, colors.panel);
    text(x + 8, y + 5, kRegular14, colors.dim, title);
    if (right != nullptr)
    {
        text(x + w - 8, y + 5, kRegular14, colors.text, right, 0, OPT_RIGHTX);
    }
}

// A level from the bottom up, 0..1.
void levelBar(int x, int y, int w, int h, float level, uint32_t color)
{
    box(x, y, w, h, colors.faint);
    const int filled = static_cast<int>(std::lround(std::clamp(level, 0.0f, 1.0f) * h));
    box(x, y + h - filled, w, filled, color);
}

// A row of `count` of them fills the panel.
Rect cellRect(int x, int width, int bottom, int count, int i)
{
    const int left = 4 + (width - 8) * i / count;
    const int right = 4 + (width - 8) * (i + 1) / count;
    return { x + left, bottom - kCellHeight, right - left, kCellHeight - 1 };
}

void cell(const Rect& at, const char* name, const char* value)
{
    const int middle = at.x + at.w / 2;
    text(middle, at.y + 3, kSmall, colors.dim, name, at.w - 2, OPT_CENTERX);
    text(middle, at.y + 20, kSmall, colors.text, value, at.w - 2, OPT_CENTERX);
}

Rect lfoPanel(const Screen& s, int l)
{
    constexpr int kHeight = kBottom - kRowSplit;
    constexpr int kHalf = kHeight / 2 - 1;
    const Rect all = { kLfoX + 1, kRowSplit, 800 - kLfoX - 2, kHeight };
    if (!s.view.lfos[1].shown)
    {
        return l == 0 ? all : Rect{};
    }
    return { all.x, l == 0 ? all.y : all.y + kHeight - kHalf, all.w, kHalf };
}

int shownEnvelopes(const SynthPatchView& view)
{
    return static_cast<int>(
      std::ranges::count_if(view.envelopes, [](const auto& e) { return e.shown; }));
}

// The cursor, when it is on one of these.
void cursor(const Screen& s, int first, int last)
{
    if (s.spot >= first && s.spot <= last)
    {
        const Rect at = spotRect(s, s.spot);
        if (at.w > 0)
        {
            frame(at.x, at.y, at.w, at.h, colors.accent);
        }
    }
}

void seconds(char (&string)[8], float s)
{
    if (s < 0.995f)
    {
        snprintf(string, sizeof(string), "%dms", static_cast<int>(std::lround(s * 1000.0f)));
    }
    else
    {
        snprintf(string, sizeof(string), "%.1fs", static_cast<double>(s));
    }
}

}

void setTheme(const Theme& theme)
{
    colors.text = theme.activeLabelsColors[3];
    colors.dim = theme.activeLabelsColors[0];
    colors.faint = theme.activeLabelsColors[1];
    colors.panel = theme.topBarLabelColors[1];
    colors.accent = theme.frameColors[0];
    colors.wave = theme.patternTrackerColors[2];
}

void wave(const void* screen)
{
    const auto& s = *static_cast<const Screen*>(screen);
    constexpr int kWidth = kFilterX - 2;
    constexpr int kHeight = kRowSplit - kTop - 2;
    panel(1, kTop, kWidth, kHeight, "Waveform");

    const auto& waves = s.view.waves;
    const auto count = static_cast<int>(
      std::ranges::count_if(waves, [](const auto& w) { return w.value.param >= 0; }));
    for (int i = 0; i < count; i++)
    {
        cell(spotRect(s, SynthPatchView::kWaveSpots + i), waves[i].name, waves[i].value.text);
    }
    cursor(s, SynthPatchView::kWaveSpots, SynthPatchView::kWaveSpots + count - 1);

    const int plot = kHeight - 26 - (count > 0 ? kCellHeight : 0);
    const float middle = kTop + 26 + plot / 2.0f;
    const float swing = plot / 2.0f - 4;
    box(1, static_cast<int>(middle), kWidth, 1, colors.faint);
    if (!s.hasWave)
    {
        return;
    }
    curve(colors.wave, 24);
    for (int i = 0; i < SynthScope::kPoints; i++)
    {
        point(3.0f + static_cast<float>(i) * (kWidth - 4) / (SynthScope::kPoints - 1),
              middle - static_cast<float>(s.wave[i]) / 127.0f * swing);
    }
    endCurve();
}

void filter(const void* screen)
{
    const auto& s = *static_cast<const Screen*>(screen);
    const auto& f = s.view.filter;
    constexpr int kX = kFilterX + 1;
    constexpr int kWidth = kSendsX - kFilterX - 2;
    constexpr int kHeight = kRowSplit - kTop - 2;
    if (f.cutoff.param < 0)
    {
        panel(kX, kTop, kWidth, kHeight, s.view.drumCount > 0 ? "Drums have no filter" : "No filter");
        return;
    }
    panel(kX, kTop, kWidth, kHeight, "Filter", f.name);

    using Type = SynthPatchView::FilterType;
    constexpr int kPoints = 56;
    constexpr float kPlotTop = kTop + 28;
    constexpr float kPlotBottom = kTop + kHeight - kCellHeight - 3;
    constexpr float kMaxDb = 26.0f;
    constexpr float kMinDb = -42.0f;
    const float cutoff = std::clamp(f.hz, 20.0f, 20000.0f);
    const float q = 0.6f + f.amount * f.amount * 14.0f;
    box(kX, static_cast<int>(kPlotTop + kMaxDb / (kMaxDb - kMinDb) * (kPlotBottom - kPlotTop)), kWidth, 1, colors.faint);
    curve(colors.text);
    for (int i = 0; i < kPoints; i++)
    {
        const float along = static_cast<float>(i) / (kPoints - 1);
        const float ratio = 20.0f * std::exp2(along * 9.9658f) / cutoff; // 20 Hz to 20 kHz
        const float square = ratio * ratio;
        const float resonant = 1.0f / std::sqrt((1 - square) * (1 - square) + square / (q * q));
        const float gentle = 1.0f / (1 + square);
        float gain = resonant * (f.steep ? gentle : 1.0f);
        switch (f.type)
        {
            case Type::kLowPass: break;
            case Type::kHighPass: gain *= f.steep ? square * square : square; break;
            case Type::kBandPass: gain *= f.steep ? 2 * square : ratio; break;
            case Type::kNotch:
                gain = std::fabs(1 - square) / std::sqrt((1 - square) * (1 - square) + square * 2);
                break;
        }
        const float db = std::clamp(20.0f * std::log10(std::max(gain, 1e-5f)), kMinDb, kMaxDb);
        point(kX + 4 + along * (kWidth - 8),
              kPlotTop + (kMaxDb - db) / (kMaxDb - kMinDb) * (kPlotBottom - kPlotTop));
        if (db == kMinDb && ratio > 1)
        {
            break; // the rest is silent
        }
    }
    endCurve();
    const struct
    {
        int spot;
        const char* name;
        const char* value;
    } cells[] = { { SynthPatchView::kCutoffSpot, "Cutoff", f.cutoff.text },
                  { SynthPatchView::kResonanceSpot, "Resonance", f.resonance.text },
                  { SynthPatchView::kFilterEnvSpot, "Env", f.envelope.text } };
    for (const auto& c : cells)
    {
        if (s.view.paramAt(c.spot) >= 0)
        {
            cell(spotRect(s, c.spot), c.name, c.value);
        }
    }
    cursor(s, SynthPatchView::kTypeSpot, SynthPatchView::kFilterEnvSpot);
}

void sends(const void* screen)
{
    const auto& s = *static_cast<const Screen*>(screen);
    constexpr int kX = kSendsX + 1;
    constexpr int kWidth = 800 - kSendsX - 2;
    constexpr int kHeight = kRowSplit - kTop - 2;
    box(kX, kTop, kWidth, kHeight, colors.panel);
    char values[3][8];
    snprintf(values[0], sizeof(values[0]), "%d", s.reverb);
    snprintf(values[1], sizeof(values[1]), "%d", s.delay);
    snprintf(values[2], sizeof(values[2]), "%.1f", static_cast<double>(s.gainDb));
    const float levels[] = { s.reverb / 100.0f, s.delay / 100.0f, s.gain };
    static constexpr const char* kNames[] = { "Rev", "Dly", "dB" };
    constexpr int kEach = kWidth / 3;
    for (int i = 0; i < 3; i++)
    {
        const int middle = kX + i * kEach + kEach / 2;
        text(middle, kTop + 5, kRegular14, colors.dim, kNames[i], 0, OPT_CENTERX);
        levelBar(middle - 9, kTop + 28, 18, kHeight - 56, levels[i], colors.text);
        text(middle, kTop + kHeight - 21, kRegular14, colors.text, values[i], 0, OPT_CENTERX);
    }
    cursor(s, SynthPatchView::kReverbSpot, SynthPatchView::kLevelSpot);
}

namespace
{
void drums(const Screen& s)
{
    constexpr int kY = kRowSplit;
    constexpr int kHeight = kBottom - kRowSplit;
    const int count = s.view.drumCount;
    for (int i = 0; i < count; i++)
    {
        const auto& drum = s.view.drums[i];
        const int x = i * kColumn;
        box(x + 1, kY, kColumn - 3, kHeight, colors.panel);
        text(x + kColumn / 2 - 1, kY + 5, kRegular14, colors.text, drum.name, 0, OPT_CENTERX);
        const float values[] = { drum.level, drum.reverb, drum.delay };
        const char* const names[] = { "L", "R", "D" };
        for (int v = 0; v < 3; v++)
        {
            const int middle = x + 22 + v * 27;
            levelBar(middle - 7, kY + 28, 14, kHeight - 52, values[v], v == 0 ? colors.text : colors.wave);
            text(middle, kY + kHeight - 20, kSmall, colors.dim, names[v], 0, OPT_CENTERX);
        }
    }
}

void envelope(const SynthPatchView::Envelope& e, int x, int width)
{
    constexpr int kY = kRowSplit;
    constexpr int kHeight = kBottom - kRowSplit;
    panel(x, kY, width, kHeight, e.name);
    constexpr float kPlotTop = kY + 34;
    constexpr float kPlotBottom = kY + kHeight - kCellHeight - 6;
    // The square root leaves room for short times next to long ones.
    const float part = (width - 16) * 0.27f;
    auto along = [part](float s) { return part * std::sqrt(std::clamp(s, 0.0f, 10.0f) / 10.0f); };
    const float left = x + 8;
    const float peak = left + along(e.attack);
    const float sustain = peak + along(e.decay);
    const float off = sustain + (width - 16) * 0.19f;
    const float end = off + along(e.release);
    const float sustainY = kPlotBottom - e.sustain * (kPlotBottom - kPlotTop);
    box(x + 8, static_cast<int>(kPlotBottom), width - 16, 1, colors.faint);
    curve(colors.wave, 24);
    point(left, kPlotBottom);
    point(peak, kPlotTop);
    // Decay and release bend: they get slower on their way.
    constexpr int kSteps = 6;
    auto bend = [](float t) { return (1 - std::exp(-3.0f * t)) / (1 - std::exp(-3.0f)); };
    for (int i = 1; i <= kSteps; i++)
    {
        const float t = static_cast<float>(i) / kSteps;
        point(peak + (sustain - peak) * t, kPlotTop + (sustainY - kPlotTop) * bend(t));
    }
    point(off, sustainY);
    for (int i = 1; i <= kSteps; i++)
    {
        const float t = static_cast<float>(i) / kSteps;
        point(off + (end - off) * t, sustainY + (kPlotBottom - sustainY) * bend(t));
    }
    endCurve();

    char values[4][8];
    seconds(values[0], e.attack);
    seconds(values[1], e.decay);
    snprintf(values[2], sizeof(values[2]), "%d%%", static_cast<int>(std::lround(e.sustain * 100)));
    seconds(values[3], e.release);
    static constexpr const char* kNames[] = { "A", "D", "S", "R" };
    for (int i = 0; i < 4; i++)
    {
        cell(cellRect(x, width, kY + kHeight, 4, i), kNames[i], values[i]);
    }
}

void lfo(const SynthPatchView::Lfo& l, int y, int height)
{
    constexpr int kX = kLfoX + 1;
    constexpr int kWidth = 800 - kLfoX - 2;
    if (!l.shown)
    {
        panel(kX, y, kWidth, height, "No LFO");
        return;
    }
    panel(kX, y, kWidth, height, l.name, l.rate);
    text(kX + 56, y + 6, kSmall, colors.dim, l.shape);
    const float middle = y + 26 + (height - 26) / 2.0f;
    const float swing = ((height - 26) / 2.0f - 8) * l.depth;
    const float left = kX + 8;
    constexpr float kLength = kWidth - 16;
    // One second, or one wave when that is longer.
    const float waves = std::clamp(l.hz, 1.0f, 24.0f);
    box(kX + 8, static_cast<int>(middle), kWidth - 16, 1, colors.faint);
    curve(colors.text);
    using Wave = SynthPatchView::Wave;
    auto at = [&](float phase, float value)
    { point(left + std::min(phase / waves, 1.0f) * kLength, middle - value * swing); };
    if (l.wave == Wave::kSine)
    {
        const int points = std::clamp(static_cast<int>(waves * 12), 24, 160);
        for (int i = 0; i <= points; i++)
        {
            const float phase = waves * static_cast<float>(i) / points;
            at(phase, std::sin(phase * 6.2831853f));
        }
        endCurve();
        return;
    }
    // The others are straight lines, cut off at the end.
    float lastPhase = 0;
    float lastValue = 0;
    auto to = [&](float phase, float value)
    {
        if (lastPhase >= waves && phase > lastPhase)
        {
            return;
        }
        if (phase > waves)
        {
            value = lastValue + (value - lastValue) * (waves - lastPhase) / (phase - lastPhase);
            phase = waves;
        }
        at(phase, value);
        lastPhase = phase;
        lastValue = value;
    };
    uint32_t seed = 7;
    for (int w = 0; w < static_cast<int>(std::ceil(waves)); w++)
    {
        const auto start = static_cast<float>(w);
        switch (l.wave)
        {
            case Wave::kTriangle:
                to(start, 0);
                to(start + 0.25f, 1);
                to(start + 0.75f, -1);
                to(start + 1, 0);
                break;
            case Wave::kRampUp:
                to(start, -1);
                to(start + 1, 1);
                break;
            case Wave::kRampDown:
                to(start, 1);
                to(start + 1, -1);
                break;
            case Wave::kSquare:
                to(start, 1);
                to(start + 0.5f, 1);
                to(start + 0.5f, -1);
                to(start + 1, -1);
                break;
            default:
            {
                seed = seed * 1664525u + 1013904223u;
                const float value = static_cast<float>((seed >> 16) & 255) / 127.5f - 1;
                to(start, value);
                to(start + 1, value);
                break;
            }
        }
    }
    endCurve();
}
}

void envelopes(const void* screen)
{
    const auto& s = *static_cast<const Screen*>(screen);
    if (s.view.drumCount > 0)
    {
        drums(s);
        cursor(s, SynthPatchView::kDrumSpots, SynthPatchView::kSpots - 1);
        return;
    }
    const auto& all = s.view.envelopes;
    const int count = shownEnvelopes(s.view);
    if (count == 0)
    {
        return;
    }
    const int width = kLfoX / count;
    int x = 0;
    for (const auto& e : all)
    {
        if (e.shown)
        {
            envelope(e, x + 1, width - 2);
            x += width;
        }
    }
    cursor(s, SynthPatchView::kEnvelopeSpots, SynthPatchView::kLfoSpots - 1);
}

void lfos(const void* screen)
{
    const auto& s = *static_cast<const Screen*>(screen);
    constexpr int kX = kLfoX + 1;
    constexpr int kWidth = 800 - kLfoX - 2;
    constexpr int kHeight = kBottom - kRowSplit;
    if (s.view.drumCount > 0)
    {
        panel(kX, kRowSplit, kWidth, kHeight, "L  level");
        text(kX + 8, kRowSplit + 25, kRegular14, colors.dim, "R  reverb send");
        text(kX + 8, kRowSplit + 45, kRegular14, colors.dim, "D  delay send");
        return;
    }
    for (int l = 0; l < SynthPatchView::kLfos; l++)
    {
        const Rect at = lfoPanel(s, l);
        if (at.w > 0)
        {
            lfo(s.view.lfos[l], at.y, at.h);
        }
    }
    cursor(s, SynthPatchView::kLfoSpots, SynthPatchView::kDrumSpots - 1);
}

// ---------------------------------------------------------------- the cursor

Rect spotRect(const Screen& s, int spot)
{
    using View = SynthPatchView;
    constexpr int kUpperHeight = kRowSplit - kTop - 2;
    constexpr int kUpperBottom = kTop + kUpperHeight;
    const auto& view = s.view;
    if (spot >= View::kReverbSpot && spot <= View::kLevelSpot)
    {
        constexpr int kEach = (800 - kSendsX - 2) / 3;
        const int middle = kSendsX + 1 + (spot - View::kReverbSpot) * kEach + kEach / 2;
        return { middle - 21, kTop + 1, 42, kUpperHeight - 2 };
    }
    if (view.paramAt(spot) < 0)
    {
        return {};
    }
    if (spot >= View::kDrumSpots)
    {
        const int drum = (spot - View::kDrumSpots) / 3;
        const int middle = drum * kColumn + 22 + (spot - View::kDrumSpots) % 3 * 27;
        return { middle - 12, kRowSplit + 25, 24, kBottom - kRowSplit - 27 };
    }
    if (view.drumCount > 0)
    {
        return {};
    }
    if (spot < View::kTypeSpot)
    {
        int count = 0;
        while (count < View::kWaves && view.waves[count].value.param >= 0)
        {
            count++;
        }
        return cellRect(1, kFilterX - 2, kUpperBottom, count, spot - View::kWaveSpots);
    }
    if (spot < View::kReverbSpot)
    {
        constexpr int kX = kFilterX + 1;
        constexpr int kWidth = kSendsX - kFilterX - 2;
        if (view.filter.cutoff.param < 0)
        {
            return {};
        }
        return spot == View::kTypeSpot
                 ? Rect{ kX + 62, kTop + 2, kWidth - 65, 22 }
                 : cellRect(kX, kWidth, kUpperBottom, 3, spot - View::kCutoffSpot);
    }
    if (spot < View::kLfoSpots)
    {
        const int envelope = (spot - View::kEnvelopeSpots) / 4;
        int before = 0;
        for (int e = 0; e < envelope; e++)
        {
            before += view.envelopes[e].shown ? 1 : 0;
        }
        const int width = kLfoX / shownEnvelopes(view);
        return cellRect(
          before * width + 1, width - 2, kBottom, 4, (spot - View::kEnvelopeSpots) % 4);
    }
    const int l = (spot - View::kLfoSpots) / 2;
    const Rect all = lfoPanel(s, l);
    if (all.w == 0)
    {
        return {};
    }
    return (spot - View::kLfoSpots) % 2 == 1
             ? Rect{ all.x + all.w - 78, all.y + 2, 76, 22 }
             : Rect{ all.x + 2, all.y + 25, all.w - 4, all.h - 27 };
}

int nextSpot(const Screen& s, const Rect& from, int x, int y)
{
    auto middleX = [](const Rect& r) { return r.x + r.w / 2; };
    auto middleY = [](const Rect& r) { return r.y + r.h / 2; };
    auto row = [&](const Rect& r) { return middleY(r) < kRowSplit ? 0 : 1; };
    // How far apart two stretches are; 0 when they overlap.
    auto gap = [](int a, int aSize, int b, int bSize)
    { return std::max({ 0, b - (a + aSize), a - (b + bSize) }); };

    int best = SynthPatchView::kNoSpot;
    int bestFar = 0;
    for (int spot = 0; spot < SynthPatchView::kSpots; spot++)
    {
        const Rect to = spotRect(s, spot);
        if (to.w == 0)
        {
            continue;
        }
        const bool ahead = x > 0   ? to.x >= from.x + from.w
                           : x < 0 ? to.x + to.w <= from.x
                           : y > 0 ? to.y + to.h <= from.y
                                   : to.y >= from.y + from.h;
        const int across = gap(from.x, from.w, to.x, to.w);
        // Left and right stay in the row. Up and down inside of a row stay in the column.
        if (!ahead || (row(to) == row(from) ? y != 0 && across > 0 : x != 0))
        {
            continue;
        }
        const int down = gap(from.y, from.h, to.y, to.h);
        const int aside = x != 0 ? std::abs(middleY(to) - middleY(from))
                                 : std::abs(middleX(to) - middleX(from));
        const int far = 16 * (x != 0 ? across + 2 * down : down + 2 * across) + aside;
        if (best < 0 || far < bestFar)
        {
            best = spot;
            bestFar = far;
        }
    }
    return best;
}
}
#endif
