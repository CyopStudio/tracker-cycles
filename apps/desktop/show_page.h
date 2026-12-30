// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// What others see and hear about (docs/tidal_mirror.md): the projector window,
// Spout and OSC, and the page that starts them and has their settings. With
// --tracker it is the app's first window; the editor opens it with Ctrl+Shift+E.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "projector.h"
#include "spout_out.h"
#include "visuals.h"

namespace desk {

struct ShowSettings {  // kept in the settings folder
    int display = -1;  // the projector's; -1: the second one, if there is one
    int full = -1;     // full screen; -1: if there is a second display
    int spoutW = 1920, spoutH = 1080;
    std::string oscHost;
    int oscPort = 7000;
    int stepLead = 30, oscLead = 0;  // ms before the note (Visuals::setLead)
    std::string spoutName = "Tracker Cycles";
    void load(const std::string& path);
    void save(const std::string& path) const;
};

class Shows {
public:
    ShowSettings set;
    std::string settingsPath;  // "" = not kept
    std::string spoutProgram;
    std::unique_ptr<Visuals> visuals;
    MirrorFrame frame;

    void start();  // Visuals; before anything else
    void setProjector(bool on);
    void setSpout(bool on);
    bool setOsc(bool on);
    void setLead();
    bool projectorOpen() const { return projector_.isOpen(); }

    // The page
    bool openPage(const char* title, bool closeQuits);
    bool pageOpen() const { return win_ != nullptr; }
    void closePage();
    bool event(const SDL_Event& e);  // true: it was for the page or the projector
    bool quit = false;               // the page was closed, and that ends the app
    // Every pass of the loop: draws what changed. status: the Tracker, or what plays
    void update(const std::string& status, bool ok);
    void drawPage(Image& im, int w, int h, const std::string& status, bool ok);
    void close();  // everything

private:
    enum Id { kProjector, kFull, kDisplay, kSpout, kSpoutSize, kOsc, kHost, kPort, kStepLead, kOscLead, kIds };
    struct Box { float x, y, w, h; };
    void act(Id id, int by);  // by: 0 = pressed, else one down / up
    void edit(int key);
    void leaveField();
    int displays() const;

    ProjectorWindow projector_;
    std::unique_ptr<SpoutOut> spout_;
    bool osc_ = false;
    std::string problem_;

    SDL_Window* win_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    SDL_Texture* tex_ = nullptr;
    int texW_ = 0, texH_ = 0;
    bool closeQuits_ = false, dirty_ = true;
    Box box_[kIds] = {};
    int focus_ = kProjector;
    bool typing_ = false;  // in the address or the port
    std::string typed_, shown_;
    Image img_, preview_;
};

}  // namespace desk
