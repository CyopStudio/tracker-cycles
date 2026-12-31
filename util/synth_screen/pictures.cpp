// Draws the synth screen on a computer, as the display chip would, from what the emulator found
// (screens.bin): a picture (.ppm) of the first factory patch of each engine. For all patches it
// checks that the cursor gets everywhere and that the pictures fit in the display's memory.
#include "dump.h"
#include "CompressionRLE.h"
#include "DisplayList.h"
#include "FT812.h"
#include "RobotoMono-Bold_17_L4.h"
#include "RobotoMono-Light_14_L4.h"
#include "RobotoMono-Light_17_L4.h"
#include "RobotoMono-Regular_12_L4.h"
#include "RobotoMono-Regular_14_L4.h"
#include "displayStructs.h"
#include "synthScreenDraw.h"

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

struct Shot
{
    Canvas canvas;
    std::string name;
    uint32_t total = 0;
    uint32_t largest = 0;
    bool good = true;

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
            fprintf(stderr, "too much in one control\n");
            good = false;
        }
        canvas.run(words, count);
        total += count;
        largest = std::max(largest, count);
    }
    // The title bar and the buttons, for the picture only.
    void around(const char* title)
    {
        static const char* now;
        now = title;
        draw(
          [](const void*)
          {
              static constexpr const char* kButtons[8][2] = {
                  { "Save", "" }, { "Save As", "" }, { "Init", "Patch" }, { "Load", "Patch" },
                  { "", "" },     { "", "" },        { "All", "Params" }, { "Back", "" },
              };
              API_CMD_TEXT(9, 13, fonts[3].handle, OPT_CENTERY, now, 0);
              for (int i = 0; i < 8; i++)
              {
                  const bool two = kButtons[i][1][0] != 0;
                  for (int line = 0; line < 2; line++)
                  {
                      if (kButtons[i][line][0] != 0)
                      {
                          API_CMD_TEXT(i * 100 + 50, 451 + (two ? line * 20 - 10 : 0), fonts[2].handle,
                                       OPT_CENTERX | OPT_CENTERY, kButtons[i][line], 0);
                      }
                  }
              }
          },
          nullptr);
    }
    ~Shot()
    {
        if (!name.empty())
        {
            canvas.save(name);
        }
    }
};

// The arrow keys must lead from any place to all others.
bool checkCursor(const synthScreenDraw::Screen& screen, const char* engine)
{
    using namespace synthScreenDraw;
    using View = SynthPatchView;
    bool good = true;
    for (int start = 0; start < View::kSpots; start++)
    {
        const bool there = spotRect(screen, start).w > 0;
        const bool own = start >= View::kReverbSpot && start <= View::kLevelSpot;
        if (there != (own || screen.view.paramAt(start) >= 0))
        {
            fprintf(stderr, "%s: spot %d has no place\n", engine, start);
            good = false;
        }
        if (!there)
        {
            continue;
        }
        bool seen[View::kSpots] = {};
        std::vector<int> todo = { start };
        seen[start] = true;
        while (!todo.empty())
        {
            const Rect from = spotRect(screen, todo.back());
            todo.pop_back();
            for (const auto& [x, y] : { std::pair{ -1, 0 }, { 1, 0 }, { 0, 1 }, { 0, -1 } })
            {
                const int next = nextSpot(screen, from, x, y);
                if (next >= 0 && !seen[next])
                {
                    seen[next] = true;
                    todo.push_back(next);
                }
            }
        }
        for (int spot = 0; spot < View::kSpots; spot++)
        {
            if ((spotRect(screen, spot).w > 0) != seen[spot])
            {
                fprintf(stderr, "%s: the cursor doesn't get from %d to %d\n", engine, start, spot);
                good = false;
            }
        }
    }
    return good;
}
}

// The calls that synthScreenDraw.cpp makes, as in FT812.cpp, without the chip.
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
    synthScreenDraw::setTheme(themeDefault);

    FILE* f = fopen((from + "/screens.bin").c_str(), "rb");
    static Dump dump;
    char engine[sizeof(dump.engine)] = {};
    int number = 0; // of the patch, 0 = the init patch
    int spot = 0;
    uint32_t most = 0;
    uint32_t largest = 0;
    int patches = 0;
    bool good = f != nullptr;
    while (f != nullptr && fread(&dump, sizeof(dump), 1, f) == 1)
    {
        patches++;
        number++;
        if (strcmp(engine, dump.engine) != 0)
        {
            strcpy(engine, dump.engine);
            number = 0;
        }
        Shot shot;
        shot.name = number == 1 ? to + "/" + engine + ".ppm" : "";
        static synthScreenDraw::Screen screen;
        screen = {};
        screen.view = dump.view;
        screen.wave = dump.wave;
        screen.hasWave = dump.hasWave;
        screen.reverb = 40;
        screen.delay = 25;
        screen.gainDb = -9;
        screen.gain = 87.0f / 108;
        good = number > 1 || checkCursor(screen, engine) ? good : false;
        do
        {
            spot = (spot + 7) % SynthPatchView::kSpots; // somewhere else on each
        } while (synthScreenDraw::spotRect(screen, spot).w == 0);
        screen.spot = spot;
        using namespace synthScreenDraw;
        for (auto* draw : { wave, filter, sends, envelopes, lfos })
        {
            shot.draw(draw, &screen);
        }
        if (number == 1)
        {
            static char title[80];
            snprintf(title, sizeof(title), "Edit Patch: %s", dump.patch);
            shot.around(title);
        }
        else if (shot.total > most)
        {
            most = shot.total;
        }
        largest = std::max(largest, shot.largest);
        good = good && shot.good;
    }
    // display.cpp leaves controls out over 2043; the title, buttons and popups need a part.
    printf("%d patches, at most %u words, the largest control %u\n", patches, most, largest);
    return good && patches > 0 && most < 1600 ? 0 : 1;
}
