// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See song_page.h.
#include "song_page.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <algorithm>
#include <fstream>
#include <sstream>

#include "mirror.h"
#include "project.h"

namespace desk {

namespace {
constexpr uint32_t kText = 0xD8DCE2, kDim = 0x8A919C, kPanel = 0x23272E, kFocus = 0x79B8FF, kErr = 0xFF6B6B, kFolder = 0xE2C08D, kSel = 0x2F4F7A;
constexpr float kPageW = 800, kPageH = 640, kRowH = 22, kListTop = 238;
constexpr int kRows = 15, kReportRows = 23;
constexpr size_t kMostSamples = 3;  // sample folders the page has room for
constexpr size_t kNameLen = 32;     // a project's name on the Tracker (PROJECT_NAME_SIZE)

bool isSong(const std::string& n) { return n.size() > 6 && !strcasecmp(n.c_str() + n.size() - 6, ".tidal"); }

std::string parent(const std::string& d) {
    const size_t s = d.find_last_of('/');
    return s == std::string::npos || s == 0 ? "/" : d.substr(0, s);
}
std::string base(const std::string& d) { return d.substr(d.find_last_of('/') + 1); }

std::string fitted(float size, const std::string& t, float w) {  // its end is what tells paths apart
    if (textWidth(size, t) <= w) return t;
    size_t at = 1;
    while (at < t.size() && textWidth(size, ".." + t.substr(at)) > w) at++;
    return ".." + t.substr(at);
}

std::string homeFolder() {
#ifdef _WIN32
    const char* h = getenv("USERPROFILE");
#else
    const char* h = getenv("HOME");
#endif
    return h ? proto::slashes(h) : "/";
}

// Windows: "/" is the list of drives, "C:" the root of one
std::string joined(const std::string& dir, const std::string& name) {
#ifdef _WIN32
    if (dir == "/") return name;
#endif
    return (dir == "/" ? "" : dir) + "/" + name;
}

// Dirt-Samples where SuperCollider's quarks are
std::string dirtSamples(bool wsl) {
    std::vector<std::string> at;
#ifdef _WIN32
    at.push_back(proto::knownFolder(false) + "/SuperCollider");
#endif
    at.push_back(homeFolder() + "/.local/share/SuperCollider");
    if (wsl)
        for (const auto& u : listDir("/mnt/c/Users")) at.push_back("/mnt/c/Users/" + u + "/AppData/Local/SuperCollider");
    for (const auto& d : at)
        if (isDir(d + "/downloaded-quarks/Dirt-Samples")) return d + "/downloaded-quarks/Dirt-Samples";
    return "";
}
}  // namespace

// ---- the settings -----------------------------------------------------------------
void SongSettings::load(const std::string& path) {
    std::ifstream f(path);
    std::string l;
    while (std::getline(f, l)) {
        const size_t s = l.find(' ');
        if (s == std::string::npos) continue;
        const std::string k = l.substr(0, s), v = l.substr(s + 1);
        if (k == "samples") samples.push_back(v);
        else if (k == "projects") projects = v;
        else if (k == "songs") songs = v;
    }
}

void SongSettings::save(const std::string& path) const {
    std::string t;
    for (const auto& s : samples) t += "samples " + s + "\n";
    if (!projects.empty()) t += "projects " + projects + "\n";
    if (!songs.empty()) t += "songs " + songs + "\n";
    writeText(path, t);
}

// ---- the converter -----------------------------------------------------------------
SongJob::~SongJob() {  // (it removes what it began only on an error of its own: let it end)
    char b[4096];
    for (int n; (n = child_.read(b, sizeof b)) != 0;)
        if (n < 0) usleep(10000);
    child_.wait();
}

bool SongJob::run(const std::vector<std::string>& a) {
    if (running() || access(a[0].c_str(), F_OK) != 0) return false;
    out_.clear();
    return child_.start(a, proto::Child::kOut | proto::Child::kErr);
}

bool SongJob::startEmpty(const std::string& program, const std::string& name, const SongSettings& set) {
    return run({program, "--out", set.projects, "--new", name});
}

bool SongJob::start(const std::string& program, const std::vector<std::string>& songs, const SongSettings& set, const std::string& addTo, const std::string& tidal) {
    std::vector<std::string> a = {program, "--new-name"};
    for (const auto& s : set.samples)
        if (isDir(s)) a.push_back("--samples"), a.push_back(s);
    if (!tidal.empty()) a.push_back("--tidal"), a.push_back(tidal);
    if (addTo.empty()) a.push_back("--out"), a.push_back(set.projects);
    else a.push_back("--add-to"), a.push_back(addTo);
    if (addTo.empty() && songs.size() > 1) {  // one project, named after the first
        const std::string n = base(songs[0]);
        a.push_back("--into"), a.push_back(n.substr(0, n.size() - 6));
    }
    a.insert(a.end(), songs.begin(), songs.end());
    return run(a);
}

bool SongJob::poll(Result& r) {
    if (!running()) return false;
    char b[4096];
    int n;
    while ((n = child_.read(b, sizeof b)) > 0) out_.append(b, (size_t)n);
    if (n != 0) return false;  // more to come
    child_.wait();
    r = Result();
    r.ok = child_.code == 0;
    std::istringstream ls(out_);
    std::string l;
    while (std::getline(ls, l)) {
        if (l.rfind("project: ", 0) == 0) r.project = proto::slashes(l.substr(9));
        else if (l.rfind("page: ", 0) == 0) r.page = atoi(l.c_str() + 6);
        else if (l.rfind("report: ", 0) == 0) r.report = proto::slashes(l.substr(8));
        else r.text += l + "\n";
    }
    r.ok &= !r.project.empty();
    if (!r.ok && r.text.empty()) r.text = "the converter stopped";
    return true;
}

// ---- the page -----------------------------------------------------------------------
std::string SongPage::shown(const std::string& p) const {
#ifdef _WIN32
    if (p == "/") return "This PC";
    std::string w = p.size() == 2 && p[1] == ':' ? p + "/" : p;
    std::replace(w.begin(), w.end(), '/', '\\');
    return w;
#endif
    if (!wsl || p.size() < 6 || p.compare(0, 5, "/mnt/") || (p.size() > 6 && p[6] != '/')) return p;
    std::string s = std::string(1, (char)toupper((unsigned char)p[5])) + ":" + (p.size() > 6 ? p.substr(6) : "/");
    std::replace(s.begin(), s.end(), '/', '\\');
    return s;
}

std::string SongPage::projectsFolder() const {
    if (!set.projects.empty()) return set.projects;
    const std::string up = parent(songDir_);  // beside the songs; not where only Windows may write
    return (up == "/" || (wsl && up == "/mnt") || songDir_ == homeFolder() ? songDir_ : up) + "/Tracker projects";
}

bool SongPage::open(bool import, const std::string& project, bool window) {
    import_ = import, project_ = project;
    mode_ = Mode::Song;
    focus_ = kList;
    asked_.clear(), note_.clear(), marked_.clear();
    if (set.samples.empty()) {
        const std::string d = dirtSamples(wsl);
        if (!d.empty()) set.samples.push_back(d);
    }
    std::string at = set.songs;
    if (!isDir(at)) at = wsl && isDir("/mnt/c") ? "/mnt/c" : homeFolder();
    go(at);
    problem_ = import && project.empty() ? "No project is open. This opens the song as a new one." : "";
    if (import && project.empty()) import_ = false;
    dirty_ = true;
    const std::string title = import_ ? "Import Tidal song" : "Open Tidal song";
    if (win_) return SDL_SetWindowTitle(win_, title.c_str()), SDL_RaiseWindow(win_), true;
    if (!window) return true;
    win_ = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, (int)kPageW, (int)kPageH, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    ren_ = win_ ? SDL_CreateRenderer(win_, -1, 0) : nullptr;
    if (ren_) return true;
    fprintf(stderr, "window: %s\n", SDL_GetError());
    close();
    return false;
}

bool SongPage::openNew(bool window) {
    if (!open(false, "", window)) return false;
    name_.clear();
    mode_ = Mode::Name;
    if (win_) SDL_SetWindowTitle(win_, "New empty project");
    return true;
}

void SongPage::text(const char* t) {
    if (mode_ != Mode::Name) return;
    for (; *t; t++)  // what the Tracker's own keyboard has, and _
        if (name_.size() < kNameLen && (isalnum((unsigned char)*t) || strchr("-_+@ ", *t)) && !(name_.empty() && *t == ' ')) name_ += *t;
    focus_ = kList;
    problem_.clear();
    dirty_ = true;
}

void SongPage::close() {
    if (tex_) SDL_DestroyTexture(tex_);
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
    tex_ = nullptr, ren_ = nullptr, win_ = nullptr;
    texW_ = texH_ = 0;
}

void SongPage::go(const std::string& dir, const std::string& select) {
    dir_ = dir;
    while (dir_.size() > 1 && dir_.back() == '/') dir_.pop_back();
    if (mode_ == Mode::Song) songDir_ = dir_;
    rows_.clear();
    if (dir_ != "/") rows_.push_back({"..", true});
    const size_t first = rows_.size();
    for (const auto& n : listDir(dir_)) {
        const bool d = isDir(joined(dir_, n));
        if (d || (mode_ == Mode::Song && isSong(n))) rows_.push_back({n, d});
    }
    std::sort(rows_.begin() + (std::ptrdiff_t)first, rows_.end(), [](const Row& a, const Row& b) {
        return a.folder != b.folder ? a.folder : strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    sel_ = std::min((int)first, (int)rows_.size() - 1);
    for (size_t i = 0; i < rows_.size(); i++)  // the first song, or where we came from
        if (select.empty() ? !rows_[i].folder : rows_[i].name == select) {
            sel_ = (int)i;
            break;
        }
    sel_ = std::max(0, sel_);
    top_ = 0;
}

void SongPage::list() {
    mode_ = Mode::Song;
    focus_ = kList;
    go(songDir_);
}

void SongPage::leave() {
    if (mode_ == Mode::Samples || mode_ == Mode::Projects) {
        list();
        mode_ = back_;
    } else if (mode_ != Mode::Busy) {
        close();
    }
}

void SongPage::press(int id) {
    problem_.clear();
    if (id >= kRemove && (size_t)(id - kRemove) < set.samples.size()) {
        set.samples.erase(set.samples.begin() + (id - kRemove));
        focus_ = kList;
        keep();
    } else if (id == kAddSamples || id == kProjects) {
        back_ = mode_;
        mode_ = id == kAddSamples ? Mode::Samples : Mode::Projects;
        focus_ = kList;
        go(id == kProjects && isDir(projectsFolder()) ? projectsFolder() : !set.samples.empty() && id == kAddSamples ? parent(set.samples.back()) : dir_);
    } else if (id == kNew) {
        mode_ = Mode::Name;
        focus_ = kList;
    } else if (id == kCreate) {
        create();
    } else if (id == kHere) {
        if (mode_ == Mode::Samples) {
            bool folders = false;  // sounds are in folders of it: a kit's own folder is one too deep
            for (const auto& r : rows_) folders |= r.folder && r.name != "..";
            if (!folders) return void(problem_ = "This has no folders of samples in it. Pick the folder that holds them.");
            if (std::find(set.samples.begin(), set.samples.end(), dir_) == set.samples.end()) set.samples.push_back(dir_);
        } else {
            set.projects = dir_;
        }
        keep();
        leave();
    }
}

void SongPage::create() {
    while (!name_.empty() && name_.back() == ' ') name_.pop_back();
    if (name_.empty()) return void(problem_ = "It needs a name.");
    const std::string was = set.projects;
    set.projects = projectsFolder();
    problem_ = isDir(set.projects + "/" + name_) ? "There is a " + name_ + " in that folder already." : onNew ? onNew(name_, asked_ == name_) : "";
    asked_ = problem_.empty() ? "" : name_;
    if (!problem_.empty()) return void(set.projects = was);
    keep();
    song_ = name_, making_ = true;
    mode_ = Mode::Busy;
}

void SongPage::mark() {
    if (sel_ >= (int)rows_.size() || rows_[(size_t)sel_].folder) return;
    const std::string path = joined(dir_, rows_[(size_t)sel_].name);
    const auto at = std::find(marked_.begin(), marked_.end(), path);
    if (at == marked_.end()) marked_.push_back(path);
    else marked_.erase(at);
    problem_.clear();
}

void SongPage::enter() {
    problem_.clear();
    if (focus_ != kList) return press(focus_);
    if (mode_ == Mode::Name) return create();
    if (sel_ >= (int)rows_.size()) return;
    const Row r = rows_[(size_t)sel_];
    if (r.name == "..") return go(parent(dir_), base(dir_));
    const std::string path = joined(dir_, r.name);
    if (r.folder) return go(path);
    set.songs = dir_;
    set.projects = projectsFolder();
    keep();
    const std::vector<std::string> songs = marked_.empty() ? std::vector<std::string>{path} : marked_;
    std::string all;
    for (const auto& s : songs) all += s + "\n";
    song_ = songs.size() > 1 ? std::to_string(songs.size()) + " songs" : base(songs[0]);
    problem_ = onSong ? onSong(songs, import_, asked_ == all) : "";
    asked_ = problem_.empty() ? "" : all;
    if (problem_.empty()) mode_ = Mode::Busy;
}

void SongPage::paste() {  // a path, as Windows' "Copy as path" gives it
    char* c = SDL_GetClipboardText();
    std::string t = c ? c : "";
    SDL_free(c);
    if (mode_ == Mode::Name) return text(t.c_str());
    t.erase(std::remove_if(t.begin(), t.end(), [](char x) { return x == '"' || x == '\n' || x == '\r'; }), t.end());
    t = proto::slashes(t);
    if (wsl && t.size() > 2 && t[1] == ':') {
        t = "/mnt/" + std::string(1, (char)tolower((unsigned char)t[0])) + t.substr(2);
        std::replace(t.begin(), t.end(), '\\', '/');
    }
    if (isDir(t)) go(t);
    else if (t.find('/') != std::string::npos && (t[0] == '/' || t[1] == ':') && isDir(parent(t))) go(parent(t), base(t));
}

void SongPage::key(int k, bool shift) {
    dirty_ = true;
    if (mode_ == Mode::Busy) return;
    if (mode_ == Mode::Report) {
        const int last = std::max(0, (int)report_.size() - kReportRows);
        if (k == SDLK_UP) top_--;
        else if (k == SDLK_DOWN) top_++;
        else if (k == SDLK_PAGEUP) top_ -= kReportRows - 1;
        else if (k == SDLK_PAGEDOWN) top_ += kReportRows - 1;
        else if (k == SDLK_HOME) top_ = 0;
        else if (k == SDLK_END) top_ = last;
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_ESCAPE) return close();
        top_ = std::clamp(top_, 0, last);
        return;
    }
    if (mode_ == Mode::Name && k != SDLK_TAB && k != SDLK_RETURN && k != SDLK_KP_ENTER && k != SDLK_ESCAPE) {
        if (k == SDLK_BACKSPACE && !name_.empty()) name_.pop_back();
        return;  // characters come as text()
    }
    const int n = (int)rows_.size();
    switch (k) {
        case SDLK_UP: focus_ = kList, sel_--; break;
        case SDLK_DOWN: focus_ = kList, sel_++; break;
        case SDLK_PAGEUP: focus_ = kList, sel_ -= kRows - 1; break;
        case SDLK_PAGEDOWN: focus_ = kList, sel_ += kRows - 1; break;
        case SDLK_HOME: focus_ = kList, sel_ = 0; break;
        case SDLK_END: focus_ = kList, sel_ = n - 1; break;
        case SDLK_TAB: {  // the list, then the buttons as drawn
            std::vector<int> ids = {kList};
            for (const auto& b : buttons_) ids.push_back(b.id);
            const size_t c = ids.size(), at = (size_t)(std::find(ids.begin(), ids.end(), focus_) - ids.begin()) % c;
            focus_ = ids[(at + (shift ? c - 1 : 1)) % c];
            return;
        }
        case SDLK_RETURN: case SDLK_KP_ENTER: return enter();
        case SDLK_SPACE:
            if (mode_ != Mode::Song || focus_ != kList) return;
            mark();
            sel_++;
            break;
        case SDLK_BACKSPACE:
            if (dir_ != "/") go(parent(dir_), base(dir_));
            return;
        case SDLK_ESCAPE: return leave();
        default:
            if (k < 128 && isalnum(k)) {  // the next name that starts with it
                focus_ = kList;
                for (int i = 1; i <= n; i++) {
                    const int j = (sel_ + i) % n;
                    if (tolower((unsigned char)rows_[(size_t)j].name[0]) != tolower(k)) continue;
                    sel_ = j;
                    break;
                }
            }
    }
    sel_ = std::clamp(sel_, 0, std::max(0, n - 1));
}

void SongPage::done(const SongJob::Result& r) {
    dirty_ = true;
    const bool made = making_;
    making_ = false;
    if (r.ok && made) {  // on to what goes in it
        import_ = true, project_ = r.project;
        list();
        note_ = song_ + " is open, and empty. Pick its songs: Space marks them in the order you want, Enter adds them. Esc: later (Ctrl+I).";
        if (win_) SDL_SetWindowTitle(win_, "Import Tidal song");
        return;
    }
    if (!r.ok) {  // back to where it was asked, with the reason
        mode_ = made ? Mode::Name : Mode::Song;
        fprintf(stderr, "%s\n", r.text.c_str());
        problem_.clear();
        std::istringstream ls(r.text);
        std::string w;
        while (ls >> w) problem_ += (problem_.empty() ? "" : " ") + w;
        return;
    }
    mode_ = Mode::Report;
    top_ = 0;
    report_.clear();
    std::string t;
    if (!readText(r.report, t)) t = r.text;
    std::istringstream ls(t);
    std::string l;
    const size_t cols = (size_t)(752 / (textWidth(14, "MMMMMMMMMM") / 10));
    while (std::getline(ls, l)) {
        const size_t in = std::min<size_t>(l.find_first_not_of(' ') == std::string::npos ? 0 : l.find_first_not_of(' '), 20);
        while (l.size() > cols) {  // wrapped at a space, under its own start
            size_t at = l.rfind(' ', cols);
            if (at == std::string::npos || at <= in) at = cols;
            report_.push_back(l.substr(0, at));
            l = std::string(in, ' ') + l.substr(l[at] == ' ' ? at + 1 : at);
        }
        report_.push_back(l);
    }
}

bool SongPage::event(const SDL_Event& e) {
    if (!win_) return false;
    const uint32_t id = SDL_GetWindowID(win_);
    switch (e.type) {
        case SDL_WINDOWEVENT:
            if (e.window.windowID != id) return false;
            dirty_ = true;
            if (e.window.event == SDL_WINDOWEVENT_CLOSE) close();
            return true;
        case SDL_MOUSEBUTTONDOWN: {
            if (e.button.windowID != id) return false;
            if (e.button.button != SDL_BUTTON_LEFT || mode_ == Mode::Busy || mode_ == Mode::Report) return true;
            dirty_ = true;
            int w, h;
            SDL_GetWindowSize(win_, &w, &h);
            const float s = std::min(w / kPageW, h / kPageH), x = e.button.x / s, y = e.button.y / s;
            for (const auto& b : buttons_)
                if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + 26) return press(b.id), true;
            if (mode_ == Mode::Name) return true;
            const int row = (int)((y - kListTop) / kRowH);
            if (y < kListTop || row >= kRows || top_ + row >= (int)rows_.size()) return true;
            const bool again = sel_ == top_ + row && focus_ == kList && e.button.clicks > 1;
            sel_ = top_ + row, focus_ = kList;
            if (mode_ == Mode::Song && (SDL_GetModState() & KMOD_CTRL)) mark();
            else if (again) enter();
            return true;
        }
        case SDL_MOUSEBUTTONUP: return e.button.windowID == id;
        case SDL_MOUSEMOTION: return e.motion.windowID == id;
        case SDL_MOUSEWHEEL:
            if (e.wheel.windowID != id) return false;
            for (int i = 0; i < 3; i++) key(e.wheel.y > 0 ? SDLK_UP : SDLK_DOWN);
            return true;
        case SDL_KEYUP: return e.key.windowID == id;
        case SDL_TEXTINPUT:
            if (e.text.windowID != id) return false;
            text(e.text.text);
            return true;
        case SDL_DROPFILE: return false;
        case SDL_KEYDOWN:
            if (e.key.windowID != id) return false;
            dirty_ = true;
            if (e.key.keysym.mod & KMOD_CTRL) {
                if (e.key.keysym.sym == SDLK_v && mode_ != Mode::Busy && mode_ != Mode::Report) paste();
            } else {
                key(e.key.keysym.sym, e.key.keysym.mod & KMOD_SHIFT);
            }
            return true;
        default: return false;
    }
}

void SongPage::draw(Image& im, int w, int h) {
    im.w = w, im.h = h;
    im.px.assign((size_t)w * h, kProjectorBg);
    buttons_.clear();
    const float s = std::min(w / kPageW, h / kPageH);
    auto text = [&](float x, float y, const std::string& t, uint32_t c, float size = 15) { paintText(im, x * s, y * s, size * s, t, c); };
    auto button = [&](int id, float x, float y, float bw, const std::string& t) {
        buttons_.push_back({x, y, bw, id});
        if (focus_ == id) paintRect(im, (x - 2) * s, (y - 2) * s, (bw + 4) * s, 30 * s, kFocus);
        paintRect(im, x * s, y * s, bw * s, 26 * s, kPanel);
        text(x + (bw - textWidth(15 * s, t) / s) / 2, y + 3, t, kText);
    };
    auto foot = [&](const std::string& t, uint32_t c) {  // two lines at most
        std::string l = t;
        std::replace(l.begin(), l.end(), '\n', ' ');
        const size_t cut = l.size() > 88 ? l.rfind(' ', 88) : std::string::npos;
        text(24, 582, cut == std::string::npos ? l.substr(0, 88) : l.substr(0, cut), c, 14);
        if (cut != std::string::npos) text(24, 604, l.size() - cut > 89 ? l.substr(cut + 1, 86) + ".." : l.substr(cut + 1), c, 14);
    };

    if (mode_ == Mode::Report || mode_ == Mode::Busy) {
        text(24, 18, (mode_ == Mode::Report ? "Converted: " : making_ ? "Making " : "Converting ") + song_, kText, 22);
        if (mode_ == Mode::Busy && making_) return;
        if (mode_ == Mode::Busy) return text(24, 60, "Reading the song and its samples, and comparing every note.", kDim);
        for (int i = 0; i < kReportRows && top_ + i < (int)report_.size(); i++) text(24, 60 + i * kRowH, report_[(size_t)(top_ + i)], kText, 14);
        return foot("Up / Down: read on. Enter: close. The project keeps this text.", kDim);
    }

    if (mode_ == Mode::Name) {
        text(24, 18, "New empty project", kText, 22);
        text(24, 78, "Name", kDim);
        if (focus_ == kList) paintRect(im, 128 * s, 70 * s, 464 * s, 34 * s, kFocus);
        paintRect(im, 130 * s, 72 * s, 460 * s, 30 * s, kPanel);
        text(140, 78, name_, kText);
        if (focus_ == kList) paintRect(im, 140 * s + textWidth(15 * s, name_) + 1, 77 * s, 2 * s, 20 * s, kText);
        button(kCreate, 610, 74, 166, "Create");
        text(24, 124, "Goes in", kDim);
        text(130, 124, fitted(15, shown(projectsFolder()), 540), kText);
        button(kProjects, 690, 120, 86, "Change");
        text(24, 174, "Then you pick the songs for it. The first one becomes page 1.", kDim);
        return foot(problem_.empty() ? "Enter: make it. Tab: the buttons. Esc: close." : problem_, problem_.empty() ? kDim : kErr);
    }
    const bool folder = mode_ != Mode::Song;
    text(24, 18, mode_ == Mode::Samples ? "Pick a folder that holds sample folders" : mode_ == Mode::Projects ? "Pick where new projects go"
                 : import_ ? "Import Tidal songs as new pages" : "Open a Tidal song as a new project", kText, 22);
    if (!folder) {
        text(24, 58, "Samples", kDim);
        float y = 54;
        for (size_t i = 0; i < set.samples.size() && i < kMostSamples; i++, y += 30) {
            text(130, y + 4, fitted(15, shown(set.samples[i]), 560), isDir(set.samples[i]) ? kText : kErr);
            button(kRemove + (int)i, 740, y, 36, "x");
        }
        if (set.samples.size() < kMostSamples) button(kAddSamples, 130, y, 160, "Add a folder");
        text(24, 174, import_ ? "Project" : "Goes in", kDim);
        text(130, 174, fitted(15, shown(import_ ? project_ : projectsFolder()), 540), kText);
        if (!import_) button(kProjects, 690, 170, 86, "Change"), button(kNew, 596, 16, 180, "Empty project");
    } else {
        button(kHere, 24, 58, 200, "Use this folder");
        text(240, 61, "Tab, then Enter", kDim);
    }
    text(24, 208, fitted(15, shown(dir_), 750), kFolder);
    top_ = std::clamp(top_, std::max(0, sel_ - kRows + 1), sel_);
    for (int i = 0; i < kRows && top_ + i < (int)rows_.size(); i++) {
        const Row& r = rows_[(size_t)(top_ + i)];
        const float y = kListTop + i * kRowH;
        if (top_ + i == sel_) paintRect(im, 20 * s, y * s, 760 * s, kRowH * s, focus_ == kList ? kSel : kPanel);
        const auto at = r.folder ? marked_.end() : std::find(marked_.begin(), marked_.end(), joined(dir_, r.name));
        if (at != marked_.end()) text(28, y + 1, std::to_string(at - marked_.begin() + 1), kFocus);
        text(folder ? 28 : 56, y + 1, r.name + (r.folder && r.name != ".." ? "/" : ""), r.folder ? kFolder : kText);
    }
    if (!problem_.empty()) foot(problem_, kErr);
    else if (!marked_.empty() && !folder) foot("Enter: " + std::string(marked_.size() > 1 ? "these " + std::to_string(marked_.size()) + " songs" : "the marked song") + (import_ ? ", added in this order." : marked_.size() > 1 ? ", as one project in this order." : ".") + " Space: mark, or not any more. Esc: close.", kDim);
    else if (!note_.empty() && !folder) foot(note_, kText);
    else foot(folder ? "Enter: into a folder. Backspace: up. Ctrl+V: a path you copied. Esc: back."
                     : "Enter: this song. Space: mark several, in order. Backspace: up a folder. Tab: the buttons. Ctrl+V: a copied path. Esc: close.", kDim);
}

void SongPage::update() {
    if (!win_ || !dirty_) return;
    dirty_ = false;
    int w, h;
    SDL_GetRendererOutputSize(ren_, &w, &h);
    if (w < 100 || h < 80) return;
    if (!tex_ || w != texW_ || h != texH_) {
        if (tex_) SDL_DestroyTexture(tex_);
        tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        texW_ = w, texH_ = h;
    }
    draw(img_, w, h);
    SDL_UpdateTexture(tex_, nullptr, img_.px.data(), w * 4);
    SDL_RenderCopy(ren_, tex_, nullptr, nullptr);
    SDL_RenderPresent(ren_);
}

}  // namespace desk
