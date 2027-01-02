// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Tracker Cycles desktop: the Tracker Cycles editor on a PC keyboard,
// playing on SuperDirt with our own engine (as on the Tracker) or real Tidal
// (GHCi). Plan: apps/desktop/PLAN.md.
//
//   tidal-desktop [options] [file.tidal | project folder]
//     A Tracker project's folder, or the project.mt in it: its pages, lets
//     and instruments. Save writes back what you changed, nothing else.
//     --pti FILE|FOLDER           .pti instruments to play with a .tidal file
//                                 (repeat for more)
//     --tidal FOLDER              the card's /Tidal folder, for its MIDI devices
//                                 and templates (default: beside the project,
//                                 as on the card)
//     --mirror FOLDER             where SuperCollider's copies of the
//                                 instruments go (default: the settings folder;
//                                 on Windows and in WSL %LOCALAPPDATA%\\TrackerCycles)
//     --backend engine|tidal|print|none   where evaluated code goes (default
//                                 engine: our engine -> SuperDirt OSC; tidal =
//                                 real Tidal in GHCi, also called ghci)
//     --superdirt HOST[:PORT]     SuperDirt's address (default: in WSL the
//                                 Windows host, else 127.0.0.1; port 57120)
//     --ghci CMD                  ghci executable (default ghci)
//     --boot FILE                 GHCi boot script to use as is (default:
//                                 the built-in one with --superdirt filled in)
//     --keymap FILE|default       keymap file (default: the built-in iso-uk)
//     --keyboard us|os            us: characters by a US keyboard's keys, whatever
//                                 layout Windows / Linux is set to; os: the
//                                 system's layout (default). Remembered.
//     --chord-ms N                chord window for pads (default 40, 0 = off)
//     --no-panel                  window: the screen only, no mock panel
//     --instruments FILE          instrument slots for the pads (one name a line)
//     --keys "TOKENS"             headless: key events, e.g. "F3 shift+F3
//                                 ctrl+L down:Left_Alt 1 up:Left_Alt +200 Q"
//                                 KEY = press + release; down:KEY / up:KEY;
//                                 +MS = advance the clock (tokens without
//                                 one happen at the same time); text:ABC = typed
//                                 text (%20 = space); print (file), msg (status line),
//                                 last (what the last key did), menulist,
//                                 shot:FILE.png, wait:MS (real time),
//                                 log (backend output)
//     --shot FILE.png             screenshot (with the panel) after --keys
//     --samples FOLDER            for Tidal songs (Ctrl+N opens one as a new project,
//                                 Ctrl+I adds one to this project): a folder of
//                                 sample folders (repeat for more; kept once set
//                                 on their page)
//                                 (Ctrl+Shift+N: an empty project to add them to)
//     --songs FOLDER, --projects FOLDER   where the songs are, where new projects go
//   For the audience (docs/tidal_mirror.md), together or alone, of what the
//   app plays, or of what a Tracker on a USB cable does:
//     --tracker                   a Tracker on USB instead of the editor: a page
//                                 with its state and what to start
//     --tracker-port PORT         its port (COM5, /dev/ttyACM0), if it isn't found
//     --projector                 open the projector view at once (Ctrl+Shift+E:
//                                 the page); --tracker --no-projector: no window
//     --osc [HOST:]PORT           notes, clock, code ... as OSC, for visuals
//                                 (default host: this PC, in WSL the Windows side)
//     --osc-delay MS              send notes and clock later (or earlier: -50)
//     --light-early MS            light the steps before the note (default 30)
//     --spout                     the view as a Spout sender (Windows, WSL)
//     --spout-size WxH            (default 1920x1080)
//     --spout-name NAME           (default "Tracker Cycles")
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "backend.h"
#include "controls.h"
#include "editor.h"
#include "engine_backend.h"
#include "fb.h"
#include "input.h"
#include "keymap.h"
#include "midi_ident.h"
#include "mirror.h"
#include "os.h"
#include "output.h"
#include "panel.h"
#include "project.h"
#include "render.h"
#include "show_page.h"
#include "song_page.h"
#include "templates.h"
#include "tracker_port.h"
#include "view.h"
#include "visuals.h"

using namespace proto;
using namespace desk;

namespace desk {
extern const char* const kBootTemplate;  // tidal/proto/boot.ghci, compiled in
extern const char* const kTrackerScd;    // supercollider/tracker.scd, compiled in
}

namespace {

#ifdef _WIN32
const char* const kConverter = "tidal2tracker.exe";
#else
const char* const kConverter = "tidal2tracker";
#endif

const Keymap* gKeymap = nullptr;
const KeyInput* gInput = nullptr;
std::string panelHint(const tc::Editor& ed, tc::Control c, bool shift) {
    // while the character keys type code they aren't the pads (nor Space Play)
    if (gInput && gInput->typing && !ed.performOpen() && (tc::isPad(c) || (c == tc::Control::Play && !shift)))
        return tc::isPad(c) ? "" : "Ctrl+Enter";
    return gKeymap->hint(c, shift);
}

// The project's (or --pti) instruments: the pads' names, the mirror for
// SuperCollider, and both again when a .pti changes.
struct Sounds {
    Instruments ins;
    std::unique_ptr<desk::Mirror> mirror;
    std::unique_ptr<SuperColliderLink> link;
    std::string scFolder;   // the mirror as SuperCollider sees it
    std::string scdPath;    // tracker.scd, as SuperCollider sees it
    ProjectOutput* project = nullptr;
    double checked = 0;

    bool update(tc::Editor& ed, std::string& err) {
        for (int i = 0; i < tc::kBankSounds; i++) ed.setInstrument(i, "");
        std::vector<std::string> names;
        for (const auto& in : ins.list) {
            if (!in.error.empty()) continue;
            ed.setInstrument(in.slot, in.pti.token.c_str());
            names.push_back(in.pti.token);
        }
        if (appBackend()) appBackend()->exclusive([&] { appBackend()->instruments = names; });
        if (!mirror || !mirror->update(ins, err)) return !mirror;
        if (link) link->load(scFolder);
        return true;
    }
    // true: something to redraw
    bool poll(tc::Editor& ed) {
        const double now = steadySeconds();
        bool news = false;
        auto say = [&](const std::string& m, bool error) {
            ed.showMessage(tc::Label(m.c_str()), error);
            news = true;
        };
        if (project) {
            const std::string m = project->takeMissing();
            if (!m.empty()) say("not an instrument of this project: " + m, true);
        }
        if (now - checked >= 2) {
            checked = now;
            std::string err;
            if (ins.refresh()) {
                if (update(ed, err)) say("instruments changed: loading them again", false);
                else say(err, true);
            }
        }
        if (link) switch (link->poll(now)) {
            case SuperColliderLink::News::Loaded:
                say("SuperCollider has " + std::to_string(link->count) + (link->count == 1 ? " instrument" : " instruments"), false);
                break;
            case SuperColliderLink::News::Silent:
                say("no instruments in SuperCollider yet: run tracker.scd there", true);
                fprintf(stderr, "SuperCollider hasn't loaded the instruments yet. With SuperDirt running, run this line in it:\n  \"%s\".load\n",
                        scdPath.c_str());
                break;
            default: break;
        }
        return news;
    }
};
Sounds gSounds;

// What others see (show_page.h), and the editor's own stream for it (not with --tracker)
Shows gShows;

// A plain .tidal file. Save as it was; with `dry` it only looks for changes
class FileOutput : public BackendOutput {
public:
    explicit FileOutput(Backend* b) : BackendOutput(b) {}
    bool dry = false, unsaved = false;
    void saved(const tc::Program& p) { saved_ = textOf(p); }
    bool save(const tc::Program& p, tc::Label& msg) override {
        unsaved = textOf(p) != saved_;
        if (dry) return true;
        if (!BackendOutput::save(p, msg)) return false;
        saved(p);
        return true;
    }
private:
    std::string saved_;
    static std::string textOf(const tc::Program& p) {
        std::vector<char> b(65536);
        tc::Renderer r(b.data(), (int)b.size());
        return std::string(b.data(), (size_t)r.file(p));
    }
};
std::unique_ptr<AppMirror> gAppMirror;
BackendOutput* gOutput = nullptr;
int gCols = 0;

void updateShows(tc::Editor& ed) {
    if (!gShows.visuals) return;
    if (!gAppMirror) {
        gAppMirror.reset(new AppMirror(ed, *gShows.visuals, gCols));
        if (gOutput) gOutput->mirror = &gAppMirror->mirror;
    }
    gAppMirror->update(steadySeconds());
    gShows.update("Showing what this app plays", true);
}

bool shotOf(const Image& im, const std::string& path) {
    Framebuffer fb(im.w, im.h);
    fb.px = im.px;
    return fb.savePng(path.c_str());
}
bool projectorShot(const std::string& path) {
    Image im;
    drawProjector(gShows.frame, 1920, 1080, kProjectorBg, "", im);
    return shotOf(im, path);
}

bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool runningInWsl() {
#ifdef _WIN32
    return false;
#endif
    if (getenv("WSL_DISTRO_NAME")) return true;
    std::string v;
    return readFile("/proc/version", v) && (v.find("microsoft") != std::string::npos ||
                                            v.find("Microsoft") != std::string::npos);
}

// C:\Music\Song -> /mnt/c/Music/Song (in WSL)
std::string fromWindows(const std::string& path) {
    if (path.size() < 3 || !isalpha((unsigned char)path[0]) || path[1] != ':' || !strchr("\\/", path[2])) return path;
    std::string l = "/mnt/";
    l += (char)tolower((unsigned char)path[0]);
    for (char c : path.substr(2)) l += c == '\\' ? '/' : c;
    return l;
}

// A new .tidal file is made by the first save; anything else has to be there.
bool canOpen(const std::string& path) {
    if (access(path.c_str(), F_OK) == 0) return true;
    if (path.size() < 6 || strcasecmp(path.c_str() + path.size() - 6, ".tidal")) return false;
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos || isDir(path.substr(0, slash + 1));
}

// The default route's gateway (in WSL's NAT mode: the Windows host).
std::string defaultGateway() {
    std::ifstream f("/proc/net/route");
    std::string line;
    std::getline(f, line);  // header
    while (std::getline(f, line)) {
        char iface[64];
        unsigned dest, gw;
        if (sscanf(line.c_str(), "%63s %x %x", iface, &dest, &gw) == 3 && dest == 0 && gw) {
            char buf[32];
            snprintf(buf, sizeof buf, "%u.%u.%u.%u", gw & 255, (gw >> 8) & 255, (gw >> 16) & 255, gw >> 24);
            return buf;
        }
    }
    return "";
}

std::string autoSuperDirtHost() {
    if (!runningInWsl()) return "127.0.0.1";
    std::string mode;
    if (FILE* p = popen("wslinfo --networking-mode 2>/dev/null", "r")) {
        char buf[64] = {};
        if (fgets(buf, sizeof buf, p)) mode = buf;
        pclose(p);
    }
    if (mode.find("mirrored") != std::string::npos) return "127.0.0.1";
    const std::string gw = defaultGateway();
    return gw.empty() ? "127.0.0.1" : gw;
}

// The built-in boot script with SuperDirt's address filled in.
std::string bootScript(const std::string& host, int port) {
    std::string s = kBootTemplate;
    const std::string a = "oAddress = \"127.0.0.1\"", p = "oPort = 57120";
    size_t at = s.find(a);
    if (at != std::string::npos) s.replace(at, a.size(), "oAddress = \"" + host + "\"");
    at = s.find(p);
    if (at != std::string::npos) s.replace(at, p.size(), "oPort = " + std::to_string(port));
    return s;
}

// Settings / generated files: SDL's per-user folder
// (~/.local/share/CyopStudio/TrackerCycles/, %APPDATA%\CyopStudio\TrackerCycles\).
std::string prefDir() {
    char* p = SDL_GetPrefPath("CyopStudio", "TrackerCycles");
    std::string s = p ? p : "./";
    SDL_free(p);
    return proto::slashes(s);
}

#ifdef _WIN32
// A Windows program without a console: what it says goes to the prompt or pipe
// it was started from, else to a file, and why it can't start into a box too.
std::string gLog;
bool usable(DWORD which) {
    HANDLE h = GetStdHandle(which);
    return h && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN;
}
void openLog() {
    const bool out = usable(STD_OUTPUT_HANDLE), err = usable(STD_ERROR_HANDLE);
    if (out) _setmode(1, _O_BINARY);
    if (err) _setmode(2, _O_BINARY);
    if (out || err) return;
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
        return;
    }
    const std::string dir = proto::knownFolder(false) + "/TrackerCycles";
    makeDirs(dir);
    if (freopen((dir + "/log.txt").c_str(), "w", stderr)) gLog = dir + "/log.txt";
    setvbuf(stderr, nullptr, _IONBF, 0);
}
void showWhy() {
    std::string t;
    fflush(stderr);
    if (gLog.empty() || !readFile(gLog, t)) return;
    if (t.size() > 1500) t = t.substr(t.size() - 1500);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Tracker Cycles can't start", t.c_str(), nullptr);
}

// Started without a file: Documents/Tracker Cycles/work.tidal, at first our example
std::string workFile() {
    const std::string docs = proto::knownFolder(true), dir = docs + "/Tracker Cycles", f = dir + "/work.tidal";
    if (docs.empty() || !makeDirs(dir)) return "";
    std::string text;
    char* base = SDL_GetBasePath();
    if (access(f.c_str(), F_OK) != 0 && base && readFile(proto::slashes(base) + "example.tidal", text)) writeText(f, text);
    SDL_free(base);
    return f;
}
#endif

uint8_t modsOf(SDL_Keymod m) {
    uint8_t r = 0;
    if ((m & KMOD_CTRL) && !(m & KMOD_RALT)) r |= kModCtrl;  // AltGr comes as Ctrl + right Alt on Windows
    if (m & KMOD_LALT) r |= kModAlt;  // right Alt is AltGr on UK / EU layouts
    if (m & KMOD_SHIFT) r |= kModShift;
    return r;
}

// "ctrl+shift+F3" / "Left_Alt" -> scancode + mods
bool parseKeyToken(std::string t, int& sc, uint8_t& mods) {
    mods = 0;
    for (;;) {
        if (!strncasecmp(t.c_str(), "ctrl+", 5)) mods |= kModCtrl, t = t.substr(5);
        else if (!strncasecmp(t.c_str(), "alt+", 4)) mods |= kModAlt, t = t.substr(4);
        else if (!strncasecmp(t.c_str(), "shift+", 6)) mods |= kModShift, t = t.substr(6);
        else break;
    }
    for (char& c : t)
        if (c == '_') c = ' ';
    sc = scancodeFromName(t);
    return sc != SDL_SCANCODE_UNKNOWN;
}

const std::vector<std::string> kLegend = {
    "Button: name / function / key / purple = with Shift",
    "Shift is Shift everywhere (Shift+F3 = Shift+Screen 3)",
    "Type code: Tab takes the suggestion, Ctrl+Enter plays",
    "Shift+arrows: select / change the value. Ctrl+Space: what fits",
    "Ctrl+Shift+Space: the 4 key rows are pads",
    "Alt held = Pattern: Alt+pad mutes, Shift+Alt = hush",
    "Tab / Shift+Tab: next / prev slot. Ctrl+Q quits",
};

bool writeShot(const tc::Editor& ed, Framebuffer& screen, const std::string& path, const KeyInput& in) {
    drawEditor(ed, screen);
    std::unique_ptr<Framebuffer> panel(new Framebuffer(kPanelW, kPanelH));
    PanelState st;
    st.last = in.last;
    st.legend = kLegend;
    drawPanel(ed, screen, *panel, st);
    return panel->savePng(path.c_str());
}

// MIDI devices and templates: the card's shared ones (/Tidal), then the
// project's own, as on the Tracker (tidal_editor.cpp, loadIdentities)
bool gHaveShared = false;
std::string gShared;  // the /Tidal folder in use, "" = none
void loadShared(tc::Editor& ed, std::string shared, const std::string& project) {
    if (shared.empty() && !project.empty()) {  // on the card: /Tidal beside /Projects/.../<project>
        std::string d = project;
        for (int up = 0; up < 4 && shared.empty(); up++) {
            const size_t slash = d.find_last_of('/');
            if (slash == std::string::npos) break;
            d = d.substr(0, slash);
            const std::string t = findIn(d.empty() ? "/" : d, "Tidal");
            if (!t.empty() && (!findIn(d + "/" + t, "Midi").empty() || !findIn(d + "/" + t, "Templates.txt").empty() ||
                               !findIn(d + "/" + t, "Moves.txt").empty()))
                shared = d + "/" + t;
        }
    }
    gHaveShared = !shared.empty();
    gShared = shared;
    static tc::IdentitySet ids;
    static tc::TemplateSet tpl;
    static tc::MoveSet moves;
    static tc::Program scratch;
    ids.clear();
    moves.clear();
    tpl.clear();
    for (int own = 0; own < 2; own++) {
        const std::string& dir = own ? project : shared;
        if (dir.empty()) continue;
        const std::string midi = findIn(dir, "Midi"), t = findIn(dir, "Templates.txt"), mv = findIn(dir, "Moves.txt");
        std::string text;
        if (!midi.empty())
            for (const auto& n : listDir(dir + "/" + midi)) {
                const std::string path = dir + "/" + midi + "/" + n;
                tc::IdentError err;
                if (n.size() < 5 || strcasecmp(n.c_str() + n.size() - 4, ".txt") || !readText(path, text)) continue;
                if (!ids.load(text.data(), (int)text.size(), err, own != 0))
                    fprintf(stderr, "%s:%d: %s\n", path.c_str(), err.line, err.msg);
            }
        tc::TemplateError te;
        if (!t.empty() && readText(dir + "/" + t, text) && !tpl.load(text.data(), (int)text.size(), te, own != 0))
            fprintf(stderr, "%s/%s:%d: %s\n", dir.c_str(), t.c_str(), te.line, te.msg);
        if (!mv.empty() && readText(dir + "/" + mv, text) && !moves.load(text.data(), (int)text.size(), te, scratch))
            fprintf(stderr, "%s/%s:%d: %s\n", dir.c_str(), mv.c_str(), te.line, te.msg);
    }
    ids.registerParams();  // names the code may use: before it is parsed
    for (int i = 0; i < tc::kInstrumentSlots; i++) ed.setMidiIdentity(i, i < ids.count() ? ids.at(i).name : "");
    ed.setIdentities(&ids);
    if (appBackend()) appBackend()->setIdentities(&ids);
    ed.setTemplates(&tpl);
    ed.setMoves(&moves);
}

// ---- projects --------------------------------------------------------------------

struct App {
    tc::Editor* ed = nullptr;
    ProjectOutput* project = nullptr;
    FileOutput* file = nullptr;
    bool isProject = false;
    std::string path;  // the open file, or the project's folder
    std::string tidalDir, mirrorDir, host, converter;
    int port = 0;
    bool wsl = false, link = false;
} gApp;

SongPage gSongs;
SongJob gSongJob;
SDL_Window* gWindow = nullptr;

// The pads' names, and the copy for SuperCollider
void startSounds(const std::string& from) {
    std::string err;
    gSounds.mirror.reset();
    if (!gApp.mirrorDir.empty()) {
        gSounds.mirror.reset(new desk::Mirror(gApp.mirrorDir, from.substr(from.find_last_of('/') + 1), from));
        gSounds.scFolder = superColliderPath(gSounds.mirror->dir(), gApp.wsl);
        if (gApp.link && !gSounds.link) gSounds.link.reset(new SuperColliderLink(gApp.host, gApp.port));
    }
    if (!gSounds.update(*gApp.ed, err)) fprintf(stderr, "%s\n", err.c_str());
    fprintf(stderr, "%s\n", gSounds.ins.report().c_str());
    for (const auto& p : gSounds.ins.problems()) fprintf(stderr, "%s\n", p.c_str());
}

// Another project, or this one again after an import: what plays stops
bool switchProject(const std::string& dir, int page, std::string& err) {
    tc::Editor& ed = *gApp.ed;
    ed.act(tc::Action::Hush);
    if (!gApp.project->open(dir, err)) return false;
    if (!gApp.isProject) {
        gApp.isProject = true;
        gApp.project->mirror = gApp.file->mirror;
        ed.setOutput(gApp.project);
        gOutput = gApp.project;
        if (!ed.trackerMode()) ed.act(tc::Action::ToggleTrackerMode);
    }
    gApp.path = gApp.project->dir();
    gSounds.ins = Instruments();
    gSounds.ins.addProject(gApp.path);
    gApp.project->instruments = &gSounds.ins;
    gSounds.project = gApp.project;
    startSounds(gApp.path);
    if (appBackend()) appBackend()->setIdentities(nullptr);  // (loadShared fills the same set again)
    loadShared(ed, gApp.tidalDir, gApp.path);
    tc::Label e;
    if (!ed.loadProject(e)) return err = e.c_str(), false;
    if (page > 1) ed.gotoPage(page - 1);
    if (gWindow) SDL_SetWindowTitle(gWindow, ("Tracker Cycles - " + gApp.path).c_str());
    return true;
}

// ---- Tidal songs (song_page.h) -----------------------------------------------------

// Saves what isn't saved, once the page has said so. "" or what it says
std::string saveFirst(bool sure) {
    tc::Editor& ed = *gApp.ed;
    if (ed.menuOpen()) ed.act(tc::Action::Cancel);
    bool& dry = gApp.isProject ? gApp.project->dry : gApp.file->dry;
    bool& unsaved = gApp.isProject ? gApp.project->unsaved : gApp.file->unsaved;
    dry = true, unsaved = false;
    ed.act(tc::Action::Save);
    dry = false;
    if (ed.messageIsError()) return std::string("The open code can't be saved: ") + ed.message().c_str();
    if (!unsaved) return "";
    if (!sure) return "The open code has changes that aren't saved. Enter again saves them and goes on.";
    ed.act(tc::Action::Save);
    return ed.messageIsError() ? std::string("The open code isn't saved: ") + ed.message().c_str() : "";
}

std::string startEmpty(const std::string& name, bool again) {
    if (gSongJob.running()) return "Still converting the last one.";
    const std::string bad = saveFirst(again);
    if (!bad.empty()) return bad;
    if (!makeDirs(gSongs.set.projects)) return "Can't make the folder " + gSongs.set.projects;
    return gSongJob.startEmpty(gApp.converter, name, gSongs.set) ? "" : "Can't start " + gApp.converter;
}

std::string startSong(const std::vector<std::string>& songs, bool import, bool again) {
    if (gSongJob.running()) return "Still converting the last one.";
    if (import && !gApp.isProject) return "No project is open.";
    std::string bad = saveFirst(again);
    bool sounds = false;
    for (const auto& d : gSongs.set.samples) sounds |= isDir(d);
    if (!sounds && !again) bad = "No sample folder is set, so the project gets no instruments: use \"Add a folder\". " + (bad.empty() ? "Enter again goes on without." : bad);
    if (!bad.empty()) return bad;
    if (!import && !makeDirs(gSongs.set.projects)) return "Can't make the folder " + gSongs.set.projects;
    std::string card = gShared;  // of the open project
    if (!import) {
        card = gApp.tidalDir;
        std::string d = gSongs.set.projects;  // beside where the new one goes, as loadShared looks
        for (int up = 0; up < 4 && card.empty() && !d.empty(); up++) {
            const std::string t = findIn(d, "Tidal");
            if (!t.empty() && !findIn(d + "/" + t, "Midi").empty()) card = d + "/" + t;
            d = d.substr(0, d.find_last_of('/'));
        }
    }
    if (!gSongJob.start(gApp.converter, songs, gSongs.set, import ? gApp.path : "", card)) return "Can't start " + gApp.converter;
    return "";
}

// true: the project changed
bool pollSong() {
    SongJob::Result r;
    if (!gSongJob.poll(r)) return false;
    std::string err;
    if (r.ok && !switchProject(r.project, r.page, err)) {
        r.ok = false;
        r.text = r.project + " doesn't open: " + err;
    }
    gSongs.done(r);
    const size_t silent = r.text.find("  silent, ");
    if (r.ok && silent != std::string::npos) r.text = r.text.substr(silent + 2);
    gApp.ed->showMessage(tc::Label(r.ok ? ((r.report.empty() ? "new project: " : "converted: ") + r.text.substr(0, r.text.find('\n'))).c_str() : r.text.c_str()), !r.ok);
    return true;
}

bool runKeys(tc::Editor& ed, KeyInput& in, Framebuffer& screen, const std::string& keys) {
    std::istringstream ss(keys);
    std::string tok;
    uint32_t ms = 1000;
    while (ss >> tok) {
        if (tok[0] == '+' && tok.size() > 1 && isdigit((unsigned char)tok[1])) {
            ms += (uint32_t)atoi(tok.c_str() + 1);
            continue;
        }
        if (tok == "print") {
            static char text[65536];
            ed.fileText(text, sizeof text);
            fputs(text, stdout);
        } else if (tok == "msg") {
            printf("msg: %s%s\n", ed.messageIsError() ? "ERROR " : "", ed.message().c_str());
        } else if (tok == "text") {  // the line being edited: | the cursor, { } what is selected or held
            int held = -1, mate = -1;
            const int a = std::min(ed.textAnchor(), ed.textCaret()), b = std::max(ed.textAnchor(), ed.textCaret());
            ed.textHeld(held, mate);
            std::string t;
            for (int i = 0; ed.textShown() && i <= ed.textSize(); i++) {
                if (i == b && b > a) t += '}';
                if (held >= 0 ? i == held : i == a && b > a) t += '{';
                if (held < 0 && a == b && i == a) t += '|';
                if (i < ed.textSize()) t += ed.text()[i];
                if (i == held) t += '}';
            }
            printf("text: %s\n", t.c_str());
        } else if (tok == "last") {
            printf("last: %s\n", in.last.c_str());
        } else if (tok == "menulist") {
            if (!ed.menuOpen()) {
                printf("menu: (closed)\n");
            } else {
                printf("menu %s:", ed.menuTitle().c_str());
                for (const auto& it : ed.menu()) printf(" [%s]", it.label.c_str());
                printf("\n");
            }
        } else if (tok.rfind("shot:", 0) == 0) {
            if (!writeShot(ed, screen, tok.substr(5), in)) fprintf(stderr, "can't write %s\n", tok.c_str() + 5);
        } else if (tok.rfind("projector:", 0) == 0) {
            gShows.start();
            updateShows(ed);
            if (!projectorShot(tok.substr(10))) fprintf(stderr, "can't write %s\n", tok.c_str() + 10);
        } else if (tok.rfind("page:", 0) == 0) {
            gShows.start();
            updateShows(ed);
            Image im;
            gShows.drawPage(im, 1200, 960, "Showing what this app plays", true);
            if (!shotOf(im, tok.substr(5))) fprintf(stderr, "can't write %s\n", tok.c_str() + 5);
        } else if (tok == "opensong" || tok == "importsong") {  // the page, without a window; songkey:Down its keys, songpage:FILE.png
            gSongs.open(tok == "importsong", gApp.isProject ? gApp.path : "", false);
        } else if (tok == "newproject") {
            gSongs.openNew(false);
        } else if (tok.rfind("songtext:", 0) == 0) {
            std::string t = tok.substr(9);
            for (size_t at; (at = t.find("%20")) != std::string::npos;) t.replace(at, 3, " ");
            gSongs.text(t.c_str());
        } else if (tok.rfind("songkey:", 0) == 0) {
            const int k = SDL_GetKeyFromName(tok.substr(8).c_str());
            if (k == SDLK_TAB) {  // its buttons are known once it is drawn
                Image im;
                gSongs.draw(im, 800, 640);
            }
            gSongs.key(k);
            while (gSongJob.running()) pollSong(), usleep(10000);
        } else if (tok.rfind("songpage:", 0) == 0) {
            Image im;
            gSongs.draw(im, 1600, 1280);
            if (!shotOf(im, tok.substr(9))) fprintf(stderr, "can't write %s\n", tok.c_str() + 9);
        } else if (tok == "log") {  // the backend's output (GHCi replies)
            if (appBackend())
                for (const auto& l : appBackend()->log) printf("| %s\n", l.c_str());
        } else if (tok.rfind("wait:", 0) == 0) {  // real time, polling the backend
            for (int t = 0; t < atoi(tok.c_str() + 5); t += 50) {
                if (appBackend()) appBackend()->poll();
                gSounds.poll(ed);
                ed.pollHighlights(steadySeconds());
                updateShows(ed);
                usleep(50000);
            }
        } else if (tok.rfind("text:", 0) == 0) {
            std::string t = tok.substr(5);
            for (size_t at; (at = t.find("%20")) != std::string::npos;) t.replace(at, 3, " ");
            in.text(t.c_str());
        } else {
            const bool down = tok.rfind("down:", 0) == 0, up = tok.rfind("up:", 0) == 0;
            const std::string k = down ? tok.substr(5) : up ? tok.substr(3) : tok;
            int sc;
            uint8_t mods;
            if (!parseKeyToken(k, sc, mods)) {
                fprintf(stderr, "unknown key token '%s'\n", tok.c_str());
                return false;
            }
            if (!up && !(in.usKeys && !(mods & (kModCtrl | kModAlt)) && in.usKey(sc, mods & kModShift, false)))
                in.keyDown(sc, mods, false, ms);
            if (!down) in.keyUp(sc, ms);
        }
        if (appBackend()) appBackend()->poll();
        gSounds.poll(ed);
        ed.textSync();
        updateShows(ed);
        fprintf(stderr, "%-14s | %s\n", tok.c_str(), in.last.c_str());
    }
    return true;
}

int runWindow(tc::Editor& ed, KeyInput& in, Framebuffer& screen, bool withPanel, const std::string& title) {
    SDL_SetHint(SDL_HINT_WINDOWS_NO_CLOSE_ON_ALT_F4, "1");  // Alt = Pattern: Alt+F4 must not quit
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    const int W = withPanel ? kPanelW : kW, H = withPanel ? kPanelH : kH;
    // the biggest size that fits the screen (the screen alone: whole multiples)
    double scale = 1;
    SDL_Rect usable;
    if (SDL_GetDisplayUsableBounds(0, &usable) == 0) {
        const double fit = std::min((usable.w - 40) / (double)W, (usable.h - 60) / (double)H);
        scale = withPanel ? std::max(0.5, std::min(fit, 1.5)) : std::max(1.0, (double)(int)fit);
    }
    SDL_Window* win = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       (int)(W * scale), (int)(H * scale), SDL_WINDOW_RESIZABLE);
    SDL_Renderer* ren = win ? SDL_CreateRenderer(win, -1, 0) : nullptr;
    if (ren) SDL_RenderSetLogicalSize(ren, W, H);
    SDL_Texture* tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, W, H)
                           : nullptr;
    if (!tex) {
        fprintf(stderr, "SDL window: %s\n", SDL_GetError());
        return 1;
    }
    gWindow = win;
    SDL_StopTextInput();  // on while typing, or on the keyboard screen
    bool textOn = false;
    std::unique_ptr<Framebuffer> panel(new Framebuffer(withPanel ? kPanelW : 1, withPanel ? kPanelH : 1));
    PanelState st;
    st.legend = kLegend;
    bool running = true, dirty = true, numpadText = false;
    in.onApp = [&](const std::string& app) {
        if (app == "quit") {
            running = false;
            return true;
        }
        if (app == "opensong" || app == "importsong")
            return gSongJob.running() || gSongs.open(app == "importsong", gApp.isProject ? gApp.path : "");
        if (app == "newproject") return gSongJob.running() || gSongs.openNew();
        if (app == "projector") return gShows.openPage("Tracker Cycles: projector, Spout, OSC", false);
        return false;  // settings, type: later milestones
    };
    while (running) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, 16)) {
            do {
                const bool kbd = ed.keyboardOpen();
                if (gShows.event(e) || gSongs.event(e)) continue;
                if (e.type == SDL_QUIT || (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE)) {
                    running = false;
                } else if (e.type == SDL_TEXTINPUT && in.typesText()) {
                    if (!in.usKeys && !numpadText) in.text(e.text.text);
                } else if (e.type == SDL_KEYDOWN) {
                    const SDL_Keysym& k = e.key.keysym;
                    const bool ctrl = k.mod & KMOD_CTRL;
                    numpadText = KeyInput::numpadKey(k.scancode);  // the numpad's characters are ours (keyDown)
                    if (in.usKeys && !ctrl && !(k.mod & KMOD_ALT) &&
                        in.usKey(k.scancode, k.mod & KMOD_SHIFT, k.mod & KMOD_CAPS)) {
                        // typed
                    } else if (kbd && !ctrl && k.sym < 128 && isprint((int)k.sym)) {
                        // typed text arrives as SDL_TEXTINPUT
                    } else if (kbd && (k.sym == SDLK_RETURN || k.sym == SDLK_KP_ENTER || k.sym == SDLK_ESCAPE)) {
                        const bool ok = k.sym != SDLK_ESCAPE;  // the keyboard screen's Screen 8 OK / Screen 7 Cancel
                        tc::press(ed, ok ? tc::Control::Screen7 : tc::Control::Screen6, false);
                        in.last = ok ? "key Enter -> OK" : "key Esc -> Cancel";
                    } else if (kbd && k.sym == SDLK_BACKSPACE) {
                        tc::press(ed, tc::Control::Delete, false);
                        in.last = "key Bksp -> Delete (backspace)";
                    } else {
                        in.keyDown(k.scancode, modsOf((SDL_Keymod)k.mod), e.key.repeat != 0, e.key.timestamp);
                    }
                } else if (e.type == SDL_KEYUP) {
                    in.keyUp(e.key.keysym.scancode, e.key.timestamp);
                } else if (e.type == SDL_MOUSEWHEEL) {
                    in.wheel(e.wheel.y, SDL_GetModState() & KMOD_SHIFT);
                } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && withPanel) {
                    tc::Control c;
                    if (panelHit(e.button.x, e.button.y, c) && c != tc::Control::Shift) {
                        const bool shift = SDL_GetModState() & KMOD_SHIFT;
                        const tc::Command cmd = tc::controlCommand(ed, c, shift);
                        if (in.onControl) in.onControl(c, shift, 1);
                        const bool did = tc::press(ed, c, shift);
                        if (in.onControl) in.onControl(c, shift, 0);
                        tc::release(ed, c);
                        in.last = std::string("click -> ") + (shift ? "Shift+" : "") + tc::ctlName(c) + " -> " +
                                  (did ? cmd.label.c_str() : "(nothing here)");
                    }
                } else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                    in.releaseAll();
                }
                dirty = true;
            } while (SDL_PollEvent(&e));
        }
        if ((in.typesText() || gSongs.typing()) != textOn) {
            textOn = !textOn;
            if (textOn) SDL_StartTextInput();
            else SDL_StopTextInput();
        }
        const tc::Control lit = SDL_GetTicks() - in.litAt < 180 ? in.lit : tc::Control::Count;
        const bool shiftNow = SDL_GetModState() & KMOD_SHIFT;
        if (lit != st.lit || shiftNow != st.shift || in.last != st.last) dirty = true;
        st.lit = lit;
        st.shift = shiftNow;
        st.last = in.last;
        if (appBackend()) {
            const size_t before = appBackend()->log.size();
            appBackend()->poll();
            if (appBackend()->log.size() != before) dirty = true;
        }
        if (gSounds.poll(ed) | pollSong()) dirty = true;
        gSongs.update();
        if (ed.pollHighlights(steadySeconds())) dirty = true;
        ed.textSync();
        updateShows(ed);
        if (dirty) {
            drawEditor(ed, screen, shiftNow);
            const Framebuffer* out = &screen;
            if (withPanel) {
                drawPanel(ed, screen, *panel, st);
                out = panel.get();
            }
            SDL_UpdateTexture(tex, nullptr, out->px.data(), out->w * 4);
            SDL_RenderClear(ren);
            SDL_RenderCopy(ren, tex, nullptr, nullptr);
            SDL_RenderPresent(ren);
            dirty = false;
        }
    }
    gShows.close();
    gSongs.close();
    gWindow = nullptr;
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    return 0;
}

// --tracker: no editor, the Tracker's own. window: with the page
int runTracker(const std::string& port, bool wsl, bool window, const std::string& shot) {
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
    if (window && !gShows.openPage("Tracker Cycles", true)) return 1;
    TrackerPort tracker(port, wsl, [](const uint8_t* d, int n) { gShows.visuals->push(d, n); }, [] { gShows.visuals->lost(); });
    const double from = steadySeconds();
    while (!gShows.quit) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, 5)) do {
            if (e.type == SDL_QUIT) return 0;
            // the projector's window: Esc puts it away
            if (!gShows.event(e) && e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) gShows.setProjector(false);
        } while (!gShows.quit && SDL_PollEvent(&e));
        const std::string waits = tracker.status();
        gShows.update(waits.empty() ? "The Tracker is connected" : waits, waits.empty());
        if (!shot.empty() && steadySeconds() - from > 2) return projectorShot(shot) ? 0 : 1;
    }
    return 0;
}

int run(int argc, char** argv) {
    std::string backendName = "engine", ghci = "ghci", boot, superdirt, keymapPath = "default", keys, shot, file,
                instruments, keyboard, tidalDir, mirrorDir, trackerPort, osc, songDir, projectsDir;
    bool tracker = false, spout = false;
    int projector = -1;  // 0 no, 1 yes, -1 not said
    ShowSettings& show = gShows.set;
    if (SDL_Init(0) == 0) show.load(gShows.settingsPath = prefDir() + "projector");  // options go over it
    std::vector<std::string> ptis, songSamples;
    bool panel = true;
    int chordMs = 40;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s needs a value\n", a.c_str());
                exit(2);
            }
            return argv[++i];
        };
        if (a == "--backend") backendName = next();
        else if (a == "--ghci") ghci = next();
        else if (a == "--boot") boot = next();
        else if (a == "--superdirt") superdirt = next();
        else if (a == "--keymap") keymapPath = next();
        else if (a == "--keyboard") keyboard = next();
        else if (a == "--chord-ms") chordMs = atoi(next().c_str());
        else if (a == "--no-panel") panel = false;
        else if (a == "--instruments") instruments = next();
        else if (a == "--pti") ptis.push_back(next());
        else if (a == "--tidal") tidalDir = next();
        else if (a == "--mirror") mirrorDir = next();
        else if (a == "--samples") songSamples.push_back(next());
        else if (a == "--songs") songDir = next();
        else if (a == "--projects") projectsDir = next();
        else if (a == "--tracker") tracker = true;
        else if (a == "--tracker-port") tracker = true, trackerPort = next();
        else if (a == "--projector") projector = 1;
        else if (a == "--no-projector") projector = 0;
        else if (a == "--osc") osc = next();
        else if (a == "--osc-delay") show.oscLead = std::max(-500, std::min(150, -atoi(next().c_str())));
        else if (a == "--light-early") show.stepLead = std::max(-500, std::min(150, atoi(next().c_str())));
        else if (a == "--spout") spout = true;
        else if (a == "--spout-name") spout = true, show.spoutName = next();
        else if (a == "--spout-size") {
            spout = true;
            if (sscanf(next().c_str(), "%dx%d", &show.spoutW, &show.spoutH) != 2 || show.spoutW < 64 || show.spoutH < 64 || show.spoutW > 8192 || show.spoutH > 8192) {
                fprintf(stderr, "--spout-size is e.g. 1920x1080\n");
                return 2;
            }
        }
        else if (a == "--keys") keys = next();
        else if (a == "--shot") shot = next();
        else if (a == "-h" || a == "--help") {
            printf("see the comment at the top of apps/desktop/main.cpp\n");
            return 0;
        } else if (!a.empty() && a[0] == '-') {
            fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        } else {
            file = a;
        }
    }
    if (backendName == "tidal") backendName = "ghci";
    const bool wsl = runningInWsl();
    if (wsl) {
        for (std::string* p : {&file, &tidalDir, &mirrorDir, &songDir, &projectsDir}) *p = fromWindows(*p);
        for (std::string& p : ptis) p = fromWindows(p);
        for (std::string& p : songSamples) p = fromWindows(p);
    }
#ifdef _WIN32
    for (std::string* p : {&file, &tidalDir, &mirrorDir, &songDir, &projectsDir}) *p = proto::slashes(*p);
    for (std::string& p : ptis) p = proto::slashes(p);
    for (std::string& p : songSamples) p = proto::slashes(p);
    if (file.empty() && keys.empty() && shot.empty() && !tracker) file = workFile();
#endif
    if (!file.empty() && !canOpen(file)) {
        fprintf(stderr, "%s: no such file or folder\n", file.c_str());
        return 1;
    }
    {   // a project's project.mt: its folder
        const size_t slash = file.find_last_of('/');
        const std::string name = slash == std::string::npos ? file : file.substr(slash + 1);
        if (!strcasecmp(name.c_str(), "project.mt") && !isDir(file))
            file = slash == std::string::npos ? "." : file.substr(0, slash + 1);
    }
    const bool headless = !keys.empty() || !shot.empty();
    // video for key names under the OS layout; headless runs use the dummy driver
    if (headless && !getenv("SDL_VIDEODRIVER")) SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "1");  // sharp on a scaled screen
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    atexit(SDL_Quit);

    // the views for others
    if (headless) gShows.settingsPath.clear();
    if (show.oscHost.empty()) show.oscHost = autoSuperDirtHost();
    if (char* base = SDL_GetBasePath()) gShows.spoutProgram = proto::slashes(base) + "tc-spout.exe", SDL_free(base);
    if (!osc.empty()) {
        const size_t colon = osc.rfind(':');
        show.oscHost = colon == std::string::npos ? autoSuperDirtHost() : osc.substr(0, colon);
        show.oscPort = atoi(osc.c_str() + (colon == std::string::npos ? 0 : colon + 1));
        if (show.oscPort <= 0 || show.oscPort > 65535 || !gShows.setOsc(true)) {
            fprintf(stderr, "--osc needs a port, e.g. 7000 or 192.168.1.20:7000\n");
            return 2;
        }
        fprintf(stderr, "OSC for visuals to %s:%d\n", show.oscHost.c_str(), show.oscPort);
    }
    if (spout) gShows.setSpout(true);
    if (tracker) {
        gShows.start();
        if (projector == 1 && shot.empty()) gShows.setProjector(true);
        const int r = runTracker(trackerPort, wsl, projector != 0 && shot.empty(), shot);
        gShows.close();
        return r;
    }

    // keymap
    static Keymap keymap;
    {
        std::string text = kDefaultKeymap, err;
        if (keymapPath != "default" && !readFile(keymapPath, text)) {
            fprintf(stderr, "can't read keymap %s\n", keymapPath.c_str());
            return 1;
        }
        if (!keymap.load(text, err))
            fprintf(stderr, "%s:\n%s", keymapPath == "default" ? "built-in keymap" : keymapPath.c_str(), err.c_str());
    }
    gKeymap = &keymap;
    setPanelHints(panelHint);

    // SuperDirt address and the GHCi boot script
    std::string host = superdirt;
    int port = 57120;
    if (size_t colon = host.rfind(':'); colon != std::string::npos) {
        port = atoi(host.c_str() + colon + 1);
        host = host.substr(0, colon);
    }
    std::unique_ptr<Backend> backend;
    const bool link = backendName == "ghci" || backendName == "engine";  // SuperCollider plays
    if (link) {
        if (host.empty()) host = autoSuperDirtHost();
        fprintf(stderr, "SuperDirt at %s:%d\n", host.c_str(), port);
    }
    if (backendName == "ghci") {
        if (boot.empty()) {
            boot = prefDir() + "boot.ghci";
            std::ofstream f(boot, std::ios::binary);
            f << bootScript(host, port);
            if (!f) {
                fprintf(stderr, "can't write %s\n", boot.c_str());
                return 1;
            }
        }
        backend.reset(new GhciBackend(ghci, boot));
    } else if (backendName == "engine") {
        backend.reset(new EngineBackend(host, port, 0.1));
    } else if (backendName == "print") {
        backend.reset(new PrintBackend(true));
    } else if (backendName != "none") {
        fprintf(stderr, "unknown backend %s\n", backendName.c_str());
        return 2;
    }

    // the editor (the same storage the prototype uses)
    static tc::Program prog;
    static tc::Checkpoint checkpoint;
    static uint8_t undoArena[256 * 1024];
    static tc::Editor ed(prog, checkpoint, undoArena, (int)sizeof undoArena);
    setAppBackend(backend.get());
    static ProjectOutput project(backend.get());
    static FileOutput fileOut(backend.get());
    const bool isProject = !file.empty() && isDir(file);
    BackendOutput& out = isProject ? (BackendOutput&)project : fileOut;
    ed.setOutput(&out);
    gApp.ed = &ed, gApp.project = &project, gApp.file = &fileOut, gApp.isProject = isProject;
    gApp.tidalDir = tidalDir, gApp.wsl = wsl, gApp.link = link, gApp.host = host, gApp.port = port;
    if (char* base = SDL_GetBasePath()) gApp.converter = proto::slashes(base) + kConverter, SDL_free(base);
    gSongs.wsl = wsl;
    gSongs.onSong = startSong;
    gSongs.onNew = startEmpty;
    if (!headless) gSongs.set.load(gSongs.settingsPath = prefDir() + "songs");
    if (!songSamples.empty()) gSongs.set.samples = songSamples;  // options go over the settings
    if (!songDir.empty()) gSongs.set.songs = songDir;
    if (!projectsDir.empty()) gSongs.set.projects = projectsDir;
    if (!instruments.empty()) {
        std::string text;
        if (!readFile(instruments, text)) {
            fprintf(stderr, "can't open %s\n", instruments.c_str());
            return 1;
        }
        std::istringstream ls(text);
        std::string line;
        int i = 0;
        while (i < tc::kBankSounds && std::getline(ls, line)) {
            while (!line.empty() && strchr("\r\n ", line.back())) line.pop_back();
            while (!line.empty() && line[0] == ' ') line.erase(0, 1);
            ed.setInstrument(i++, line.c_str());
        }
        for (; i < tc::kBankSounds; i++) ed.setInstrument(i, "");
    }
    if (!isProject)  // a project stays what the Tracker plays
        ed.act(tc::Action::ToggleTrackerMode);  // SuperDirt plays more controls than the Tracker (Ctrl+T turns the check on)
    ed.setCursorMode(true);
    // tracker.scd first: whatever else goes wrong, SuperCollider can load it
    const bool sounds = isProject || !ptis.empty();
    if (mirrorDir.empty() && (sounds ? link || !headless : link && !headless)) mirrorDir = mirrorRoot(prefDir(), wsl);
    if (!mirrorDir.empty()) {
        const std::string scd = mirrorDir + "/tracker.scd";
        std::string have;
        gSounds.scdPath = superColliderPath(scd, wsl);
        if ((!readText(scd, have) || have != kTrackerScd) && (!makeDirs(mirrorDir) || !writeText(scd, kTrackerScd)))
            fprintf(stderr, "can't write %s\n", scd.c_str());
        else if (link && sounds)
            fprintf(stderr, "To hear the instruments, run this line in SuperCollider once SuperDirt is running:\n  \"%s\".load\n",
                    gSounds.scdPath.c_str());
    }
    gApp.mirrorDir = mirrorDir;
    if (sounds) {
        std::string err;
        if (isProject) {
            if (!project.open(file, err)) {
                fprintf(stderr, "%s: %s\n", file.c_str(), err.c_str());
                return 1;
            }
            file = project.dir();
            gSounds.ins.addProject(file);
            project.instruments = &gSounds.ins;
            gSounds.project = &project;
        }
        for (const auto& p : ptis)
            if (!gSounds.ins.add(p, err)) {
                fprintf(stderr, "%s\n", err.c_str());
                return 1;
            }
        startSounds(isProject ? file : ptis[0]);
    }
    if (isProject || !tidalDir.empty()) loadShared(ed, tidalDir, isProject ? file : "");
    if (isProject) {
        tc::Label err;
        if (!ed.loadProject(err)) {
            fprintf(stderr, "%s: %s\n", file.c_str(), err.c_str());
            if (tidalDir.empty() && !gHaveShared)
                fprintf(stderr, "(if that is a MIDI device's name or parameter: --tidal FOLDER names the card's /Tidal)\n");
            return 1;
        }
        ed.showMessage(tc::Label(gSounds.ins.report().c_str()), false);
    } else if (!file.empty()) {
        std::string err;
        if (access(file.c_str(), F_OK) == 0 && !loadFile(ed, file, err)) {
            fprintf(stderr, "%s:%s\n", file.c_str(), err.c_str());
            return 1;
        }
        out.path = file;
    }
    gApp.path = file;
    fileOut.saved(ed.prog());

    KeyInput input(ed, keymap);
    input.chordMs = chordMs;
    if (!keyboard.empty() && keyboard != "us" && keyboard != "os") {
        fprintf(stderr, "--keyboard is us or os\n");
        return 2;
    }
    if (!headless) {  // kept for the next start
        const std::string f = prefDir() + "keyboard";
        if (!keyboard.empty()) std::ofstream(f) << keyboard;
        else readFile(f, keyboard);
    }
    input.usKeys = keyboard == "us";
    gInput = &input;
    std::unique_ptr<Framebuffer> screen(new Framebuffer);
    gCols = codeCols(*screen);
    gOutput = &out;
    input.onControl = [](tc::Control c, bool shift, int n) {
        if (gAppMirror) gAppMirror->mirror.key((uint8_t)c, shift, n);
    };
    if (projector == 1 && !headless) gShows.setProjector(true);
    if (backend) backend->editorSteps = [](int s, uint32_t h, const uint16_t* a, int n, uint16_t* o) { return gOutput->editorSteps(s, h, a, n, o); };
    ed.setWrapCols(codeCols(*screen));  // Up / Down go by the rows on screen
    ed.textSync();
    if (!keys.empty() && !runKeys(ed, input, *screen, keys)) return 1;
    if (!shot.empty() && !writeShot(ed, *screen, shot, input)) {
        fprintf(stderr, "can't write %s\n", shot.c_str());
        return 1;
    }
    if (headless) return 0;
    const std::string title = "Tracker Cycles" + (file.empty() ? std::string() : " - " + file);
    const int result = runWindow(ed, input, *screen, panel, title);
    gShows.close();
    return result;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    openLog();
    const int r = run(argc, argv);
    if (r) showWhy();
    return r;
#else
    return run(argc, argv);
#endif
}
