// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The projector view (docs/tidal_mirror.md): the code, its cursor and the lit
// steps, nothing else, at any size. Drawn from the mirror's frames, so it is
// the same for the Tracker's code and the app's.
#pragma once
#include <SDL.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "visuals.h"

namespace desk {

struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;  // 0xAARRGGBB, the colours multiplied by the alpha
};

// In the projector's typeface, for the start page (show_page.cpp)
void paintRect(Image& im, float x, float y, float w, float h, uint32_t colour);
float paintText(Image& im, float x, float y, float size, const std::string& text, uint32_t colour);  // -> its width
float textWidth(float size, const std::string& text);

constexpr uint32_t kProjectorBg = 0xFF0E1013;

// background: kProjectorBg, or 0 = see-through (Spout). hint: a line shown
// small at the bottom (e.g. no Tracker found), "" = none.
void drawProjector(const MirrorFrame& f, int w, int h, uint32_t background, const std::string& hint, Image& out);

// Its window (a double click or F11: full screen and back).
class ProjectorWindow {
public:
    ~ProjectorWindow() { close(); }
    bool open(const char* title, int display, bool full);
    void close();
    bool isOpen() const { return win_ != nullptr; }
    // true: the event was this window's own (its size, close, a double click)
    bool event(const SDL_Event& e);
    void toggleFull();
    void draw(const MirrorFrame& f, const std::string& hint, bool fresh);  // only if something changed
private:
    SDL_Window* win_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    SDL_Texture* tex_ = nullptr;
    int texW_ = 0, texH_ = 0;
    bool dirty_ = true;
    std::string hint_;
    Image img_;
};

}  // namespace desk
