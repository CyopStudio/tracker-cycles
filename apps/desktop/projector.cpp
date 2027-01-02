// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See projector.h.
#include "projector.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <map>
#include <memory>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "third_party/stb_truetype.h"
#pragma GCC diagnostic pop

namespace desk {

extern const unsigned char kProjectorFont[];  // third_party/RobotoMono-Regular.ttf, compiled in

using namespace tc;

namespace {

// The editor's colours (tidal/host/view.cpp).
constexpr uint32_t kDim = 0x6E7580, kOk = 0x7BD88F, kErr = 0xFF6B6B, kEdited = 0xF0C060, kAccent = 0xFF9F1C;
constexpr uint32_t kStyle[] = {0xD8DCE2, 0x79B8FF, 0xFFB86B, 0x9FE08F, 0x6FA868, 0xFF6B6B, kOk, kEdited, kErr, 0x5A7FD0, 0xFF8AD8};

// The typeface at one size; the shapes of its characters are made once.
struct Face {
    stbtt_fontinfo info;
    bool ok = false;
    float px = 0, scale = 0, advance = 0;
    int ascent = 0;
    struct Glyph {
        int w = 0, h = 0, x = 0, y = 0;
        std::vector<uint8_t> a;
        bool made = false;
    } glyph[128];
    Face() { ok = stbtt_InitFont(&info, kProjectorFont, 0) != 0; }
    void size(float to) {
        px = to;
        scale = stbtt_ScaleForMappingEmToPixels(&info, px);
        int asc, desc, gap, adv, lsb;
        stbtt_GetFontVMetrics(&info, &asc, &desc, &gap);
        stbtt_GetCodepointHMetrics(&info, 'm', &adv, &lsb);
        ascent = (int)lroundf(asc * scale);
        advance = adv * scale;
        for (auto& g : glyph) g = Glyph{};
    }
    const Glyph& get(char c) {
        Glyph& g = glyph[(unsigned char)c & 127];
        if (g.made) return g;
        g.made = true;
        if (unsigned char* b = stbtt_GetCodepointBitmap(&info, scale, scale, c, &g.w, &g.h, &g.x, &g.y)) {
            g.a.assign(b, b + g.w * g.h);
            stbtt_FreeBitmap(b, nullptr);
        }
        return g;
    }
};

struct Painter {
    Image& im;
    Face& face;
    void rect(float x, float y, float w, float h, uint32_t c) {
        const int x0 = std::max(0, (int)lroundf(x)), x1 = std::min(im.w, (int)lroundf(x + w));
        const int y0 = std::max(0, (int)lroundf(y)), y1 = std::min(im.h, (int)lroundf(y + h));
        for (int j = y0; j < y1; j++)
            for (int i = x0; i < x1; i++) im.px[(size_t)j * im.w + i] = 0xFF000000 | c;
    }
    void character(float x, float y, char ch, uint32_t c) {
        const Face::Glyph& g = face.get(ch);
        const int gx = (int)lroundf(x) + g.x, gy = (int)lroundf(y) + face.ascent + g.y;
        for (int j = std::max(0, -gy); j < g.h && gy + j < im.h; j++)
            for (int i = std::max(0, -gx); i < g.w && gx + i < im.w; i++) {
                const uint32_t a = g.a[(size_t)j * g.w + i];
                if (!a) continue;
                uint32_t& p = im.px[(size_t)(gy + j) * im.w + gx + i];
                uint32_t r = 0;
                for (int s = 0; s < 32; s += 8) {
                    const uint32_t over = s == 24 ? 255 : c >> s & 255, under = p >> s & 255;
                    r |= ((over * a + under * (255 - a) + 127) / 255) << s;
                }
                p = r;
            }
    }
};

// The typeface at a size, kept: the page and the view take turns
Face& faceAt(float size) {
    thread_local std::map<int, std::unique_ptr<Face>> faces;  // (Spout draws on its own thread)
    const int key = std::max(4, (int)(size * 4));
    if (faces.size() > 24 && !faces.count(key)) faces.clear();
    auto& f = faces[key];
    if (!f) f.reset(new Face), f->ok ? f->size(key / 4.0f) : void();
    return *f;
}

}  // namespace

void paintRect(Image& im, float x, float y, float w, float h, uint32_t colour) { Painter{im, faceAt(12)}.rect(x, y, w, h, colour); }

float textWidth(float size, const std::string& text) { return faceAt(size).advance * (float)text.size(); }

float paintText(Image& im, float x, float y, float size, const std::string& text, uint32_t colour) {
    Face& f = faceAt(size);
    if (!f.ok) return 0;
    Painter p{im, f};
    for (size_t i = 0; i < text.size(); i++) p.character(x + (float)i * f.advance, y, text[i], colour);
    return f.advance * (float)text.size();
}

void drawProjector(const MirrorFrame& f, int w, int h, uint32_t background, const std::string& hint, Image& out) {
    out.w = w;
    out.h = h;
    out.px.assign((size_t)w * h, background);
    if (w < 40 || h < 30 || !faceAt(12).ok) return;
    if (!hint.empty()) {
        const float size = std::max(12.0f, h / 45.0f);
        paintText(out, h / 40.0f, h - 2.2f * size, size, hint, kDim);
    }
    const MirrorScreen& s = f.screen;
    if (!s.cols || !s.lineH) return;

    // the sender's columns over the width, or its lines over the height,
    // whichever is tighter; its pixels between lines keep their proportion
    const float perEm = faceAt(100).advance / 100, kLine = 1.36f;  // of the size: an advance, a line
    const float rows = (float)s.areaH / s.lineH;
    const float size = std::min(w / ((s.cols + 3) * perEm), h / ((rows + 1) * kLine));
    Face& face = faceAt(size);
    Painter p{out, face};
    const float adv = face.advance, lineH = face.px * kLine, unit = lineH / s.lineH;
    const float x0 = (w - s.cols * adv) / 2, y0 = (h - s.areaH * unit) / 2, x1 = x0 + s.cols * adv;
    const float textY = (lineH - face.px * 1.32f) / 2;
    const bool tokens = s.flags & 1;
    if (s.flags & 2) p.rect(x0 - adv * 0.7f, y0 + s.flashY * unit - lineH * 0.1f, x1 - x0 + adv * 1.4f, s.flashH * unit - lineH * 0.2f, s.flags & 4 ? 0x1E4A2A : 0x5A1E1E);
    for (const auto& l : f.line) {
        const float y = y0 + l.y * unit;
        if (y < -lineH || y > h || l.y <= -s.lineH || l.y + s.lineH / 2 > s.areaH) continue;
        const bool plain = l.kind == LineKind::Comment || l.kind == LineKind::Hint;
        const uint32_t bar = l.bar == LineBar::Playing || l.bar == LineBar::CpsSent ? kOk : l.bar == LineBar::Refused ? kErr : kEdited;
        if (l.bar != LineBar::None && !plain) p.rect(x0 - adv * 0.5f, y, adv * 0.2f, lineH, bar);
        for (const auto& r : l.runs) {
            const float x = x0 + r.col * adv;
            const bool sel = r.flags & kCellSel, lit = r.flags & kCellLit;
            uint32_t back = 0;
            if (r.flags & kCellPlayTab) back = sel ? 0x2FA84A : 0x1F7A35;
            else if (sel) back = tokens ? (lit ? 0x6E3A40 : 0x52306E) : lit ? 0x6E4A18 : 0x22426E;
            else if (r.flags & kCellHold) back = kAccent;
            else if (r.flags & kCellPair) back = lit ? 0x553810 : 0x2E2440;
            else if (lit || (r.flags & kCellFade)) back = l.dim ? (lit ? 0x3E4450 : 0x2C3038) : lit ? 0x553810 : 0x35260F;  // grey: muted
            else if (r.flags & kCellMove) back = 0x14343A;  // Perform mode's
            const int n = std::min(r.n, s.cols - r.col);
            if (n <= 0) continue;
            if (back) p.rect(x, y, n * adv, lineH, back);
            if (r.flags & kCellGap) p.rect(x - adv * 0.25f, y, adv * 0.25f, lineH, kAccent);
            const uint32_t c = r.flags & kCellHold ? 0x16181C
                             : sel ? 0xFFFFFF
                             : plain || (r.flags & kCellField) || (l.dim && r.style != CodeStyle::SlotErr) ? kDim
                                                                                                        : kStyle[std::min((int)r.style, 10)];
            for (int i = 0; i < n; i++) p.character(x + i * adv, y + textY, l.text[(size_t)(r.from + i)], c);
        }
    }
}

// ---- the window -------------------------------------------------------------------
bool ProjectorWindow::open(const char* title, int display, bool full) {
    close();
    const int at = (int)SDL_WINDOWPOS_CENTERED_DISPLAY((unsigned)std::max(0, std::min(display, SDL_GetNumVideoDisplays() - 1)));
    const uint32_t flags = SDL_WINDOW_RESIZABLE | (full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    win_ = SDL_CreateWindow(title, at, at, 1280, 720, flags);
    ren_ = win_ ? SDL_CreateRenderer(win_, -1, 0) : nullptr;
    if (!ren_) {
        fprintf(stderr, "projector window: %s\n", SDL_GetError());
        close();
        return false;
    }
    dirty_ = true;
    return true;
}

void ProjectorWindow::close() {
    if (tex_) SDL_DestroyTexture(tex_);
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
    tex_ = nullptr;
    ren_ = nullptr;
    win_ = nullptr;
    texW_ = texH_ = 0;
}

void ProjectorWindow::toggleFull() {
    if (!win_) return;
    SDL_SetWindowFullscreen(win_, SDL_GetWindowFlags(win_) & SDL_WINDOW_FULLSCREEN_DESKTOP ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    dirty_ = true;
}

bool ProjectorWindow::event(const SDL_Event& e) {
    if (!win_) return false;
    const uint32_t id = SDL_GetWindowID(win_);
    if (e.type == SDL_WINDOWEVENT && e.window.windowID == id) {
        dirty_ = true;
        if (e.window.event == SDL_WINDOWEVENT_CLOSE) close();
        return true;
    }
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.windowID == id) {
        if (e.button.clicks == 2) toggleFull();
        return true;
    }
    if (e.type == SDL_MOUSEMOTION && e.motion.windowID == id) return true;
    if (e.type == SDL_KEYDOWN && e.key.windowID == id && e.key.keysym.scancode == SDL_SCANCODE_F11) return toggleFull(), true;
    return false;
}

void ProjectorWindow::draw(const MirrorFrame& f, const std::string& hint, bool fresh) {
    if (!win_ || (!fresh && !dirty_ && hint == hint_)) return;
    hint_ = hint;
    dirty_ = false;
    int w, h;
    SDL_GetRendererOutputSize(ren_, &w, &h);
    if (w < 1 || h < 1) return;
    if (!tex_ || w != texW_ || h != texH_) {
        if (tex_) SDL_DestroyTexture(tex_);
        tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        texW_ = w, texH_ = h;
    }
    drawProjector(f, w, h, kProjectorBg, hint, img_);
    SDL_UpdateTexture(tex_, nullptr, img_.px.data(), w * 4);
    SDL_RenderCopy(ren_, tex_, nullptr, nullptr);
    SDL_RenderPresent(ren_);
}

}  // namespace desk
