// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Tidal songs written for SuperDirt (apps/convert): the page that picks one,
// to open as a new project (Ctrl+N) or to add to the open project as new
// pages (Ctrl+I), an empty project to add them to (Ctrl+Shift+N), and the
// converter, run as a program of its own.
#pragma once
#include <SDL.h>
#include <stdint.h>

#include <functional>
#include <string>
#include <vector>

#include "os.h"
#include "projector.h"

namespace desk {

struct SongSettings {  // kept in the settings folder
    std::vector<std::string> samples;  // folders of sample folders
    std::string projects;              // where new projects go; "" = "Tracker projects" beside the songs
    std::string songs;                 // the last song's folder
    void load(const std::string& path);
    void save(const std::string& path) const;
};

// One run of tidal2tracker
class SongJob {
public:
    struct Result {
        bool ok = false;
        std::string project, report;  // folder, file
        int page = 1;                 // the first new one
        std::string text;             // what it said, or what went wrong
    };
    ~SongJob();
    // addTo: the project to add pages to, "" = a new one in `projects`; tidal: the card's /Tidal, or ""
    bool start(const std::string& program, const std::vector<std::string>& songs, const SongSettings& set, const std::string& addTo, const std::string& tidal);
    bool startEmpty(const std::string& program, const std::string& name, const SongSettings& set);  // a project with no code yet
    bool running() const { return child_.started(); }
    bool poll(Result& r);  // true once: it has ended
private:
    bool run(const std::vector<std::string>& args);
    proto::Child child_;
    std::string out_;
};

class SongPage {
public:
    SongSettings set;
    std::string settingsPath;  // "" = not kept
    bool wsl = false;
    // Songs were picked, in this order. import: into the open project; again: a second time,
    // after what it answered. "" or why it can't start
    std::function<std::string(const std::vector<std::string>& songs, bool import, bool again)> onSong;
    // An empty project was named; the same answers
    std::function<std::string(const std::string& name, bool again)> onNew;

    // project: the open one's folder, "" = none (then only opening works)
    bool open(bool import, const std::string& project, bool window = true);
    bool openNew(bool window = true);  // at the name of an empty project
    bool typing() const { return win_ && mode_ == Mode::Name; }
    void text(const char* t);  // typed
    bool isOpen() const { return win_ != nullptr; }
    void close();
    bool event(const SDL_Event& e);  // true: it was for the page
    void key(int sym, bool shift = false);
    void done(const SongJob::Result& r);  // shows the report, or what went wrong
    void update();                        // draws if something changed
    void draw(Image& im, int w, int h);

private:
    enum class Mode { Song, Name, Samples, Projects, Busy, Report };
    enum Id { kList = 0, kAddSamples = 1, kProjects = 2, kHere = 3, kNew = 4, kCreate = 5, kRemove = 100 };  // kRemove + i: a sample folder's x
    struct Button { float x, y, w; int id; };
    struct Row { std::string name; bool folder; };

    void go(const std::string& dir, const std::string& select = "");
    void press(int id);
    void enter();
    void create();
    void mark();  // the selected song, or not any more
    void list();  // back to the songs
    void leave();  // back from picking a folder; else the page closes
    void paste();
    std::string shown(const std::string& path) const;
    std::string projectsFolder() const;
    void keep() { if (!settingsPath.empty()) set.save(settingsPath); }

    bool import_ = false;
    std::string project_;
    Mode mode_ = Mode::Song;
    std::string dir_, songDir_, problem_, song_, note_, asked_;  // asked_: what onSong / onNew answered about
    std::string name_;                  // the empty project's
    Mode back_ = Mode::Song;            // after picking a folder
    bool making_ = false;               // an empty project, not a song
    std::vector<std::string> marked_;   // songs, in the order of their pages
    std::vector<Row> rows_;
    std::vector<std::string> report_;
    int sel_ = 0, top_ = 0, focus_ = kList;
    std::vector<Button> buttons_;

    SDL_Window* win_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    SDL_Texture* tex_ = nullptr;
    int texW_ = 0, texH_ = 0;
    bool dirty_ = true;
    Image img_;
};

}  // namespace desk
