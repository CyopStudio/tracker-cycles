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
constexpr int kCellHeight = 40; // a parameter's name and value, at the bottom of a panel
constexpr int kButtonsY = 424;
constexpr int kButtonsHeight = 55;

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

Rect lfoPanel(const Synth& s, int l)
{
    // An FM synth has a row of values below its LFO.
    const int kHeight = kBottom - kRowSplit - (s.view.own == SynthModuleView::Own::kFm ? kCellHeight : 0);
    const int kHalf = kHeight / 2 - 1;
    const Rect all = { kLfoX + 1, kRowSplit, 800 - kLfoX - 2, kHeight };
    if (!s.view.lfos[1].shown)
    {
        return l == 0 ? all : Rect{};
    }
    return { all.x, l == 0 ? all.y : all.y + kHeight - kHalf, all.w, kHalf };
}

int shownEnvelopes(const SynthModuleView& view)
{
    return static_cast<int>(
      std::ranges::count_if(view.envelopes, [](const auto& e) { return e.shown; }));
}

// The panels of a 303 and of the piano: the first parameter, and how many. The last is where the LFOs
// are.
struct OwnPanel
{
    const char* title;
    int first;
    int count;
};
constexpr OwnPanel kAcidPanels[] = {
    { "Filter sweep", SynthModuleView::kAttack, 2 },
    { "Accent, slide", SynthModuleView::kAccent, 4 },
    { "Drive", SynthModuleView::kDrive, 4 },
    { "Unit", SynthModuleView::kUnit, 4 }, // and the gate length
};
constexpr OwnPanel kPianoPanels[] = {
    { "Strings", SynthModuleView::kStringDecay, 3 },
    { "Hammer", SynthModuleView::kHardness, 3 },
    { "Stereo", SynthModuleView::kWidth, 1 },
    { "Tuning", SynthModuleView::kFine, 3 },
};

const auto& ownPanels(const SynthModuleView& view)
{
    return view.own == SynthModuleView::Own::kPiano ? kPianoPanels : kAcidPanels;
}

Rect panelCell(const SynthModuleView& view, int param)
{
    if (view.own == SynthModuleView::Own::kFm)
    {
        return param < SynthModuleView::kLfoPitch
                 ? cellRect(param % SynthModuleView::kOperators * kColumn + 1,
                            kColumn - 2,
                            kBottom,
                            2,
                            param / SynthModuleView::kOperators)
                 : cellRect(kLfoX + 1, 198, kBottom, 3, param - SynthModuleView::kLfoPitch);
    }
    const auto& panels = ownPanels(view);
    int p = 0;
    while (param >= panels[p].first + panels[p].count)
    {
        p++;
    }
    return cellRect(p * 200 + 1, 198, kBottom, panels[p].count, param - panels[p].first);
}

// A kit's nine drums are in the space of the envelopes, and what they share in that of the LFOs.
constexpr int kPadBars = kRowSplit + 56;
constexpr int kPadBarsHeight = kBottom - kPadBars - 19;

Rect padRect(int drum)
{
    const int left = kLfoX * drum / SynthModuleView::kKitDrums;
    const int right = kLfoX * (drum + 1) / SynthModuleView::kKitDrums;
    return { left + 1, kRowSplit, right - left - 2, kBottom - kRowSplit };
}

int padBarMiddle(int drum, int param)
{
    const Rect pad = padRect(drum);
    return pad.x + pad.w / 2 + (param - SynthModuleView::kDrumDecay) * 20;
}

int masterMiddle(int i)
{
    return kLfoX + 1 + 20 + i * 39;
}

// The cursor, when it is on one of these.
void cursor(const Synth& s, int first, int last)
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
void wrapped(int x, int y, int width, int maxLines, Font font, uint32_t color, const char* string, int lineHeight = 18)
{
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
        text(x, y + i * lineHeight, font, color, line, 0, OPT_CENTERX);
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
    constexpr int kY = kButtonsY;
    constexpr int kHeight = kButtonsHeight;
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
    if (s.view.kit)
    {
        // The scope has all that plays, the values are the drum's.
        char title[24];
        snprintf(title, sizeof(title), "%d %s", s.view.kitDrum + 1, s.view.pads[s.view.kitDrum].sound);
        panel(1, kTop, kWidth, kHeight, title);
    }
    else
    {
        panel(1, kTop, kWidth, kHeight, "Waveform");
    }
    text(kWidth - 8,
         kTop + 4,
         kBold17,
         s.noteOn ? colors.wave : colors.dim,
         note[0] != '\0' ? note : "---",
         0,
         OPT_RIGHTX);

    mark(kWidth / 2 + 20, kTop + 7, s.muted, s.soloed);

    const auto& waves = s.view.waves;
    const auto count = static_cast<int>(
      std::ranges::count_if(waves, [](const auto& w) { return w.value.param >= 0; }));
    for (int i = 0; i < count; i++)
    {
        cell(spotRect(s, SynthModuleView::kWaveSpots + i), waves[i].name, waves[i].value.text);
    }
    cursor(s, SynthModuleView::kWaveSpots, SynthModuleView::kWaveSpots + count - 1);

    const int plot = kHeight - 26 - (count > 0 ? kCellHeight : 0);
    const float middle = kTop + 26 + plot / 2.0f;
    const float swing = plot / 2.0f - 4;
    box(1, static_cast<int>(middle), kWidth, 1, colors.faint);
    if (!s.hasWave)
    {
        return;
    }
    curve(colors.wave, 24);
    for (int i = 0; i < SynthModule::kScopePoints; i++)
    {
        point(3.0f + static_cast<float>(i) * (kWidth - 4) / (SynthModule::kScopePoints - 1),
              middle - static_cast<float>(s.wave[i]) / 127.0f * swing);
    }
    endCurve();
}

namespace
{
// How the drum at the top starts and dies away, and how far its pitch falls. Not to scale: the
// engine gives the decay in percent only.
void kitDrum(const Synth& s)
{
    using View = SynthModuleView;
    constexpr int kX = kFilterX + 1;
    constexpr int kWidth = kSendsX - kFilterX - 2;
    constexpr int kHeight = kRowSplit - kTop - 2;
    const auto& v = s.view;
    panel(kX, kTop, kWidth, kHeight, "Level");
    text(kX + kWidth - 8, kTop + 6, kSmall, colors.accent, "pitch", 0, OPT_RIGHTX);
    constexpr float kPlotTop = kTop + 30;
    constexpr float kPlotBottom = kTop + kHeight - kCellHeight - 6;
    constexpr float kLength = kWidth - 16;
    constexpr int kSteps = 24;
    const auto& pad = v.pads[v.kitDrum];
    const float rise = v.drumAttack * 0.15f;
    box(kX + 8, static_cast<int>(kPlotBottom), kWidth - 16, 1, colors.faint);
    for (const bool pitch : { true, false })
    {
        const float height = (pitch ? v.pitchEnv : pad.level) * (kPlotBottom - kPlotTop);
        const float fall = pitch ? 0.02f + 0.2f * v.pitchDecay : 0.04f + 0.9f * pad.decay * pad.decay;
        const float start = pitch ? 0 : rise;
        if (pitch && v.pitchEnv <= 0)
        {
            continue;
        }
        curve(pitch ? colors.accent : colors.wave, 24);
        point(kX + 8, kPlotBottom);
        for (int i = 0; i <= kSteps; i++)
        {
            const float t = static_cast<float>(i * i) / (kSteps * kSteps) * (1 - start);
            point(kX + 8 + (start + t) * kLength, kPlotBottom - height * std::exp(-3.0f * t / fall));
        }
        endCurve();
    }
    static constexpr const char* kNames[] = { "Filter", "P.Env", "P.Decay", "Pan" };
    for (int i = 0; i < 4; i++)
    {
        const int spot = i == 0 ? static_cast<int>(View::kCutoffSpot) : View::kKitDrumSpots + i - 1;
        if (v.paramAt(spot) >= 0)
        {
            cell(spotRect(s, spot), kNames[i], i == 0 ? v.filter.cutoff.text : v.drumValues[i - 1].text);
        }
    }
    cursor(s, View::kCutoffSpot, View::kCutoffSpot);
    cursor(s, View::kKitDrumSpots, View::kMasterSpots - 1);
}
// The operators that go to the output are at the bottom, each with what modulates it above.
void algorithmTree(const SynthModuleView& view, int left, int top, int width, int height)
{
    constexpr int kOps = SynthModuleView::kOperators;
    constexpr int kSize = 20;
    // Feedback goes to an operator that is as high as its own, or higher.
    const auto goes = [&](int from, int to) { return from > to && view.routing[to][from] > 0; };
    float column[kOps] = {};
    int row[kOps] = {};
    bool placed[kOps] = {};
    int columns = 0;
    int rows = 1;
    // One that goes to several stands above the middle one.
    int parent[kOps];
    for (int from = 0; from < kOps; from++)
    {
        int targets[kOps];
        int count = 0;
        for (int to = 0; to < from; to++)
        {
            if (goes(from, to))
            {
                targets[count++] = to;
            }
        }
        parent[from] = view.routing[kOps][from] > 0 || count == 0 ? -1 : targets[count / 2];
        row[from] = parent[from] < 0 ? 0 : row[parent[from]] + 1;
        rows = std::max(rows, row[from] + 1);
    }
    const auto place = [&](const auto& self, int op) -> void
    {
        float sum = 0;
        int above = 0;
        for (int from = op + 1; from < kOps; from++)
        {
            if (parent[from] == op)
            {
                self(self, from);
                sum += column[from];
                above++;
            }
        }
        column[op] = above > 0 ? sum / static_cast<float>(above) : static_cast<float>(columns++);
        placed[op] = true;
    };
    for (int op = 0; op < kOps; op++)
    {
        if (parent[op] < 0 && !placed[op])
        {
            place(place, op);
        }
    }
    const int stepX = std::min(width / columns, 52);
    const int stepY = std::min((height - 6) / rows, 34);
    const int firstX = left + (width - stepX * (columns - 1)) / 2;
    const int bottom = top + (height + stepY * rows) / 2 - 3;
    const auto x = [&](int op) { return static_cast<float>(firstX) + column[op] * static_cast<float>(stepX); };
    const auto y = [&](int op) { return static_cast<float>(bottom - row[op] * stepY - stepY / 2); };

    box(firstX - 14, bottom, stepX * (columns - 1) + 28, 1, colors.dim);
    for (int from = 0; from < kOps; from++)
    {
        for (int to = 0; to < kOps; to++)
        {
            if (view.routing[to][from] <= 0)
            {
                continue;
            }
            if (goes(from, to))
            {
                curve(colors.dim, 16);
                point(x(from), y(from));
                point(x(to), y(to));
                endCurve();
                continue;
            }
            const float side = x(to) + kSize / 2 + 5;
            curve(colors.warning, 16);
            point(x(from), y(from) + kSize / 2 + 3);
            point(side, y(from) + kSize / 2 + 3);
            point(side, y(to) - kSize / 2 - 3);
            point(x(to), y(to) - kSize / 2 - 3);
            point(x(to), y(to));
            endCurve();
        }
        if (view.routing[kOps][from] > 0)
        {
            box(static_cast<int>(x(from)), static_cast<int>(y(from)), 1, bottom - static_cast<int>(y(from)), colors.dim);
        }
    }
    for (int op = 0; op < kOps; op++)
    {
        const int boxX = static_cast<int>(x(op)) - kSize / 2;
        const int boxY = static_cast<int>(y(op)) - kSize / 2;
        const uint32_t color = view.routing[kOps][op] > 0 ? colors.wave : colors.accent;
        box(boxX, boxY, kSize, kSize, colors.panel);
        frame(boxX, boxY, kSize, kSize, color);
        const char number[] = { static_cast<char>('1' + op), '\0' };
        text(boxX + kSize / 2, boxY + 2, kRegular14, colors.text, number, 0, OPT_CENTERX);
    }
}

// Any operator can go to any: from left to right, to the ones below each other.
void algorithmGrid(const SynthModuleView& view, int left, int top, int width, int height)
{
    constexpr int kOps = SynthModuleView::kOperators;
    const int cellW = (width - 30) / kOps;
    const int cellH = height / (kOps + 2);
    for (int i = 0; i <= kOps; i++)
    {
        const char number[] = { static_cast<char>('1' + i), '\0' };
        if (i < kOps)
        {
            text(left + 30 + i * cellW + cellW / 2, top - 2, kSmall, colors.dim, number, 0, OPT_CENTERX);
        }
        text(left + 24, top + (i + 1) * cellH - 1, kSmall, colors.dim, i < kOps ? number : "Out", 0, OPT_RIGHTX);
        box(left + 30, top + (i + 1) * cellH, kOps * cellW - 2, cellH - 2, colors.faint);
        for (int from = 0; from < kOps; from++)
        {
            const int x = left + 30 + from * cellW;
            const int y = top + (i + 1) * cellH;
            const float amount = view.routing[i][from];
            // Small amounts already do a lot.
            const int wide = static_cast<int>(std::sqrt(amount) * static_cast<float>(cellW - 2));
            box(x, y, wide, cellH - 2, i == kOps ? colors.wave : i == from ? colors.warning : colors.accent);
        }
    }
}

void algorithm(const Synth& s)
{
    using View = SynthModuleView;
    constexpr int kX = kFilterX + 1;
    constexpr int kWidth = kSendsX - kFilterX - 2;
    constexpr int kHeight = kRowSplit - kTop - 2;
    constexpr int kPlot = kHeight - 26 - kCellHeight;
    const auto& f = s.view.filter;
    panel(kX, kTop, kWidth, kHeight, "Algorithm", f.name);
    (s.view.freeRouting ? algorithmGrid : algorithmTree)(s.view, kX + 8, kTop + 26, kWidth - 16, kPlot);
    cell(spotRect(s, View::kCutoffSpot), "FM", f.cutoff.text);
    cell(spotRect(s, View::kResonanceSpot), "Feedback", f.resonance.text);
    cell(spotRect(s, View::kFilterEnvSpot), "Transp", f.envelope.text);
    cursor(s, View::kTypeSpot, View::kFilterEnvSpot);
}

// An operator's envelope for a key that is held for two seconds, in dB, and its ratio.
void fmOperator(const Synth& s, int o)
{
    using View = SynthModuleView;
    const auto& op = s.view.operators[o];
    const int x = o * kColumn + 1;
    constexpr int kWidth = kColumn - 2;
    const char number[] = { static_cast<char>('1' + o), '\0' };
    const uint32_t color = s.view.routing[View::kOperators][o] > 0 ? colors.wave : colors.accent;
    box(x, kRowSplit, kWidth, kBottom - kRowSplit, colors.panel);
    text(x + 8, kRowSplit + 4, kBold17, color, number);
    text(x + kWidth - 6, kRowSplit + 6, kSmall, colors.text, op.ratio, 0, OPT_RIGHTX);
    cell(panelCell(s.view, View::kOpLevel + o), "Level", s.view.panelValues[View::kOpLevel + o].text);
    cell(panelCell(s.view, View::kOpCoarse + o), "Coarse", s.view.panelValues[View::kOpCoarse + o].text);

    constexpr float kPlotTop = kRowSplit + 30;
    constexpr float kPlotBottom = kBottom - kCellHeight - 8;
    constexpr float kRange = 72; // dB
    const float left = static_cast<float>(x) + 6;
    constexpr float kHeld = 2.0f;
    constexpr float kAll = 2.8f;
    const auto dB = [&](float level) { return level < 1 ? -kRange : -0.75f * (99 - level); };
    const float quieter = op.level < 1 ? -kRange : 0.75f * (op.level - 99);
    const auto to = [&](float time, float level)
    {
        point(left + time / kAll * (kWidth - 12),
              kPlotTop + std::min(-(level + quieter) / kRange, 1.0f) * (kPlotBottom - kPlotTop));
    };
    box(static_cast<int>(left), static_cast<int>(kPlotBottom), kWidth - 12, 1, colors.faint);
    box(static_cast<int>(left + kHeld / kAll * (kWidth - 12)), static_cast<int>(kPlotTop), 1, static_cast<int>(kPlotBottom - kPlotTop), colors.faint);
    curve(color, 24);
    float time = 0;
    float level = dB(op.levels[3]);
    to(0, level);
    for (int stage = 0; stage < 4; stage++)
    {
        const float end = stage == 3 ? kAll : kHeld;
        const float target = dB(op.levels[stage]);
        // Twice as fast for each four steps of the rate, and a lot faster on the way up.
        const float speed = 0.253f * std::exp2(op.rates[stage] * 0.16f) * (target > level ? 7.0f : 1.0f);
        const float next = time + std::fabs(target - level) / speed;
        if (next > end)
        {
            level += (target - level) * (end - time) / (next - time);
            time = end;
        }
        else
        {
            level = target;
            time = next;
        }
        to(time, level);
        if (stage == 2 && time < kHeld)
        {
            time = kHeld;
            to(time, level);
        }
    }
    if (time < kAll)
    {
        to(kAll, level);
    }
    endCurve();
}
}

void filter(const void* view)
{
    const auto& s = *static_cast<const Synth*>(view);
    if (s.view.kit)
    {
        kitDrum(s);
        return;
    }
    if (s.view.own == SynthModuleView::Own::kFm)
    {
        algorithm(s);
        return;
    }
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
            case Type::kGentle: gain = std::sqrt(gentle); break;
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
    } cells[] = { { SynthModuleView::kCutoffSpot, s.view.own == SynthModuleView::Own::kPiano ? "Tone" : "Cutoff", f.cutoff.text },
                  { SynthModuleView::kResonanceSpot, "Resonance", f.resonance.text },
                  { SynthModuleView::kFilterEnvSpot, s.view.own == SynthModuleView::Own::kPiano ? "Vel" : "Env", f.envelope.text } };
    for (const auto& c : cells)
    {
        if (s.view.paramAt(c.spot) >= 0)
        {
            cell(spotRect(s, c.spot), c.name, c.value);
        }
    }
    cursor(s, SynthModuleView::kTypeSpot, SynthModuleView::kFilterEnvSpot);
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
    cursor(s, SynthModuleView::kReverbSpot, SynthModuleView::kLevelSpot);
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

// The bars of all pads, those of a color together: a frame has room for 2048 commands.
void padBars(const Synth& s)
{
    using View = SynthModuleView;
    auto bars = [](uint32_t color, auto&& each)
    {
        API_COLOR(color);
        API_LINE_WIDTH(16);
        API_BEGIN(RECTS);
        for (int d = 0; d < View::kKitDrums; d++)
        {
            each(d);
        }
    };
    auto bar = [](int d, int param, int y, int h)
    {
        if (h > 0)
        {
            const int x = padBarMiddle(d, param) - 6;
            API_VERTEX2F(x, y);
            API_VERTEX2F(x + 11, y + h - 1);
        }
    };
    auto fill = [&](int d, int param, float value)
    {
        const int h = static_cast<int>(std::lround(std::clamp(value, 0.0f, 1.0f) * kPadBarsHeight));
        bar(d, param, kPadBars + kPadBarsHeight - h, h);
    };
    bars(colors.faint,
         [&](int d)
         {
             for (const int param : { View::kTune, View::kDrumDecay, View::kDrumLevel })
             {
                 bar(d, param, kPadBars, kPadBarsHeight);
             }
         });
    bars(colors.wave,
         [&](int d)
         {
             // The tuning goes up or down from the middle.
             const auto& pad = s.view.pads[d];
             const int offset = static_cast<int>(std::lround((pad.tune - 0.5f) * (kPadBarsHeight - 2)));
             bar(d, View::kTune, kPadBars + kPadBarsHeight / 2 - std::max(offset, 0) - 1, std::abs(offset) + 2);
             fill(d, View::kDrumDecay, pad.decay);
         });
    bars(colors.text, [&](int d) { fill(d, View::kDrumLevel, s.view.pads[d].level); });
}

void pads(const Synth& s)
{
    using View = SynthModuleView;
    const int playing = !s.noteOn ? -1 : View::drumOf(s.note) >= 0 ? View::drumOf(s.note) : View::kPitchedDrum;
    for (int d = 0; d < View::kKitDrums; d++)
    {
        const auto& pad = s.view.pads[d];
        const Rect at = padRect(d);
        const bool chosen = d == s.view.kitDrum;
        const int middle = at.x + at.w / 2;
        box(at.x, at.y, at.w, at.h, colors.panel);
        if (d == playing || chosen)
        {
            box(at.x, at.y, at.w, 3, d == playing ? colors.wave : colors.dim);
        }
        const char number[] = { static_cast<char>('1' + d), '\0' };
        text(middle, at.y + 4, kSmall, colors.dim, number, 0, OPT_CENTERX);
        wrapped(middle, at.y + 18, at.w - 2, 2, kSmall, chosen ? colors.text : colors.dim, pad.sound, 15);

        const int spot = s.spot - View::kPadSpots;
        if (spot >= 0 && spot / View::kPadParams == d && spot % View::kPadParams != View::kSound)
        {
            text(middle, kBottom - 16, kSmall, colors.text, s.view.padText, at.w, OPT_CENTERX);
            continue;
        }
        static constexpr const char* kNames[] = { "T", "D", "L" };
        for (int i = 0; i < 3; i++)
        {
            text(padBarMiddle(d, View::kTune + i), kBottom - 16, kSmall, colors.dim, kNames[i], 0, OPT_CENTERX);
        }
    }
    padBars(s);
}

void kitMasters(const Synth& s)
{
    using View = SynthModuleView;
    constexpr int kHeight = kBottom - kRowSplit;
    panel(kLfoX + 1, kRowSplit, 800 - kLfoX - 2, kHeight, "Kit");
    static constexpr const char* kNames[] = { "Decay", "Sqsh", "Drive", "Sat", "Vol" };
    for (int i = 0; i < View::kMasters; i++)
    {
        const auto& value = s.view.masters[i];
        if (value.param < 0)
        {
            continue;
        }
        const int middle = masterMiddle(i);
        text(middle, kRowSplit + 26, kSmall, colors.dim, kNames[i], 38, OPT_CENTERX);
        levelBar(middle - 8, kRowSplit + 44, 16, kHeight - 64, value.position, 0, colors.text);
        // "50 %" is short enough, "100 %" isn't.
        char number[8];
        snprintf(number, sizeof(number), "%s", value.text);
        if (char* space = strchr(number, ' '); space != nullptr)
        {
            *space = '\0';
        }
        text(middle, kBottom - 16, kSmall, colors.text, number, 38, OPT_CENTERX);
    }
    cursor(s, View::kMasterSpots, View::kSpots - 1);
}

void envelope(const SynthModuleView::Envelope& e, int x, int width)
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

// ---- a 303 and the piano

constexpr float kOwnTop = kRowSplit + 34;
constexpr float kOwnBottom = kBottom - kCellHeight - 8;

void ownPanel(const Synth& s, int p, const char* const (&names)[4])
{
    const auto& at = ownPanels(s.view)[p];
    panel(p * 200 + 1, kRowSplit, 198, kBottom - kRowSplit, at.title);
    for (int i = 0; i < at.count; i++)
    {
        if (s.view.panelValues[at.first + i].param < 0)
        {
            continue;
        }
        cell(panelCell(s.view, at.first + i), names[i], s.view.panelValues[at.first + i].text);
    }
}

// How far the filter opens in the first second of a note, and of one with an accent, which is
// higher and falls in 0.2 s at most.
void acidSweep(const Synth& s)
{
    using View = SynthModuleView;
    const auto& v = s.view.panelNumbers;
    ownPanel(s, 0, { "Attack", "Decay" });
    text(191, kRowSplit + 6, kSmall, colors.accent, "accent", 0, OPT_RIGHTX);
    const float amount = s.view.filter.envelope.position;
    const float heights[] = { amount + v[View::kAccent], amount };
    const float decays[] = { std::min(v[View::kDecay], 0.2f), v[View::kDecay] };
    box(9, static_cast<int>(kOwnBottom), 182, 1, colors.faint);
    for (int line = 0; line < 2; line++)
    {
        const float height = std::min(heights[line], 1.5f) / 1.5f * (kOwnBottom - kOwnTop);
        curve(line == 0 ? colors.accent : colors.wave, 24);
        point(9, kOwnBottom);
        const float rise = std::max(v[View::kAttack], 0.0f);
        point(9 + rise * 182, kOwnBottom - height);
        constexpr int kSteps = 24;
        for (int i = 1; i <= kSteps; i++)
        {
            // Closer together at the start, where it bends most.
            const float t = static_cast<float>(i * i) / (kSteps * kSteps);
            const float time = rise + t * (1 - rise);
            const float level = std::exp(-3.0f * (time - rise) / std::max(decays[line], 0.01f));
            point(9 + time * 182, kOwnBottom - height * level);
        }
        endCurve();
    }
}

// Left: a plain note and three accents in a row. Right: the pitch in a slide of 0.4 seconds.
void acidSteps(const Synth& s)
{
    using View = SynthModuleView;
    const auto& v = s.view.panelNumbers;
    ownPanel(s, 1, { "Accent", "Build", "From", "Slide" });
    constexpr float kHeight = kOwnBottom - kOwnTop;
    for (int i = 0; i < 4; i++)
    {
        // The charge after i - 1 accents before it, as sixteenths.
        const float charge = i < 2 ? 0.0f : i == 2 ? 0.55f : 0.75f;
        const float accent = i == 0 ? 0 : v[View::kAccent] * (1 + v[View::kAccentBuild] * charge);
        const int height = static_cast<int>(kHeight * (0.36f + 0.36f * accent));
        box(209 + i * 21, static_cast<int>(kOwnBottom) - height, 16, height, i == 0 ? colors.wave : colors.accent);
    }
    constexpr float kLeft = 304;
    constexpr float kWidth = 88;
    const float low = kOwnBottom - 12;
    const float high = kOwnTop + 12;
    box(300, static_cast<int>(kOwnTop), 1, static_cast<int>(kHeight), colors.faint);
    curve(colors.wave, 24);
    point(kLeft, low);
    point(kLeft + 16, low);
    constexpr int kSteps = 16;
    for (int i = 1; i <= kSteps; i++)
    {
        const float t = static_cast<float>(i * i) / (kSteps * kSteps);
        const float glide = std::exp(-3.0f * t * 0.4f / std::max(v[View::kSlideTime], 0.001f));
        point(kLeft + 16 + t * (kWidth - 16), high + (low - high) * glide);
    }
    endCurve();
}

// What the drive makes of a sine.
void acidDrive(const Synth& s)
{
    using View = SynthModuleView;
    const auto& v = s.view.panelNumbers;
    ownPanel(s, 2, { "Drive", "Asym", "Diode", "Limit" });
    constexpr float kMiddle = (kOwnTop + kOwnBottom) / 2;
    constexpr float kSwing = (kOwnBottom - kOwnTop) / 2 - 2;
    const float bias = v[View::kAsymmetry];
    const float rest = std::tanh(bias);
    box(409, static_cast<int>(kMiddle), 182, 1, colors.faint);
    curve(colors.wave, 24);
    constexpr int kSteps = 48;
    for (int i = 0; i <= kSteps; i++)
    {
        const float t = static_cast<float>(i) / kSteps;
        const float x = std::sin(t * 4 * 3.14159265f);
        const float y = std::clamp(
          (std::tanh(v[View::kDrive] * x + bias) - rest) / (1 - rest * rest), -1.0f, 1.0f);
        point(409 + t * 182, kMiddle - y * kSwing);
    }
    endCurve();
}

// Which of the eight, and how far it wanders.
void acidUnit(const Synth& s)
{
    using View = SynthModuleView;
    const auto& v = s.view.panelNumbers;
    ownPanel(s, 3, { "Unit", "Quirk", "Drift", "Gate" });
    const int unit = static_cast<int>(std::lround(v[View::kUnit]));
    for (int i = 0; i < 8; i++)
    {
        const int x = 609 + i * 23;
        box(x, static_cast<int>(kOwnTop), 20, 20, i == unit ? colors.wave : colors.faint);
        const char number[] = { static_cast<char>('1' + i), '\0' };
        text(x + 10, static_cast<int>(kOwnTop) + 11, kSmall, i == unit ? colors.panel : colors.dim, number, 0, OPT_CENTERX | OPT_CENTERY);
    }
    constexpr float kMiddle = (kOwnTop + 26 + kOwnBottom) / 2;
    constexpr float kSwing = (kOwnBottom - kOwnTop - 26) / 2 - 2;
    box(609, static_cast<int>(kMiddle), 182, 1, colors.faint);
    curve(colors.text);
    constexpr int kSteps = 40;
    for (int i = 0; i <= kSteps; i++)
    {
        const float t = static_cast<float>(i) / kSteps;
        const float wander = 0.7f * std::sin(t * 9 + 1) + 0.3f * std::sin(t * 23 + 2);
        point(609 + t * 182, kMiddle - wander * v[View::kDrift] * kSwing);
    }
    endCurve();
}

// How loud a low, a middle and a high key are for four seconds. They are let go after two.
void pianoStrings(const Synth& s)
{
    using View = SynthModuleView;
    const auto& v = s.view.panelNumbers;
    ownPanel(s, 0, { "Decay", "Release", "Pedal" });
    constexpr float kHeight = kOwnBottom - kOwnTop;
    box(100, static_cast<int>(kOwnTop), 1, static_cast<int>(kHeight), colors.faint);
    box(9, static_cast<int>(kOwnBottom), 182, 1, colors.faint);
    const float decay = v[View::kStringDecay];
    const float length = decay < 0.5f ? 0.25f + 1.5f * decay : 2.0f * decay;
    constexpr int kKeys[] = { 84, 60, 36 };
    const uint32_t lines[] = { colors.dim, colors.wave, colors.text };
    for (int k = 0; k < 3; k++)
    {
        // In dB, so these are straight: 60 of them, at 8.7 for each time constant.
        const float key = static_cast<float>(std::max(kKeys[k], 44));
        const float held = 8.7f * std::exp(-0.6f + 0.033f * key - length);
        const float after = v[View::kPedal] > 0.5f
                              ? held
                              : 8.7f * std::exp(2.0f + 0.017f * key - 2.0f * v[View::kStringRelease]);
        const auto to = [&](float time, float db)
        { point(9 + time / 4 * 182, kOwnTop + std::min(db, 60.0f) / 60 * kHeight); };
        curve(lines[k], 24);
        to(0, 0);
        to(std::min(2.0f, 60 / held), held * 2);
        if (held * 2 < 60)
        {
            to(std::min(4.0f, 2 + (60 - held * 2) / after), held * 2 + after * 2);
        }
        endCurve();
    }
}

// For soft to hard, left to right: how loud, and as a line, how bright a sample.
void pianoHammer(const Synth& s)
{
    using View = SynthModuleView;
    const auto& v = s.view.panelNumbers;
    ownPanel(s, 1, { "Hard", "Vel", "Dynam" });
    constexpr float kHeight = kOwnBottom - kOwnTop;
    constexpr int kBars = 8;
    const float dynamics = v[View::kDynamics];
    const float power = 1.0f + 2.0f * dynamics - std::max(0.75f - 3.0f * dynamics, 0.0f);
    float bright[kBars];
    for (int i = 0; i < kBars; i++)
    {
        const float velocity = static_cast<float>(i + 1) * 127 / kBars;
        const float loud = std::pow(velocity / 127, power);
        const int height = std::max(static_cast<int>(loud * kHeight), 1);
        box(209 + i * 23, static_cast<int>(kOwnBottom) - height, 20, height, colors.wave);
        // In semitones, whole ones: -6 to 16.
        bright[i] = std::trunc(12 * v[View::kHardness] - 6) +
                    std::trunc(0.12f * v[View::kHardnessVelocity] * std::max(velocity - 40, 0.0f));
    }
    curve(colors.accent, 24);
    for (int i = 0; i < kBars; i++)
    {
        const float y = kOwnBottom - 2 - (bright[i] + 6) / 22 * (kHeight - 4);
        point(209 + i * 23, y);
        point(229 + i * 23, y);
    }
    endCurve();
}

// How loud the keys, from low to high, are on the left and on the right.
void pianoStereo(const Synth& s)
{
    const float width = s.view.panelNumbers[SynthModuleView::kWidth];
    ownPanel(s, 2, { "Width" });
    constexpr float kMiddle = (kOwnTop + kOwnBottom) / 2;
    constexpr float kSwing = (kOwnBottom - kOwnTop) / 2 - 2;
    text(591, kRowSplit + 6, kSmall, colors.accent, "right", 0, OPT_RIGHTX);
    text(548, kRowSplit + 6, kSmall, colors.wave, "left", 0, OPT_RIGHTX);
    const float comb = 0.6f * width * width;
    for (int side = 0; side < 2; side++)
    {
        const float sign = side == 0 ? -1.0f : 1.0f;
        curve(side == 0 ? colors.wave : colors.accent, 24);
        constexpr int kSteps = 48;
        for (int i = 0; i <= kSteps; i++)
        {
            const float t = static_cast<float>(i) / kSteps;
            // Keys 12 to 108; the comb filter takes from one side what it gives to the other.
            const float pan = std::min(0.04f * width, 0.03f) * (t - 0.5f) * 96;
            const float swing = pan * 0.6f + comb * 0.4f * std::sin(t * 40);
            point(409 + t * 182, kMiddle - std::clamp(sign * swing, -1.0f, 1.0f) * kSwing);
        }
        endCurve();
    }
}

// How far each key is off, up to half a semitone.
void pianoTuning(const Synth& s)
{
    using View = SynthModuleView;
    const auto& v = s.view.panelNumbers;
    ownPanel(s, 3, { "Fine", "Random", "Stretch" });
    constexpr float kMiddle = (kOwnTop + kOwnBottom) / 2;
    constexpr float kSwing = (kOwnBottom - kOwnTop) / 2 - 2;
    box(609, static_cast<int>(kMiddle), 182, 1, colors.faint);
    curve(colors.wave, 24);
    for (int key = 21; key <= 108; key++)
    {
        const int away = (key - 60) * (key - 60);
        const float random = v[View::kRandomTune];
        float cents = v[View::kFine] + 0.077f * random * random * (static_cast<float>(away % 13) - 6.5f);
        if (key > 60)
        {
            cents += 0.000434f * (v[View::kStretch] - 0.5f) * static_cast<float>(away);
        }
        point(609 + static_cast<float>(key - 21) / 87 * 182, kMiddle - std::clamp(2 * cents, -1.0f, 1.0f) * kSwing);
    }
    endCurve();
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
    text(kX + 56, y + 6, kSmall, colors.dim, l.shape);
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

void fmLfo(const Synth& s)
{
    using View = SynthModuleView;
    const Rect at = lfoPanel(s, 0);
    box(at.x, at.y + at.h - 4, at.w, kBottom - at.y - at.h + 4, colors.panel);
    lfo(s.view.lfos[0], at.y, at.h);
    static constexpr const char* kNames[] = { "Pitch", "Amp", "Delay" };
    for (int i = 0; i < 3; i++)
    {
        cell(panelCell(s.view, View::kLfoPitch + i), kNames[i], s.view.panelValues[View::kLfoPitch + i].text);
    }
}
}

void envelopes(const void* view)
{
    const auto& s = *static_cast<const Synth*>(view);
    if (s.view.kit)
    {
        pads(s);
        cursor(s, SynthModuleView::kPadSpots, SynthModuleView::kKitDrumSpots - 1);
        return;
    }
    using Own = SynthModuleView::Own;
    if (s.view.own != Own::kNone)
    {
        if (s.view.own == Own::kFm)
        {
            for (int o = 0; o < SynthModuleView::kOperators; o++)
            {
                fmOperator(s, o);
            }
        }
        else if (s.view.own == Own::kPiano)
        {
            pianoStrings(s);
            pianoHammer(s);
            pianoStereo(s);
        }
        else
        {
            acidSweep(s);
            acidSteps(s);
            acidDrive(s);
        }
        cursor(s, SynthModuleView::kPanelSpots, s.view.lastPanel() - 1);
        return;
    }
    if (s.view.drumCount > 0)
    {
        drums(s);
        cursor(s, SynthModuleView::kDrumSpots, SynthModuleView::kPanelSpots - 1);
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
    cursor(s, SynthModuleView::kEnvelopeSpots, SynthModuleView::kLfoSpots - 1);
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
    if (s.view.kit)
    {
        kitMasters(s);
        return;
    }
    if (s.view.own == SynthModuleView::Own::kFm)
    {
        fmLfo(s);
        cursor(s, SynthModuleView::kLfoSpots, SynthModuleView::kDrumSpots - 1);
        cursor(s, s.view.lastPanel(), SynthModuleView::kPadSpots - 1);
        return;
    }
    if (s.view.own != SynthModuleView::Own::kNone)
    {
        s.view.own == SynthModuleView::Own::kPiano ? pianoTuning(s) : acidUnit(s);
        cursor(s, s.view.lastPanel(), SynthModuleView::kPadSpots - 1);
        return;
    }
    if (s.view.drumCount > 0)
    {
        panel(kX, kRowSplit, kWidth, kHeight, "L  level");
        text(kX + 8, kRowSplit + 25, kRegular14, colors.dim, "R  reverb send");
        text(kX + 8, kRowSplit + 45, kRegular14, colors.dim, "D  delay send");
        return;
    }
    for (int l = 0; l < SynthModuleView::kLfos; l++)
    {
        const Rect at = lfoPanel(s, l);
        if (at.w > 0)
        {
            lfo(s.view.lfos[l], at.y, at.h);
        }
    }
    cursor(s, SynthModuleView::kLfoSpots, SynthModuleView::kDrumSpots - 1);
}

// ---------------------------------------------------------------- the cursor

Rect spotRect(const Synth& s, int spot)
{
    using View = SynthModuleView;
    constexpr int kUpperHeight = kRowSplit - kTop - 2;
    constexpr int kUpperBottom = kTop + kUpperHeight;
    const auto& view = s.view;
    if (spot >= View::kReverbSpot && spot <= View::kLevelSpot)
    {
        constexpr int kEach = (800 - kSendsX - 2) / 3;
        const int middle = kSendsX + 1 + (spot - View::kReverbSpot) * kEach + kEach / 2 - 3;
        return { middle - 21, kTop + 1, 42, kUpperHeight - 2 };
    }
    if (view.paramAt(spot) < 0)
    {
        return {};
    }
    if (spot >= View::kMasterSpots)
    {
        return s.showEngines ? Rect{}
                             : Rect{ masterMiddle(spot - View::kMasterSpots) - 19, kRowSplit + 23, 38, kBottom - kRowSplit - 24 };
    }
    if (view.kit && (spot == View::kCutoffSpot || spot >= View::kKitDrumSpots))
    {
        const int i = spot == View::kCutoffSpot ? 0 : spot - View::kKitDrumSpots + 1;
        return cellRect(kFilterX + 1, kSendsX - kFilterX - 2, kUpperBottom, 4, i);
    }
    if (spot >= View::kPadSpots)
    {
        const int drum = (spot - View::kPadSpots) / View::kPadParams;
        const int param = (spot - View::kPadSpots) % View::kPadParams;
        const Rect pad = padRect(drum);
        return param == View::kSound
                 ? Rect{ pad.x, pad.y, pad.w, kPadBars - kRowSplit - 3 }
                 : Rect{ padBarMiddle(drum, param) - 9, kPadBars - 2, 18, kPadBarsHeight + 4 };
    }
    if (spot >= View::kPanelSpots)
    {
        const int param = spot - View::kPanelSpots;
        return s.showEngines && spot >= view.lastPanel() ? Rect{} : panelCell(view, param);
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
                 ? view.own == View::Own::kFm ? Rect{ kX + 184, kTop + 2, kWidth - 187, 22 }
                                              : Rect{ kX + 62, kTop + 2, kWidth - 65, 22 }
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
    if (s.showEngines || all.w == 0)
    {
        return {};
    }
    return (spot - View::kLfoSpots) % 2 == 1
             ? Rect{ all.x + all.w - 78, all.y + 2, 76, 22 }
             : Rect{ all.x + 2, all.y + 25, all.w - 4, all.h - 27 };
}

Rect buttonRect(int button)
{
    return { button * kColumn + 1, kButtonsY, kColumn - 3, kButtonsHeight };
}

int nextSpot(const Synth& s, const Rect& from, int x, int y)
{
    auto middleX = [](const Rect& r) { return r.x + r.w / 2; };
    auto middleY = [](const Rect& r) { return r.y + r.h / 2; };
    auto row = [&](const Rect& r) { return middleY(r) < kRowSplit ? 0 : r.y < kButtonsY ? 1 : 2; };
    // How far apart two stretches are; 0 when they overlap.
    auto gap = [](int a, int aSize, int b, int bSize)
    { return std::max({ 0, b - (a + aSize), a - (b + bSize) }); };

    int best = SynthModuleView::kNoSpot;
    int bestFar = 0;
    for (int spot = 0; spot < SynthModuleView::kSpots; spot++)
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
