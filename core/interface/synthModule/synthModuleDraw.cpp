#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "synthModuleDraw.h"

#include "FT812.h"
#include "displayStructs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace synthModuleDraw
{
namespace
{
constexpr int kTop = 32;
constexpr int kBottom = 421;
constexpr int kColumn = 100; // a screen button's width

constexpr int kRowSplit = 224; // between the two rows of the synth's screen
constexpr int kLfoX = 600;
constexpr int kFilterX = 400;
constexpr int kSendsX = 650;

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
    uint32_t meter = 0x30CB3F;
    uint32_t wave = 0x00E8BE;
    uint32_t warning = 0xFEF749;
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

// A level from the bottom up. `now` is the part of it that sounds.
void levelBar(int x, int y, int w, int h, float level, float now, uint32_t color)
{
    box(x, y, w, h, colors.faint);
    const int filled = static_cast<int>(std::lround(std::clamp(level, 0.0f, 1.0f) * h));
    box(x, y + h - filled, w, filled, color);
    const int sounding = static_cast<int>(std::lround(std::clamp(now, 0.0f, 1.0f) * h));
    box(x, y + h - sounding, w, sounding, now > 0.7f ? colors.warning : colors.meter);
}

// `right` is where it ends.
void mark(int right, int y, bool muted, bool soloed)
{
    if (muted)
    {
        text(right, y, kSmall, colors.accent, "MUTE", 0, OPT_RIGHTX);
    }
    else if (soloed)
    {
        text(right, y, kSmall, colors.warning, "SOLO", 0, OPT_RIGHTX);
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

// Breaks a name into lines at spaces, or anywhere when a word is too long.
void wrapped(int x, int y, int width, int maxLines, Font font, uint32_t color, const char* string)
{
    constexpr int kLineHeight = 18;
    char line[40];
    for (int i = 0; i < maxLines && string[0] != '\0'; i++)
    {
        while (string[0] == ' ')
        {
            string++;
        }
        const int left = static_cast<int>(strlen(string));
        int length = getMaxTextLengthThatFitSpecificWidth(
          &fonts[font], string, static_cast<uint16_t>(width));
        length = std::clamp(length, 1, static_cast<int>(sizeof(line)) - 1);
        if (length < left && i + 1 < maxLines)
        {
            int space = length;
            while (space > 0 && string[space] != ' ')
            {
                space--;
            }
            length = space > 0 ? space : length;
        }
        length = std::min(length, left);
        memcpy(line, string, length);
        line[length] = '\0';
        text(x, y + i * kLineHeight, font, color, line, 0, OPT_CENTERX);
        string += length;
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
    colors.meter = theme.green;
    colors.wave = theme.patternTrackerColors[2];
    colors.warning = theme.patternTrackerColors[3];
}

void noteName(char (&string)[5], int note)
{
    static constexpr const char* kNames[] = { "C-", "C#", "D-", "D#", "E-", "F-",
                                              "F#", "G-", "G#", "A-", "A#", "B-" };
    if (note < 0 || note > 127)
    {
        string[0] = '\0';
        return;
    }
    snprintf(string, sizeof(string), "%s%d", kNames[note % 12], note / 12);
}

void strip(const void* view)
{
    const auto& s = *static_cast<const Strip*>(view);
    const int x = s.index * kColumn;
    const int middle = x + kColumn / 2 - 1;
    const uint32_t name = s.playable && s.audible ? colors.text : colors.dim;

    box(x + 1, kTop, kColumn - 3, kBottom - kTop, colors.panel);

    char string[24];
    snprintf(string, sizeof(string), "%d", s.index + 1);
    text(x + 7, kTop + 6, kSmall, colors.dim, string);
    mark(x + kColumn - 10, kTop + 6, s.muted, s.soloed);
    text(middle, kTop + 20, kBold17, name, s.engine, 0, OPT_CENTERX);
    if (s.status != nullptr)
    {
        wrapped(middle, kTop + 48, kColumn - 10, 3, kRegular14, colors.dim, s.status);
    }
    else
    {
        wrapped(middle,
                kTop + 48,
                kColumn - 10,
                3,
                kRegular14,
                s.edited ? colors.warning : name,
                s.patch);
    }

    constexpr int kBarTop = kTop + 112;
    constexpr int kBarHeight = 190;
    const int value = s.bar == Bar::kLevel ? s.level : s.bar == Bar::kReverb ? s.reverb : s.delay;
    const uint32_t color = !s.playable || !s.audible ? colors.dim : s.bar == Bar::kLevel ? colors.text : colors.wave;
    levelBar(middle - 18, kBarTop, 24, kBarHeight, value / 100.0f, 0, color);
    levelBar(middle + 10, kBarTop, 8, kBarHeight, 0, s.meter, colors.meter);
    snprintf(string, sizeof(string), "%d", value);
    text(middle, kBarTop + kBarHeight + 6, kRegular14, colors.text, string, 0, OPT_CENTERX);
    if (s.bar != Bar::kLevel)
    {
        snprintf(string, sizeof(string), "Level %d", s.level);
        text(middle, kBarTop + kBarHeight + 25, kSmall, colors.dim, string, 0, OPT_CENTERX);
    }
    else if (s.reverb > 0 || s.delay > 0)
    {
        snprintf(string, sizeof(string), "R%d D%d", s.reverb, s.delay);
        text(middle, kBarTop + kBarHeight + 25, kSmall, colors.dim, string, 0, OPT_CENTERX);
    }

    char note[5];
    noteName(note, s.note);
    constexpr int kNoteY = kBottom - 38;
    if (s.noteOn)
    {
        box(x + 14, kNoteY, kColumn - 29, 28, colors.wave);
    }
    text(middle,
         kNoteY + 14,
         kBold17,
         s.noteOn ? colors.panel : colors.dim,
         note[0] != '\0' ? note : "---",
         0,
         OPT_CENTERX | OPT_CENTERY);

    if (s.selected)
    {
        frame(x + 1, kTop, kColumn - 3, kBottom - kTop, colors.accent);
    }
}

void buttons(const void* view)
{
    constexpr int kY = 424;
    constexpr int kHeight = 55;
    const auto& row = static_cast<const Buttons*>(view)->buttons;
    for (int i = 0; i < static_cast<int>(row.size()); i++)
    {
        const auto& button = row[i];
        const int x = i * kColumn;
        const int middle = x + kColumn / 2 - 1;
        const bool two = button.value[0] != '\0';
        box(x + 1, kY, kColumn - 3, kHeight, colors.panel);
        text(middle,
             kY + (two ? 16 : kHeight / 2),
             kRegular14,
             button.enabled && !two ? colors.text : colors.dim,
             button.name,
             kColumn - 4,
             OPT_CENTERX | OPT_CENTERY);
        if (two)
        {
            text(middle,
                 kY + 38,
                 kRegular14,
                 button.enabled ? colors.text : colors.dim,
                 button.value,
                 kColumn - 4,
                 OPT_CENTERX | OPT_CENTERY);
        }
        if (button.selected)
        {
            frame(x + 1, kY, kColumn - 3, kHeight, colors.accent);
        }
    }
}

void wave(const void* view)
{
    const auto& s = *static_cast<const Synth*>(view);
    constexpr int kWidth = kFilterX - 2;
    constexpr int kHeight = kRowSplit - kTop - 2;
    char note[5];
    noteName(note, s.note);
    panel(1, kTop, kWidth, kHeight, "Waveform");
    text(kWidth - 8,
         kTop + 4,
         kBold17,
         s.noteOn ? colors.wave : colors.dim,
         note[0] != '\0' ? note : "---",
         0,
         OPT_RIGHTX);

    mark(kWidth / 2 + 20, kTop + 7, s.muted, s.soloed);

    constexpr float kMiddle = kTop + 26 + (kHeight - 26) / 2.0f;
    constexpr float kSwing = (kHeight - 26) / 2.0f - 8;
    box(1, static_cast<int>(kMiddle), kWidth, 1, colors.faint);
    if (!s.hasWave)
    {
        return;
    }
    curve(colors.wave, 24);
    for (int i = 0; i < SynthModule::kScopePoints; i++)
    {
        point(3.0f + static_cast<float>(i) * (kWidth - 4) / (SynthModule::kScopePoints - 1),
              kMiddle - static_cast<float>(s.wave[i]) / 127.0f * kSwing);
    }
    endCurve();
}

void filter(const void* view)
{
    const auto& s = *static_cast<const Synth*>(view);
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

    using Type = SynthModuleView::FilterType;
    constexpr int kPoints = 56;
    constexpr float kPlotTop = kTop + 28;
    constexpr float kPlotBottom = kTop + kHeight - 26;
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
    char string[32];
    snprintf(string, sizeof(string), "%s", f.cutoff.text);
    text(kX + 8, kTop + kHeight - 21, kRegular14, colors.text, string);
    snprintf(string, sizeof(string), "Res %s", f.resonance.text);
    text(kX + kWidth - 8, kTop + kHeight - 21, kRegular14, colors.text, string, 0, OPT_RIGHTX);
}

void sends(const void* view)
{
    const auto& s = *static_cast<const Synth*>(view);
    constexpr int kX = kSendsX + 1;
    constexpr int kWidth = 800 - kSendsX - 2;
    constexpr int kHeight = kRowSplit - kTop - 2;
    box(kX, kTop, kWidth, kHeight, colors.panel);
    const struct
    {
        const char* name;
        int value;
    } bars[] = { { "Rev", s.reverb }, { "Dly", s.delay }, { "Lvl", s.level } };
    constexpr int kEach = kWidth / 3;
    for (int i = 0; i < 3; i++)
    {
        const int middle = kX + i * kEach + kEach / 2 - 3;
        text(middle, kTop + 5, kRegular14, colors.dim, bars[i].name, 0, OPT_CENTERX);
        levelBar(middle - 9, kTop + 28, 18, kHeight - 56, bars[i].value / 100.0f, 0, colors.text);
        char value[8];
        snprintf(value, sizeof(value), "%d", bars[i].value);
        text(middle, kTop + kHeight - 21, kRegular14, colors.text, value, 0, OPT_CENTERX);
    }
    levelBar(kX + kWidth - 9, kTop + 28, 5, kHeight - 56, 0, s.meter, colors.meter);
}

namespace
{
void drums(const Synth& s)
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
            levelBar(middle - 7, kY + 28, 14, kHeight - 52, values[v], 0, v == 0 ? colors.text : colors.wave);
            text(middle, kY + kHeight - 20, kSmall, colors.dim, names[v], 0, OPT_CENTERX);
        }
    }
}

void envelope(const SynthModuleView::Envelope& e, int x, int width)
{
    constexpr int kY = kRowSplit;
    constexpr int kHeight = kBottom - kRowSplit;
    panel(x, kY, width, kHeight, e.name);
    constexpr float kPlotTop = kY + 34;
    constexpr float kPlotBottom = kY + kHeight - 46;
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
        const int middle = x + 4 + (width - 8) * (2 * i + 1) / 8;
        text(middle, kY + kHeight - 38, kSmall, colors.dim, kNames[i], 0, OPT_CENTERX);
        text(middle, kY + kHeight - 21, kSmall, colors.text, values[i], 0, OPT_CENTERX);
    }
}

void lfo(const SynthModuleView::Lfo& l, int y, int height)
{
    constexpr int kX = kLfoX + 1;
    constexpr int kWidth = 800 - kLfoX - 2;
    if (!l.shown)
    {
        panel(kX, y, kWidth, height, "No LFO");
        return;
    }
    panel(kX, y, kWidth, height, l.name, l.rate);
    const float middle = y + 26 + (height - 26) / 2.0f;
    const float swing = ((height - 26) / 2.0f - 8) * l.depth;
    const float left = kX + 8;
    constexpr float kLength = kWidth - 16;
    // One second, or one wave when that is longer.
    const float waves = std::clamp(l.hz, 1.0f, 24.0f);
    box(kX + 8, static_cast<int>(middle), kWidth - 16, 1, colors.faint);
    curve(colors.text);
    using Wave = SynthModuleView::Wave;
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

void envelopes(const void* view)
{
    const auto& s = *static_cast<const Synth*>(view);
    if (s.view.drumCount > 0)
    {
        drums(s);
        return;
    }
    const auto& all = s.view.envelopes;
    const auto count = static_cast<int>(
      std::ranges::count_if(all, [](const auto& e) { return e.shown; }));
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
}

void lfos(const void* view)
{
    const auto& s = *static_cast<const Synth*>(view);
    constexpr int kX = kLfoX + 1;
    constexpr int kWidth = 800 - kLfoX - 2;
    constexpr int kHeight = kBottom - kRowSplit;
    if (s.showEngines)
    {
        constexpr int kLine = 17;
        box(kX, kRowSplit, kWidth, kHeight, colors.panel);
        const int first = s.firstEngine();
        for (int i = 0; i < std::min(s.engineCount, Synth::kEngines); i++)
        {
            const bool chosen = first + i == s.engine;
            const int y = kRowSplit + 5 + i * kLine;
            if (chosen)
            {
                box(kX + 3, y, kWidth - 6, kLine, colors.faint);
            }
            text(kX + 12, y, kRegular14, chosen ? colors.text : colors.dim, s.engines[i]);
        }
        frame(kX, kRowSplit, kWidth, kHeight, colors.accent);
        return;
    }
    if (s.view.drumCount > 0)
    {
        panel(kX, kRowSplit, kWidth, kHeight, "L  level");
        text(kX + 8, kRowSplit + 25, kRegular14, colors.dim, "R  reverb send");
        text(kX + 8, kRowSplit + 45, kRegular14, colors.dim, "D  delay send");
        return;
    }
    if (s.view.lfos[1].shown)
    {
        constexpr int kHalf = kHeight / 2 - 1;
        lfo(s.view.lfos[0], kRowSplit, kHalf);
        lfo(s.view.lfos[1], kRowSplit + kHeight - kHalf, kHalf);
        return;
    }
    lfo(s.view.lfos[0], kRowSplit, kHeight);
}
}
#endif
