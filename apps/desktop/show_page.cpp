// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See show_page.h.
#include "show_page.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <fstream>

namespace desk {

namespace {
constexpr uint32_t kText = 0xD8DCE2, kDim = 0x8A919C, kPanel = 0x23272E, kOn = 0x1F7A35, kFocus = 0x79B8FF, kErr = 0xFF6B6B, kOk = 0x7BD88F;
constexpr float kPageW = 800, kPageH = 640;
constexpr int kSizes[][2] = {{1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
}  // namespace

// ---- the settings -----------------------------------------------------------------
void ShowSettings::load(const std::string& path) {
    std::ifstream f(path);
    std::string key;
    while (f >> key) {
        std::string v;
        std::getline(f >> std::ws, v);
        const int n = atoi(v.c_str());
        if (key == "display") display = n;
        else if (key == "full") full = n;
        else if (key == "spoutsize" && sscanf(v.c_str(), "%dx%d", &spoutW, &spoutH) == 2) spoutW = std::clamp(spoutW, 64, 8192), spoutH = std::clamp(spoutH, 64, 8192);
        else if (key == "oschost") oscHost = v;
        else if (key == "oscport" && n > 0 && n < 65536) oscPort = n;
        else if (key == "steplead") stepLead = std::clamp(n, -500, 150);
        else if (key == "osclead") oscLead = std::clamp(n, -500, 150);
    }
}

void ShowSettings::save(const std::string& path) const {
    std::ofstream f(path);
    f << "display " << display << "\nfull " << full << "\nspoutsize " << spoutW << "x" << spoutH << "\noschost " << oscHost << "\noscport " << oscPort
      << "\nsteplead " << stepLead << "\nosclead " << oscLead << "\n";
}

// ---- what it starts ---------------------------------------------------------------
int Shows::displays() const { return std::max(1, SDL_GetNumVideoDisplays()); }

void Shows::start() {
    if (visuals) return;
    visuals.reset(new Visuals);
    setLead();
}

void Shows::setLead() {
    if (visuals) visuals->setLead(set.oscLead / 1000.0, set.stepLead / 1000.0);
}

void Shows::setProjector(bool on) {
    start();
    dirty_ = true;
    if (!on) return projector_.close();
    const bool two = displays() > 1;
    projector_.open("Tracker Cycles projector", set.display < 0 ? two : set.display, set.full < 0 ? two : set.full != 0);
    if (win_ && !(set.full < 0 ? two : set.full)) SDL_RaiseWindow(win_);
}

void Shows::setSpout(bool on) {
    start();
    dirty_ = true;
    spout_.reset();
    if (on) {
        spout_.reset(new SpoutOut(spoutProgram, set.spoutName, set.spoutW, set.spoutH));
        spout_->show(frame);
    }
}

bool Shows::setOsc(bool on) {
    start();
    dirty_ = true;
    problem_.clear();
    osc_ = visuals->setOsc(on ? set.oscHost : "", set.oscPort, problem_) && on && !set.oscHost.empty();
    return osc_ || !on;
}

void Shows::close() {
    projector_.close();
    spout_.reset();
    closePage();
}

// ---- the page ---------------------------------------------------------------------
bool Shows::openPage(const char* title, bool closeQuits) {
    start();
    if (win_) return SDL_RaiseWindow(win_), true;
    closeQuits_ = closeQuits;
    win_ = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, (int)kPageW, (int)kPageH, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    ren_ = win_ ? SDL_CreateRenderer(win_, -1, 0) : nullptr;
    if (!ren_) {
        fprintf(stderr, "window: %s\n", SDL_GetError());
        closePage();
        return false;
    }
    return dirty_ = true;
}

void Shows::closePage() {
    if (typing_) leaveField();
    if (tex_) SDL_DestroyTexture(tex_);
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
    tex_ = nullptr, ren_ = nullptr, win_ = nullptr;
    texW_ = texH_ = 0;
}

void Shows::leaveField() {
    typing_ = false;
    const std::string host = set.oscHost;
    const int port = set.oscPort;
    if (focus_ == kHost && !typed_.empty()) set.oscHost = typed_;
    if (focus_ == kPort && atoi(typed_.c_str()) > 0 && atoi(typed_.c_str()) < 65536) set.oscPort = atoi(typed_.c_str());
    if (host == set.oscHost && port == set.oscPort) return;
    if (osc_) setOsc(true);
    if (!settingsPath.empty()) set.save(settingsPath);
}

void Shows::act(Id id, int by) {
    dirty_ = true;
    if (typing_ && id != focus_) leaveField();
    focus_ = id;
    const int step = by ? by : 1;
    auto lead = [&](int& ms) {
        if (by) ms = std::clamp(ms + 5 * by, -500, 150);
        setLead();
    };
    switch (id) {
        case kProjector: return by ? void() : setProjector(!projector_.isOpen());
        case kSpout: return by ? void() : setSpout(!spout_);
        case kOsc:
            if (!by) setOsc(!osc_);
            return;
        case kFull:
            set.full = !(set.full < 0 ? displays() > 1 : set.full);
            if (projector_.isOpen()) setProjector(true);
            break;
        case kDisplay: {
            const int n = displays(), now = set.display < 0 ? n > 1 : std::min(set.display, n - 1);
            set.display = (now + step + n) % n;
            if (projector_.isOpen()) setProjector(true);
            break;
        }
        case kSpoutSize: {
            const int n = (int)(sizeof kSizes / sizeof *kSizes);
            int now = by < 0 ? n : -1;
            for (int i = 0; i < n; i++)
                if (kSizes[i][0] == set.spoutW && kSizes[i][1] == set.spoutH) now = i;
            now = (now + step + n) % n;
            set.spoutW = kSizes[now][0], set.spoutH = kSizes[now][1];
            if (spout_) setSpout(true);
            break;
        }
        case kHost:
        case kPort:
            if (by || typing_) return;
            typing_ = true;
            typed_ = id == kHost ? set.oscHost : std::to_string(set.oscPort);
            return;
        case kStepLead: lead(set.stepLead); break;
        case kOscLead: lead(set.oscLead); break;
        default: return;
    }
    if (!settingsPath.empty()) set.save(settingsPath);
}

void Shows::edit(int key) {
    dirty_ = true;
    if (key == SDLK_BACKSPACE) {
        if (!typed_.empty()) typed_.pop_back();
    } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
        leaveField();
    } else if (key == SDLK_ESCAPE) {
        typing_ = false;
    } else if (typed_.size() < (focus_ == kHost ? 60u : 5u) && key < 128 &&
               (isdigit(key) || (focus_ == kHost && (isalpha(key) || key == '.' || key == '-')))) {
        typed_ += (char)key;
    }
}

bool Shows::event(const SDL_Event& e) {
    if (e.type == SDL_KEYDOWN && closeQuits_ && projector_.isOpen() && !win_) return false;
    if (projector_.event(e)) return dirty_ = true;
    if (!win_) return false;
    const uint32_t id = SDL_GetWindowID(win_);
    switch (e.type) {
        case SDL_WINDOWEVENT:
            if (e.window.windowID != id) return false;
            dirty_ = true;
            if (e.window.event == SDL_WINDOWEVENT_CLOSE) closePage(), quit = closeQuits_;
            return true;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
        case SDL_MOUSEMOTION: {
            if (e.button.windowID != id) return false;
            if (e.type != SDL_MOUSEBUTTONDOWN || e.button.button != SDL_BUTTON_LEFT) return true;
            int w, h;
            SDL_GetWindowSize(win_, &w, &h);  // (boxes are in the page's own units)
            const float s = std::min(w / kPageW, h / kPageH), x = e.button.x / s, y = e.button.y / s;
            for (int i = 0; i < kIds; i++) {
                const Box& b = box_[i];
                if (x < b.x || y < b.y || x >= b.x + b.w || y >= b.y + b.h) continue;
                if (i == kStepLead || i == kOscLead) {  // its ends are - and +
                    const int by = x < b.x + 36 ? -1 : x >= b.x + b.w - 36 ? 1 : 0;
                    act((Id)i, by);
                } else {
                    act((Id)i, 0);
                }
                return true;
            }
            if (typing_) leaveField(), dirty_ = true;
            return true;
        }
        case SDL_MOUSEWHEEL:
            if (e.wheel.windowID != id) return false;
            if (focus_ == kStepLead || focus_ == kOscLead) act((Id)focus_, e.wheel.y > 0 ? 1 : -1);
            return true;
        case SDL_KEYUP:
        case SDL_TEXTINPUT: return e.key.windowID == id;
        case SDL_KEYDOWN: {
            if (e.key.windowID != id) return false;
            const int k = e.key.keysym.sym;
            if (typing_ && k != SDLK_TAB && k != SDLK_UP && k != SDLK_DOWN) return edit(k), true;
            if (k == SDLK_TAB || k == SDLK_UP || k == SDLK_DOWN) {
                if (typing_) leaveField();
                const bool back = k == SDLK_UP || (k == SDLK_TAB && (e.key.keysym.mod & KMOD_SHIFT));
                focus_ = (focus_ + (back ? kIds - 1 : 1)) % kIds;
                dirty_ = true;
            } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
                act((Id)focus_, 0);
            } else if (k == SDLK_LEFT || k == SDLK_RIGHT) {
                act((Id)focus_, k == SDLK_RIGHT ? 1 : -1);
            } else if (k == SDLK_q && (e.key.keysym.mod & KMOD_CTRL)) {
                closePage(), quit = closeQuits_;
            } else if (k == SDLK_ESCAPE && !closeQuits_) {
                closePage();
            }
            return true;
        }
        default: return false;
    }
}

void Shows::drawPage(Image& im, int w, int h, const std::string& status, bool ok) {
    im.w = w, im.h = h;
    im.px.assign((size_t)w * h, kProjectorBg);
    const float s = std::min(w / kPageW, h / kPageH);
    auto text = [&](float x, float y, const std::string& t, uint32_t c, float size = 15) { paintText(im, x * s, y * s, size * s, t, c); };
    auto button = [&](Id id, float x, float y, float bw, const std::string& t, bool on, bool sides = false) {
        box_[id] = {x, y, bw, 32};
        if (focus_ == id) paintRect(im, (x - 2) * s, (y - 2) * s, (bw + 4) * s, 36 * s, kFocus);
        paintRect(im, x * s, y * s, bw * s, 32 * s, on ? kOn : kPanel);
        const float tw = textWidth(15 * s, t) / s;
        text(x + (bw - tw) / 2, y + 6, t, on ? 0xFFFFFF : kText);
        if (sides) text(x + 13, y + 6, "-", kText), text(x + bw - 22, y + 6, "+", kText);
    };
    auto onOff = [&](Id id, float y, bool on) { button(id, 150, y, 90, on ? "Stop" : "Start", on); };
    const bool two = displays() > 1, full = set.full < 0 ? two : set.full != 0;
    const int display = set.display < 0 ? two : std::min(set.display, displays() - 1);

    text(24, 18, "Tracker Cycles", kText, 22);
    paintRect(im, 24 * s, 61 * s, 8 * s, 8 * s, ok ? kOk : 0xF0C060);
    text(40, 55, status, kDim);

    text(24, 96, "Projector", kText);
    onOff(kProjector, 90, projector_.isOpen());
    button(kFull, 256, 90, 150, full ? "Full screen" : "In a window", false);
    button(kDisplay, 416, 90, 150, "Screen " + std::to_string(display + 1) + " of " + std::to_string(displays()), false);

    text(24, 140, "Spout", kText);
    onOff(kSpout, 134, spout_ != nullptr);
    button(kSpoutSize, 256, 134, 150, std::to_string(set.spoutW) + "x" + std::to_string(set.spoutH), false);

    text(24, 184, "OSC", kText);
    onOff(kOsc, 178, osc_);
    auto field = [&](Id id, float x, float fw, const std::string& v) { button(id, x, 178, fw, typing_ && focus_ == id ? typed_ + "_" : v, false); };
    field(kHost, 256, 200, set.oscHost.size() > 20 ? set.oscHost.substr(0, 18) + ".." : set.oscHost);
    text(462, 184, "port", kDim);
    field(kPort, 508, 80, std::to_string(set.oscPort));

    auto ms = [](int v) { return v == 0 ? std::string("on the note") : std::to_string(v > 0 ? v : -v) + (v > 0 ? " ms early" : " ms late"); };
    text(24, 236, "Steps light", kText);
    button(kStepLead, 150, 230, 256, ms(set.stepLead), false, true);
    text(420, 236, "make up for a slow screen", kDim);
    text(24, 280, "OSC goes", kText);
    button(kOscLead, 150, 274, 256, ms(set.oscLead), false, true);
    text(420, 280, "make up for slow visuals", kDim);

    std::string bad = problem_;
    if (bad.empty() && spout_) bad = spout_->problem();
    const std::string foot = !bad.empty() ? bad : closeQuits_ ? "Closing this window ends it." : "Close this window: what is started goes on.";
    text(24, 318, foot.size() > 82 ? foot.substr(0, 82) : foot, bad.empty() ? kDim : kErr);

    // what the projector and Spout show, small
    const int pw = std::min((int)(496 * s), w - (int)(24 * s)), ph = pw * 9 / 16, px = (int)(24 * s), py = (int)(350 * s);
    drawProjector(frame, pw, ph, 0xFF000000 | 0x16181C, "", preview_);
    for (int y = 0; y < ph && py + y < h; y++) memcpy(&im.px[(size_t)(py + y) * w + px], &preview_.px[(size_t)y * pw], (size_t)pw * 4);
}

void Shows::update(const std::string& status, bool ok) {
    if (!visuals) return;
    const bool fresh = visuals->frame(frame);
    if (fresh && spout_) spout_->show(frame);
    projector_.draw(frame, ok ? "" : status, fresh);
    if (!win_) return;
    std::string now = status + (spout_ ? spout_->problem() : "") + (ok ? "1" : "0");
    if (!fresh && !dirty_ && now == shown_) return;
    shown_ = now;
    dirty_ = false;
    int w, h;
    SDL_GetRendererOutputSize(ren_, &w, &h);
    if (w < 100 || h < 80) return;
    if (!tex_ || w != texW_ || h != texH_) {
        if (tex_) SDL_DestroyTexture(tex_);
        tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        texW_ = w, texH_ = h;
    }
    drawPage(img_, w, h, status, ok);
    SDL_UpdateTexture(tex_, nullptr, img_.px.data(), w * 4);
    SDL_RenderCopy(ren_, tex_, nullptr, nullptr);
    SDL_RenderPresent(ren_);
}

}  // namespace desk
