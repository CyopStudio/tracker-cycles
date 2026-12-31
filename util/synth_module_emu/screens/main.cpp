// Draws the synth module's screens on a computer, as the Mini's display chip would, from what test
// 6 of the emulator found (screen1.bin...). See run.sh.
#include "../screen_dump.h"
#include "CompressionRLE.h"
#include "DisplayList.h"
#include "FT812.h"
#include "RobotoMono-Bold_17_L4.h"
#include "RobotoMono-Light_14_L4.h"
#include "RobotoMono-Light_17_L4.h"
#include "RobotoMono-Regular_12_L4.h"
#include "RobotoMono-Regular_14_L4.h"
#include "displayStructs.h"
#include "synthModuleDraw.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

strFont fonts[5];

namespace
{
constexpr int kWidth = 800;
constexpr int kHeight = 480;
std::vector<uint8_t> glyphData[5];

template<size_t N>
void loadFont(int i, const CompressedData (&data)[N])
{
    glyphData[i].resize(64 * 1024);
    decompress(data, N, glyphData[i].data());
    const uint8_t* d = glyphData[i].data();
    memcpy(fonts[i].data, d, sizeof(fonts[i].data));
    fonts[i].linestride = d[132];
    fonts[i].width = d[136];
    fonts[i].height = d[140];
    fonts[i].handle = static_cast<int16_t>(i + 1);
}

struct Canvas
{
    std::vector<uint8_t> pixels = std::vector<uint8_t>(kWidth * kHeight * 3);

    void blend(int x, int y, uint32_t color, float alpha)
    {
        if (x < 0 || y < 0 || x >= kWidth || y >= kHeight || alpha <= 0)
        {
            return;
        }
        uint8_t* p = &pixels[(y * kWidth + x) * 3];
        for (int c = 0; c < 3; c++)
        {
            const float to = static_cast<float>((color >> (16 - 8 * c)) & 255);
            p[c] = static_cast<uint8_t>(std::lround(p[c] + (to - p[c]) * std::min(alpha, 1.0f)));
        }
    }
    void line(float x0, float y0, float x1, float y1, float radius, uint32_t color)
    {
        const float dx = x1 - x0;
        const float dy = y1 - y0;
        const float square = dx * dx + dy * dy;
        for (int y = static_cast<int>(std::min(y0, y1) - radius - 1); y <= std::max(y0, y1) + radius + 1; y++)
        {
            for (int x = static_cast<int>(std::min(x0, x1) - radius - 1); x <= std::max(x0, x1) + radius + 1; x++)
            {
                const float t =
                  square > 0 ? std::clamp(((x - x0) * dx + (y - y0) * dy) / square, 0.0f, 1.0f) : 0;
                const float far = std::hypot(x - x0 - t * dx, y - y0 - t * dy);
                blend(x, y, color, radius - far + 0.5f);
            }
        }
    }
    void glyph(int x, int y, int handle, int cell, uint32_t color)
    {
        const strFont& font = fonts[handle - 1];
        int firstCell = 0;
        while (font.data[firstCell] == 0)
        {
            firstCell++;
        }
        const uint8_t* data =
          glyphData[handle - 1].data() + 148 + (cell - firstCell) * font.linestride * font.height;
        for (int row = 0; row < font.height; row++)
        {
            for (int column = 0; column < font.width; column++)
            {
                const uint8_t two = data[row * font.linestride + column / 2];
                blend(x + column, y + row, color, static_cast<float>(column % 2 ? two & 15 : two >> 4) / 15);
            }
        }
    }

    void run(const uint32_t* words, uint32_t count)
    {
        struct Context
        {
            uint32_t color = 0xFFFFFF;
            float radius = 1;
            int fraction = 0; // as display.cpp starts a frame
            int handle = 0;
            int cell = 0;
        } now;
        std::vector<Context> saved;
        uint32_t primitive = 0;
        bool started = false;
        float lastX = 0;
        float lastY = 0;
        for (uint32_t i = 0; i < count; i++)
        {
            const uint32_t w = words[i];
            if (w >> 30 == 2)
            {
                glyph((w >> 21) & 511, (w >> 12) & 511, (w >> 7) & 31, w & 127, now.color);
                continue;
            }
            if (w >> 30 == 1)
            {
                auto coordinate = [&](uint32_t v)
                { return static_cast<float>(static_cast<int16_t>(v << 1) >> 1) / static_cast<float>(1 << now.fraction); };
                const float x = coordinate(w >> 15 & 0x7FFF);
                const float y = coordinate(w & 0x7FFF);
                if (primitive == 1)
                {
                    glyph(static_cast<int>(x), static_cast<int>(y), now.handle, now.cell, now.color);
                }
                else if (primitive == LINE_STRIP && started)
                {
                    line(lastX, lastY, x, y, now.radius, now.color);
                }
                else if (primitive == RECTS && started)
                {
                    for (int py = static_cast<int>(lastY); py <= y; py++)
                    {
                        for (int px = static_cast<int>(lastX); px <= x; px++)
                        {
                            blend(px, py, now.color, 1);
                        }
                    }
                    started = false;
                    continue;
                }
                lastX = x;
                lastY = y;
                started = true;
                continue;
            }
            switch (w >> 24)
            {
                case 0x04: now.color = w & 0xFFFFFF; break;
                case 0x05: now.handle = w & 31; break;
                case 0x06: now.cell = w & 127; break;
                case 0x0E: now.radius = static_cast<float>(w & 0xFFF) / 16; break;
                case 0x1F:
                    primitive = w & 15;
                    started = false;
                    break;
                case 0x22: saved.push_back(now); break;
                case 0x23:
                    now = saved.back();
                    saved.pop_back();
                    break;
                case 0x27: now.fraction = w & 7; break;
                default: fprintf(stderr, "word %08x?\n", static_cast<unsigned>(w));
            }
        }
        if (!saved.empty())
        {
            fprintf(stderr, "context not restored\n");
        }
    }
    void save(const std::string& name) const
    {
        FILE* f = fopen(name.c_str(), "wb");
        fprintf(f, "P6 %d %d 255\n", kWidth, kHeight);
        fwrite(pixels.data(), 1, pixels.size(), f);
        fclose(f);
    }
};

struct Screen
{
    Canvas canvas;
    std::string name;
    uint32_t total = 0;
    uint32_t largest = 0;

    void draw(void (*function)(const void*), const void* view)
    {
        static uint32_t words[2048];
        displayList::capture(words, 2048);
        API_SAVE_CONTEXT();
        function(view);
        API_RESTORE_CONTEXT();
        const uint32_t count = displayList::finish();
        if (count == 0)
        {
            fprintf(stderr, "%s: too much in one control\n", name.c_str());
        }
        canvas.run(words, count);
        total += count;
        largest = std::max(largest, count);
    }
    // As titleBar.cpp: the title is cut off after 270 pixels.
    void title(const char* text)
    {
        static const char* now;
        now = text;
        draw(
          [](const void*)
          {
              const int length = getMaxTextLengthThatFitSpecificWidth(&fonts[3], now, 270);
              API_CMD_TEXT(9, 13, fonts[3].handle, OPT_CENTERY, now, length);
              API_CMD_TEXT(762, 13, fonts[3].handle, OPT_RIGHTX | OPT_CENTERY, "11 voices  CPU 54%  late 0", 0);
          },
          nullptr);
    }
    ~Screen()
    {
        canvas.save(name + ".ppm");
        printf("%-10s %4u words, the largest control %u\n", name.c_str(), total, largest);
    }
};

void set(synthModuleDraw::Buttons& row, int i, const char* name, const char* value = "", bool selected = false)
{
    auto& b = row.buttons[i];
    b.name = name;
    snprintf(b.value, sizeof(b.value), "%s", value);
    b.selected = selected;
}

// The arrow keys must lead from the buttons to every spot, and back down.
bool checkCursor(const synthModuleDraw::Synth& synth, const char* engine)
{
    using namespace synthModuleDraw;
    using View = SynthModuleView;
    bool seen[View::kSpots] = {};
    std::vector<int> todo;
    auto go = [&](int spot)
    {
        if (spot >= 0 && !seen[spot])
        {
            seen[spot] = true;
            todo.push_back(spot);
        }
    };
    for (int b = 0; b < 8; b++)
    {
        go(nextSpot(synth, buttonRect(b), 0, 1));
    }
    bool good = true;
    while (!todo.empty())
    {
        const int spot = todo.back();
        todo.pop_back();
        for (const auto& [x, y] : { std::pair{ -1, 0 }, { 1, 0 }, { 0, 1 }, { 0, -1 } })
        {
            go(nextSpot(synth, spotRect(synth, spot), x, y));
        }
        int down = spot;
        for (int steps = 0; steps < View::kSpots && down >= 0; steps++)
        {
            down = nextSpot(synth, spotRect(synth, down), 0, -1);
        }
        good = good && down < 0;
    }
    int count = 0;
    for (int spot = 0; spot < View::kSpots; spot++)
    {
        const bool there = spotRect(synth, spot).w > 0;
        count += there ? 1 : 0;
        if (there != seen[spot])
        {
            fprintf(stderr, "%s: the cursor doesn't get to spot %d\n", engine, spot);
            good = false;
        }
    }
    printf("%s: %d spots\n", engine, count);
    return good;
}
}

// The calls that synthModuleDraw.cpp makes, as in FT812.cpp, without the chip.
void API_COLOR(uint32_t rgb) { displayList::put((4UL << 24) | (rgb & 0x00FFFFFF)); }
void API_VERTEX2F(int16_t x, int16_t y) { displayList::put(VERTEX2F(x, y)); }
void API_LINE_WIDTH(uint16_t width) { displayList::put(LINE_WIDTH(width)); }
void API_BEGIN(uint8_t prim) { displayList::put(BEGIN(prim)); }
void API_VERTEX_FORMAT(uint8_t frac) { displayList::put(VERTEX_FORMAT(frac)); }
void API_SAVE_CONTEXT() { displayList::put(0x22000000); }
void API_RESTORE_CONTEXT() { displayList::put(0x23000000); }
void API_CMD_TEXT(int16_t x, int16_t y, int16_t font, uint16_t options, const char* string, uint32_t length)
{
    displayList::text(x, y, font, options, string, length);
}
uint16_t getMaxTextLengthThatFitSpecificWidth(const strFont* font, const char* text, uint16_t limit)
{
    int width = 0;
    uint16_t length = 0;
    for (; *text != '\0'; text++)
    {
        width += font->data[static_cast<uint8_t>(*text)];
        length += width <= limit ? 1 : 0;
    }
    return length;
}

int main(int count, char** arguments)
{
    const std::string from = count > 1 ? arguments[1] : ".";
    const std::string to = count > 2 ? arguments[2] : ".";
    loadFont(0, Roboto_Mono_Light_14_L4_compressed);
    loadFont(1, Roboto_Mono_Light_17_L4_compressed);
    loadFont(2, Roboto_Mono_Regular_14_L4_compressed);
    loadFont(3, Roboto_Mono_Bold_17_L4_compressed);
    loadFont(4, Roboto_Mono_Regular_12_L4_compressed);
    displayList::setFontMetrics([](uint8_t handle) -> const uint8_t* { return fonts[handle - 1].data; });
    synthModuleDraw::setTheme(themeDefault);

    constexpr int kPictures = 13;
    static ScreenDump dumps[kPictures];
    for (int s = 0; s < kPictures; s++)
    {
        FILE* f = fopen((from + "/screen" + std::to_string(s + 1) + ".bin").c_str(), "rb");
        if (f == nullptr && s == 10)
        {
            continue; // DRMS, only with EXTRA
        }
        if (f == nullptr || fread(&dumps[s], sizeof(ScreenDump), 1, f) != 1)
        {
            fprintf(stderr, "no screen%d.bin: run ../run.sh with TESTS=6 first\n", s + 1);
            return 1;
        }
        fclose(f);
    }

    for (const bool sends : { false, true })
    {
        Screen screen;
        screen.name = to + (sends ? "/reverb" : "/mixer");
        screen.title("Synth module");
        for (int s = 0; s < 8; s++)
        {
            synthModuleDraw::Strip strip;
            strip.index = s;
            strip.selected = s == 2;
            strip.playable = true;
            strcpy(strip.engine, dumps[s].engine);
            strcpy(strip.patch, dumps[s].patch);
            strip.edited = s == 3;
            strip.muted = sends && s == 4;
            strip.audible = !strip.muted;
            strip.level = dumps[s].level - 5 * (s * 3 % 8);
            strip.meter = s % 3 == 2 ? 0 : dumps[s].meter;
            strip.note = 36 + 7 * s;
            strip.noteOn = s % 3 == 0;
            strip.bar = sends ? synthModuleDraw::Bar::kReverb : synthModuleDraw::Bar::kLevel;
            strip.reverb = s % 2 == 1 ? 60 - 6 * s : 0;
            strip.delay = s == 1 ? 25 : 0;
            screen.draw(synthModuleDraw::strip, &strip);
        }
        synthModuleDraw::Buttons row;
        for (int i = 0; i < 8; i++)
        {
            set(row,
                i,
                sends ? "Reverb" : "Channel",
                std::to_string(!sends ? i + 1 : i % 2 == 1 ? 60 - 6 * i : 0).c_str(),
                i == 2);
        }
        screen.draw(synthModuleDraw::buttons, &row);
    }
    bool good = true;
    for (int s = 0; s < kPictures; s++)
    {
        if (dumps[s].engine[0] == '\0')
        {
            continue;
        }
        Screen screen;
        screen.name = to + "/synth" + std::to_string(s + 1);
        static char title[80];
        snprintf(title, sizeof(title), "%d  %s  %s", s + 1, dumps[s].engine, dumps[s].patch);
        screen.title(title);
        static synthModuleDraw::Synth synth;
        synth = {};
        synth.view = dumps[s].view;
        synth.wave = dumps[s].wave;
        synth.hasWave = true;
        synth.note = 60;
        synth.noteOn = true;
        synth.reverb = 40;
        synth.delay = 25;
        synth.level = dumps[s].level;
        synth.meter = dumps[s].meter;
        synth.showEngines = s == 7;
        synth.engineCount = 8;
        synth.engine = 7;
        for (int e = 0; e < 8; e++)
        {
            strcpy(synth.engines[e], dumps[e].engine);
        }
        // Somewhere else on each.
        using View = SynthModuleView;
        static constexpr int kSpots[] = { View::kWaveSpots,        View::kCutoffSpot,
                                          View::kTypeSpot,         View::kEnvelopeSpots + 4,
                                          View::kDrumSpots + 7,    View::kLfoSpots,
                                          View::kLfoSpots + 3,     View::kNoSpot,
                                          View::kPanelSpots + View::kSlideTime,
                                          View::kPanelSpots + View::kHardness,
                                          View::kPadSpots + View::kPadParams + View::kTune,
                                          View::kPanelSpots + View::kOpLevel + 2,
                                          View::kCutoffSpot };
        good = checkCursor(synth, dumps[s].engine) && good;
        synth.spot = kSpots[s];
        using namespace synthModuleDraw;
        for (auto* draw : { wave, filter, sends, envelopes, lfos })
        {
            screen.draw(draw, &synth);
        }
        Buttons row;
        const bool fm = dumps[s].view.own == View::Own::kFm;
        set(row, 0, fm ? "FM" : "Cutoff", dumps[s].view.filter.cutoff.text);
        set(row, 1, fm ? "Feedback" : "Resonance", dumps[s].view.filter.resonance.text);
        set(row, 2, "Reverb", "40");
        set(row, 3, "Delay", "25");
        set(row, 4, "Level", "60");
        set(row, 5, "Pan", "C");
        set(row, 6, "Load");
        set(row, 7, "More", "1/2");
        if (synth.showEngines)
        {
            const char* const names[] = { "Voices", "Channel", "Engine", "Patch", "Edit", "Save", "Notes off", "More" };
            const char* const values[] = { "1", "16", dumps[s].engine, "12", "", "", "", "2/2" };
            for (int i = 0; i < 8; i++)
            {
                set(row, i, names[i], values[i], i == 2);
            }
        }
        screen.draw(buttons, &row);
    }
    return good ? 0 : 1;
}
