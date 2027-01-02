// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// tidal2tracker: Tidal songs written for SuperDirt -> Tracker Cycles projects
// (README.md). Each song is read by our own engine; the samples its notes
// really play become instruments; the result is read back and compared with
// the original, note by note.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>

#include "../desktop/pti.h"
#include "audio.h"
#include "../../tidal/editor/editor.h"
#include "check.h"
#include "engine.h"
#include "library.h"
#include "mapping.h"
#include "midi_ident.h"
#include "parse.h"
#include "render.h"
#include "song.h"
#include "sound_banks.h"

namespace fs = std::filesystem;
using namespace conv;
using std::string;
using std::vector;

namespace {

constexpr double kLongSeconds = 128.0 * 1024 / kRate;  // from here a one-shot plays from the card
constexpr double kWholeFolderBytes = 600e3;            // smaller folders come along complete
constexpr double kPageMemory = 7.5 * 1024 * 1024;

// ---- options and tables ------------------------------------------------------

struct Options {
    vector<string> songs, samples;
    string out = ".", into, addTo, create, midi, tidal;
    int cycles = 128;
    bool force = false, usedOnly = false, newName = false;
    std::map<string, string> synths;
} opt;

// SuperDirt synths (and common SynthDefs) -> the nearest engine of Tracker Synths
std::map<string, string> gSynths = {
    {"superpiano", "cpiano"}, {"superfm", "cx7"},     {"supervibe", "wtfm"},  {"supergong", "wtfm"},
    {"rhodes", "wtfm"},     {"bell", "wtfm"},         {"fmtribe", "wtfm"},    {"supermandolin", "phz"},
    {"superfork", "phz"},   {"superhex", "phz"},      {"superhammond", "vap"}, {"supersaw", "fat"},
    {"superreese", "fat"},  {"supertron", "fat"},     {"superprimes", "fat"}, {"pbass", "fat"},
    {"bass8", "fat"},       {"sawbass", "fat"},       {"cs80lead", "vap"},    {"prophet", "vap"},
    {"superpwm", "chip"},   {"supersquare", "chip"},  {"superchip", "chip"},  {"supercomparator", "dirt"},
    {"supernoise", "dirt"}, {"superzow", "phz"},      {"superstatic", "dirt"}, {"tb303", "cp303"},
    {"acid303", "cp303"},   {"acid309", "cp303"},     {"super808", "perc"},   {"superkick", "perc"},
    {"superhat", "perc"},   {"supersnare", "perc"},   {"superclap", "perc"},  {"supersiren", "perc"}};

vector<string> sortedFiles(const string& dir) {
    vector<string> v;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) v.push_back(e.path().filename().string());
    // the order Windows lists a folder in, which is SuperDirt's order there
    std::sort(v.begin(), v.end(), [](const string& a, const string& b) {
        const size_t n = std::min(a.size(), b.size());
        for (size_t i = 0; i < n; i++) {
            const int x = toupper((unsigned char)a[i]), y = toupper((unsigned char)b[i]);
            if (x != y) return x < y;
        }
        return a.size() < b.size();
    });
    return v;
}

struct Folder {
    string dir;
    vector<string> files;
};
std::map<string, Folder> gFolders;

void scanSamples(const string& root) {
    for (const auto& n : sortedFiles(root)) {
        const string dir = root + "/" + n;
        if (n[0] == '.' || !fs::is_directory(dir) || gFolders.count(n)) continue;
        Folder f{dir, {}};
        for (const auto& s : sortedFiles(dir)) {
            string x = fs::path(s).extension().string();
            for (char& c : x) c = (char)tolower((unsigned char)c);
            if (s[0] != '.' && (x == ".wav" || x == ".aif" || x == ".aiff" || x == ".aifc")) f.files.push_back(s);
        }
        if (!f.files.empty()) gFolders[n] = f;
    }
}

struct Sound {
    vector<int16_t> pcm;
    string err;
    double seconds() const { return (double)pcm.size() / kRate; }
};
const Sound& sound(const string& path) {
    static std::map<string, Sound> cache;
    auto it = cache.find(path);
    if (it == cache.end()) {
        it = cache.emplace(path, Sound()).first;
        readSample(path, it->second.pcm, it->second.err);
    }
    return it->second;
}

// ---- notes --------------------------------------------------------------------

struct Note {
    double at = 0, end = 0;
    string s;
    int n = 0;
    double note = 0, speed = 1, begin = 0, stop = 1;
    double oct = 1;
    bool unitC = false, cut = false, points = false, voices = false;
};

string fmt(double v, int decimals = 4) {
    char b[40];
    snprintf(b, sizeof b, "%.*f", decimals, v);
    string s = b;
    if (s.find('.') != string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    return s;
}

struct Player {  // queries a block a quarter of a cycle at a time; f gets each note's start
    vector<tc::Event> buf = vector<tc::Event>(1024);
    bool run(const tc::Program& p, uint16_t root, int cycles, string& err, const std::function<void(const tc::Event&)>& f) {
        for (int q = 0; q < cycles * 4; q++)
            if (!window(p, root, tc::Q{q, 4}, tc::Q{q + 1, 4}, 0, err, f)) return false;
        return true;
    }

private:
    bool window(const tc::Program& p, uint16_t root, tc::Q a, tc::Q b, int depth, string& err,
                const std::function<void(const tc::Event&)>& f) {
        tc::Error e;
        const int n = tc::queryPattern(p, root, tc::Arc{a, b}, buf.data(), (int)buf.size(), e);
        if (n < 0) {
            if (depth > 4) return err = e.msg, false;
            const tc::Q m{(int32_t)((int64_t)a.n * 2 * b.d / a.d + b.n * 2) / 2, b.d * 2};
            return window(p, root, a, m, depth + 1, err, f) && window(p, root, m, b, depth + 1, err, f);
        }
        for (int i = 0; i < n; i++)
            if (buf[i].hasWhole && buf[i].whole.s.n == buf[i].part.s.n && buf[i].whole.s.d == buf[i].part.s.d) f(buf[i]);
        return true;
    }
};
Player gPlayer;

double val(tc::Q q) { return (double)q.n / q.d; }

Note noteOf(const tc::Program& p, const tc::Event& e) {
    Note o;
    o.at = val(e.whole.s), o.end = val(e.whole.e);
    for (int i = 0; i < e.nctl; i++) {
        const tc::Ctl& c = e.ctl[i];
        const string k = tc::controlDef(c.key).name;
        char t[64];
        if (k == "s") tc::formatCtl(p, c, t, sizeof t), o.s = t;
        else if (k == "n") o.n = (int)floorf(c.f);
        else if (k == "note") o.note = c.f;
        else if (k == "speed") o.speed = c.f;
        else if (k == "begin") o.begin = c.f, o.points = true;
        else if (k == "end") o.stop = c.f, o.points = true;
        else if (k == "oct") o.oct = c.f;
        else if (k == "unit") tc::formatCtl(p, c, t, sizeof t), o.unitC = !strcmp(t, "c");
        else if (k == "cut") o.cut = true;
        else if (k == "voices") o.voices = true;
    }
    return o;
}

// ---- the project --------------------------------------------------------------

struct Block {
    Statement st;
    int song = 0, page = 0;
    std::unique_ptr<tc::Program> prog;  // the block, checked
    vector<Note> notes;
    string engine;      // MIDI: the synth engine that plays it
    int slot = 0;       // the new one, 0-based (8.. = m1..)
    string code;        // the converted statement
    string failed;
    vector<string> remarks, dropped, patchValues;
    void remark(const string& r) {
        if (std::find(remarks.begin(), remarks.end(), r) == remarks.end()) remarks.push_back(r);
    }
};
struct Page {
    string name, cps, text;
    double cpsValue = 0.5625;
    int song = 0, scene = 0;
    int bank = 0;
    double memory = 0;
};
struct Song {
    string path, name, text, lets;
    vector<string> left;     // statements not converted: "line 12: ..."
    vector<string> notes;
    int stops = 0;
};
struct Made {  // an instrument of the project
    Instrument in;
    vector<string> from;     // the file in each slice
    int id = 0;
    bool there = false;      // the project had it already (Existing): not written
    string what;
    int trimmed = 0;         // samples that lost silence at their ends
    double trimmedSeconds = 0;
    bool full = false;       // the code cuts it up or loops it: as long as it was
};

struct Use {  // one name in one block
    Block* b;
    string s;
    std::set<int> ns;
    bool points = false, unitC = false, one = false;
};

// --add-to: what the project has already. None of it is changed, only banks.txt
// may get letters for the new pages
struct Existing {
    string pages = "Pages", instruments = "instruments", midi = "Midi";  // its folders, however they are written
    string lets, banks;
    int count = 0, next = 1;  // pages, and the number of the first new one
    std::map<string, std::pair<int, string>> sounds;  // name -> id, file
    bool used[tc::kBankSounds] = {};
};

struct Project {
    string name, dir;
    std::unique_ptr<Existing> old;
    vector<Song> songs;
    vector<Page> pages;
    vector<std::unique_ptr<Block>> blocks;
    vector<Made> made;
    std::map<std::pair<string, int>, int> oneShots;  // (folder, file) -> made
    std::map<string, int> sliced;                    // folder -> made
    std::map<string, string> swaps;                  // synth -> engine
    std::set<string> missing;
    vector<string> warnings;
    bool noRoom = false;
    int compared = 0, differ = 0;
};

std::set<string> gOurEngines;  // MIDI files that neither the project nor the card has

tc::IdentitySet& idents() {
    static std::unique_ptr<tc::IdentitySet> s(new tc::IdentitySet);
    return *s;
}

bool isSynthParam(const string& name) {
    for (int i = 0; i < idents().count(); i++)
        if (idents().at(i).param(name.c_str())) return true;
    return false;
}

string firstLine(const string& s) {
    const size_t n = s.find('\n');
    return n == string::npos ? s : s.substr(0, n) + " ...";
}
string where(const Statement& st) {
    return "line " + std::to_string(st.line) + ": " + firstLine(st.text);
}

string sameToken(const string& s) {
    char t[16];
    tc::sampleToken((s + ".x").c_str(), t, sizeof t);
    return t;
}

string indent(const string& s) {  // continuation lines may not start in column 0
    string o;
    for (size_t i = 0; i < s.size(); i++) {
        o += s[i];
        if (s[i] == '\n' && i + 1 < s.size() && !isspace((unsigned char)s[i + 1])) o += "  ";
    }
    return o;
}

string statement(const Block& b, int slot, const string& body) {
    const bool jump = b.st.launch == "jumpMod" || b.st.launch == "jumpIn";
    return (jump ? b.st.launch + " " + std::to_string(slot + 1) + " " + std::to_string(b.st.cycles)
                 : string(1, tc::slotPrefix(slot)) + std::to_string(tc::slotNumber(slot))) + " $ " + indent(body);
}

// is the expression at n a control pattern?
bool isControl(const tc::Program& p, uint16_t n) {
    const tc::Node& x = p.at(n);
    if (x.kind == tc::Kind::Op) return isControl(p, x.first);
    if (x.kind != tc::Kind::App) return false;
    if (tc::lib((int)p.at(x.first).a).cat == tc::Cat::Control && p.at(x.first).kind == tc::Kind::Fn) return true;
    uint16_t last = x.first;
    while (p.at(last).next) last = p.at(last).next;
    return last != x.first && isControl(p, last);
}

uint16_t expr(tc::Program& p, const string& s) {
    tc::Error e;
    return tc::parseExpr(p, s.c_str(), (int)s.size(), e);
}

// `n "0" |+ 3`: Tidal reads the bare number as n 3
bool numbersAsN(tc::Program& p, uint16_t n) {
    bool any = false;
    for (uint16_t c = p.at(n).first; c;) {
        const uint16_t next = p.at(c).next;
        any |= numbersAsN(p, c);
        if (p.at(n).kind == tc::Kind::Op && c != p.at(n).first && p.at(c).kind == tc::Kind::Num &&
            isControl(p, p.at(n).first)) {
            const uint16_t app = expr(p, "n 0");
            const uint16_t zero = p.at(p.at(app).first).next;
            p.at(zero).a = p.at(c).a, p.at(zero).b = p.at(c).b, p.at(zero).flags = p.at(c).flags;
            p.replace(c, app);
            any = true;
        }
        c = next;
    }
    return any;
}

string render(const tc::Program& p, uint16_t root) {
    vector<char> buf(65536);
    tc::Renderer r(buf.data(), (int)buf.size());
    r.setBreaks(true);
    const int n = r.expr(p, root);
    return string(buf.data(), n);
}

// Is `name` used as a control in the text: `# name x`, `(|+ name x`?
bool looksLikeControl(const string& s, const string& name) {
    for (size_t i = 0; (i = s.find(name, i)) != string::npos; i += name.size()) {
        size_t k = i;
        while (k && (isspace((unsigned char)s[k - 1]) || s[k - 1] == '(')) k--;
        if (k && strchr("#|<>+*", s[k - 1])) return true;
    }
    return false;
}

// ---- the sound names in a block ---------------------------------------------------

void nameAtoms(tc::Program& p, uint16_t n, const std::function<void(uint16_t)>& f) {
    using tc::Kind;
    const tc::Node& x = p.at(n);
    if (x.kind == Kind::MWord || x.kind == Kind::MNum) return f(n);
    uint16_t c = x.first;
    const bool modifier = x.kind == Kind::MFast || x.kind == Kind::MSlow || x.kind == Kind::MReplicate ||
                          x.kind == Kind::MWeight || x.kind == Kind::MDegrade || x.kind == Kind::MEuclid;
    while (c) {
        const uint16_t next = p.at(c).next;
        if (x.kind == Kind::MPoly && (x.flags & tc::kHasSteps) && !next) break;
        nameAtoms(p, c, f);
        if (modifier) break;
        c = next;
    }
}
// every mini-notation string of words under a control's argument
void nameStrings(tc::Program& p, uint16_t n, const std::function<void(uint16_t)>& f) {
    if (p.at(n).kind == tc::Kind::Mini) {
        if (p.at(n).type == tc::tyPat(tc::Base::String)) nameAtoms(p, n, f);
        return;
    }
    for (uint16_t c = p.at(n).first; c; c = p.at(c).next) nameStrings(p, c, f);
}
bool isFn(const tc::Program& p, uint16_t n, const char* name) {
    return p.at(n).kind == tc::Kind::Fn && !strcmp(tc::lib((int)p.at(n).a).name, name);
}
void soundApps(tc::Program& p, uint16_t n, const std::function<void(uint16_t)>& f) {
    const uint16_t first = p.at(n).first;
    if (p.at(n).kind == tc::Kind::App && (isFn(p, first, "s") || isFn(p, first, "sound"))) return f(n);
    for (uint16_t c = first; c;) {
        const uint16_t next = p.at(c).next;
        soundApps(p, c, f);
        c = next;
    }
}
string atomName(const tc::Program& p, uint16_t a) {
    const tc::Node& x = p.at(a);
    return x.kind == tc::Kind::MWord ? p.str((int)x.a) : std::to_string((int)x.a);
}
int atomIndex(const tc::Program& p, uint16_t a) {
    return p.at(a).kind == tc::Kind::MWord ? (int)p.at(a).b - 1 : -1;
}

// ---- controls the Tracker (or the synth) doesn't have ------------------------------

struct Rewriter {
    tc::Program& p;
    Block& b;
    // what to do with `name arg`: false drops it
    std::function<bool(uint16_t app, const string& name)> keep;

    uint16_t same() { return expr(p, "fast 1"); }
    bool isSame(uint16_t n) {
        if (p.at(n).kind != tc::Kind::App || !isFn(p, p.at(n).first, "fast")) return false;
        const uint16_t a = p.at(p.at(n).first).next;
        return a && !p.at(a).next && p.at(a).kind == tc::Kind::Num && p.at(a).a == 1 && p.at(a).b == 1;
    }
    void swap(uint16_t old, uint16_t repl) { p.replace(old, repl); }

    // false: nothing of n is left (the caller takes it out)
    bool walk(uint16_t n) {
        using tc::Kind;
        const Kind k = p.at(n).kind;
        const uint16_t first = p.at(n).first;
        if (k == Kind::App && p.at(first).kind == Kind::Fn && tc::lib((int)p.at(first).a).cat == tc::Cat::Control)
            return keep(n, tc::lib((int)p.at(first).a).name);
        if (k == Kind::Op) {
            const uint16_t l = first, r = p.at(l).next;
            const bool kl = walk(l), kr = walk(r);
            if (!kl && !kr) return false;
            if (kl && kr) return true;
            // the node becomes its remaining side
            const uint16_t keepSide = kl ? p.at(n).first : p.at(p.at(n).first).next;
            const uint16_t copy = p.copyTree(p, keepSide);
            const uint16_t next = p.at(n).next;
            const tc::Node c = p.at(copy);
            p.at(n) = c;
            p.at(n).next = next;
            return true;
        }
        if (k == Kind::SectionL || k == Kind::SectionR) {
            if (walk(first)) return true;
            const uint16_t next = p.at(n).next, s = same();
            const tc::Node c = p.at(s);
            p.at(n) = c;
            p.at(n).next = next;
            return true;
        }
        if (k == Kind::List) {
            for (uint16_t c = p.at(n).first; c;) {
                const uint16_t next = p.at(c).next;
                if (!walk(c)) unlink(n, c);
                c = next;
            }
            return p.at(n).first != 0;
        }
        for (uint16_t c = first; c; c = p.at(c).next)
            if (!walk(c)) return false;
        // `jux (nothing) $ x`, `every 4 (nothing) $ x` ... are x
        if (k == Kind::App && p.at(p.at(n).first).kind == Kind::Fn) {
            const char* f = tc::lib((int)p.at(p.at(n).first).a).name;
            int arg = tc::condFn((int)p.at(p.at(n).first).a).arg;
            if (!strcmp(f, "jux")) arg = 0;
            if (!strcmp(f, "juxBy")) arg = 1;
            const uint16_t change = arg >= 0 ? p.child(n, arg + 1) : 0, x = arg >= 0 ? p.child(n, arg + 2) : 0;
            if (change && isSame(change)) {
                const uint16_t next = p.at(n).next, copy = x ? p.copyTree(p, x) : same();
                const tc::Node c = p.at(copy);
                p.at(n) = c;
                p.at(n).next = next;
            }
        }
        return true;
    }
    void unlink(uint16_t parent, uint16_t c) {
        const uint16_t prev = p.prevSibling(c);
        (prev ? p.at(prev).next : p.at(parent).first) = p.at(c).next;
        p.at(c).next = 0;
    }
};

// Every number in a value pattern through f (range's ends, not other functions'
// arguments). false: the pattern has no numbers to change (a bare sine).
bool scaleValues(tc::Program& p, uint16_t n, const std::function<double(double)>& f) {
    using tc::Kind;
    const Kind k = p.at(n).kind;
    auto set = [&](uint16_t x) {
        const tc::Rational r = tc::nodeRational(p.at(x));
        tc::setNodeRational(p.at(x), tc::makeRational((int64_t)llround(f((double)r.num / r.den)), 1), 0);
        p.at(x).flags &= (uint16_t)~tc::kNegParen;
        return true;
    };
    if (k == Kind::Num) return set(n);
    if (k == Kind::Mini) {
        nameAtoms(p, p.at(n).first, [&](uint16_t a) {
            if (p.at(a).kind == Kind::MNum) set(a);
        });
        return true;
    }
    if (k != Kind::App || p.at(p.at(n).first).kind != Kind::Fn) return false;
    const string fn = tc::lib((int)p.at(p.at(n).first).a).name;
    const int args = p.childCount(n) - 1;
    if (fn == "range" && args == 3) return scaleValues(p, p.child(n, 1), f) && scaleValues(p, p.child(n, 2), f);
    static const std::set<string> kTimeOnly = {"slow", "fast", "segment", "rev", "every", "iter", "sew"};
    return kTimeOnly.count(fn) && args >= 1 && fn != "sew" && scaleValues(p, p.child(n, args), f);
}

void renameControl(tc::Program& p, uint16_t app, const char* to) {
    p.at(p.at(app).first).a = (uint32_t)tc::libFind(to, (int)strlen(to));
}

double to127(double v) { return std::min(127.0, std::max(0.0, v * 127)); }
double hzTo127(double v) { return std::min(127.0, std::max(0.0, log2(std::max(v, 20.0) / 20) / 10 * 127)); }
// CP303's cutoff goes to 10 kHz, on the engines' curve
double hzToCp303(double v) { return std::min(127.0, std::max(0.0, log10((std::max(v, 20.0) - 20) / 9980 * 999 + 1) / 3 * 127)); }

// SuperDirt's and the tb303's controls on a synth engine
struct Swap {
    const char *from, *to;
    int scale;  // 0 as it is, 1: 0..1 -> 0..127, 2: Hz -> 0..127
    enum On { Any, Acid, Acd, Cp303 } on;  // Acid: acd and cp303
};
static const Swap kSwaps[] = {
    {"ffreq", "cutoff", 2, Swap::Acid},      {"cutoff", "cutoff", 2, Swap::Any},     {"lpf", "cutoff", 2, Swap::Any},
    {"resonance", "res", 0, Swap::Cp303},    {"lpq", "res", 0, Swap::Cp303},         {"envmod", "env", 0, Swap::Cp303},
    {"decay", "dec", 0, Swap::Cp303},        {"unit", "unitnr", 0, Swap::Cp303},     {"res", "resonance", 1, Swap::Acd},
    {"resonance", "resonance", 1, Swap::Any}, {"lpq", "resonance", 1, Swap::Any},    {"env", "fegdepth", 1, Swap::Acd},
    {"envmod", "fegdepth", 1, Swap::Acd},    {"dec", "fdecay", 1, Swap::Acd},        {"decay", "fdecay", 1, Swap::Acd},
    {"room", "room", 1, Swap::Any},          {"delay", "delay", 1, Swap::Any},       {"slide", "slid", 0, Swap::Acid},
    {"isSlide", "slid", 0, Swap::Acid},      {"accent", "acc", 0, Swap::Acid},       {"gatelen", "legato", 0, Swap::Acid}};

bool swapFits(const Swap& s, const string& engine) {
    const bool acd = engine == "acd", tb = engine == "cp303";
    return s.on == Swap::Any || (s.on == Swap::Acid && (acd || tb)) || (s.on == Swap::Acd && acd) || (s.on == Swap::Cp303 && tb);
}

// Engines made after a SuperDirt synth take its controls with its values
bool sameValues(const string& engine) { return engine == "cp303" || engine == "cpiano"; }

// A note carries tc::kMaxParamCcs of a synth's controls. Past that the ones
// that never change go to the patch, the least heard first.
static const char* const kPatchFirst[] = {"unitnr",  "quirk", "drift",    "sqslope", "sawcurve", "sqbias", "fatk",
                                          "slidetime", "asym", "accbuild", "accamt",  "resmax",   "fdrive", "drive", "ftype",  "wave"};

string swapped(const string& name, const string& engine) {
    for (const auto& s : kSwaps)
        if (name == s.from && swapFits(s, engine)) return s.to;
    return name;
}

// The engine that will play a block, "" for samples or several (before the
// type check: any string in the sound counts)
string engineOf(tc::Program& p, uint16_t root) {
    std::set<string> all;
    const std::function<void(uint16_t)> names = [&](uint16_t n) {
        if (p.at(n).kind == tc::Kind::Mini)
            nameAtoms(p, n, [&](uint16_t a) {
                const string s = atomName(p, a);
                const auto it = gSynths.find(s);
                all.insert(gFolders.count(s) || it == gSynths.end() ? "" : it->second);
            });
        else
            for (uint16_t c = p.at(n).first; c; c = p.at(c).next) names(c);
    };
    soundApps(p, root, names);
    return all.size() == 1 ? *all.begin() : "";
}

std::set<string> controlsForPatch(tc::Program& p, Block& b, uint16_t root, const string& engine) {
    std::set<string> out;
    const tc::Identity* id = sameValues(engine) ? idents().find(engine.c_str()) : nullptr;
    if (!id) return out;
    std::map<string, bool> fixed;  // the engine's controls in this block: a plain number everywhere?
    Rewriter look{p, b, [&](uint16_t app, const string& name) {
                      const string to = swapped(name, engine);
                      if (id->param(to.c_str()))
                          fixed.emplace(to, true).first->second &= p.at(p.at(p.at(app).first).next).kind == tc::Kind::Num;
                      return true;
                  }};
    look.walk(p.at(root).first);
    auto full = [&] { return fixed.size() - out.size() > (size_t)tc::kMaxParamCcs; };
    for (const char* k : kPatchFirst)
        if (full() && fixed.count(k) && fixed[k]) out.insert(k);
    for (const auto& f : fixed)
        if (full() && f.second && f.first != "room" && f.first != "delay") out.insert(f.first);
    return out;
}

// Parse and check one block; controls we don't know become plain numbers' controls
bool load(const Song& song, Block& b, const string& body) {
    b.prog.reset(new tc::Program);
    const string code = song.lets + statement(b, b.st.slot - 1, body);
    for (int tries = 0; tries < 60; tries++) {
        tc::Error e;
        if (!tc::parseFile(*b.prog, code.c_str(), (int)code.size(), e)) {
            const char* kUnknown = "unknown or unsupported function '";
            const char* at = strstr(e.msg, kUnknown);
            string name = at ? at + strlen(kUnknown) : "";
            name = name.substr(0, name.find('\''));
            if (at && looksLikeControl(code, name) && tc::libFind(name.c_str(), (int)name.size()) < 0 &&
                tc::libAddDeviceParam(name.c_str()))
                continue;
            return b.failed = e.msg, false;
        }
        const int slot = b.st.slot - 1;
        const uint16_t root = b.prog->block[slot];
        if (const uint16_t full = b.prog->copyExpanded(*b.prog, b.prog->at(root).first)) {
            b.prog->replace(b.prog->at(root).first, full);  // lets are written out
        }
        if (numbersAsN(*b.prog, root)) b.remark("a bare number added to a pattern is `n`, as Tidal reads it");
        // controls neither the Tracker nor its synths know go first: they only cost depth
        const string engine = engineOf(*b.prog, b.prog->at(root).first);
        const std::set<string> toPatch = controlsForPatch(*b.prog, b, root, engine);
        Rewriter rw{*b.prog, b, [&](uint16_t app, const string& name) {
                        const int lib = (int)b.prog->at(b.prog->at(app).first).a;
                        bool known = lib < tc::libStaticCount() || name == "cps" || isSynthParam(name);
                        for (const auto& w : kSwaps) known |= name == w.from;
                        const string to = swapped(name, engine);
                        if (toPatch.count(to)) {
                            b.patchValues.push_back(to + " " + render(*b.prog, b.prog->at(b.prog->at(app).first).next));
                            return false;
                        }
                        if (!engine.empty() && to == name && lib < tc::libStaticCount() && name != "cps" && name != "unit" && tc::trackerLibIssue(lib, 8)) known = false;
                        if (!known) b.dropped.push_back(name);
                        return known;
                    }};
        if (!rw.walk(b.prog->at(root).first)) return b.failed = "nothing the Tracker can play", false;
        tc::Error c;
        if (!tc::checkBlock(*b.prog, slot, c)) return b.failed = c.msg, false;
        return true;
    }
    return b.failed = "too many unknown names", false;
}

uint16_t rootOf(const Block& b) { return b.prog->at(b.prog->block[b.st.slot - 1]).first; }

// ---- reading the songs ---------------------------------------------------------------

string pageName(string s) {
    for (char& c : s)
        if (!isalnum((unsigned char)c) && !strchr("-+@ ", c)) c = '-';
    return s;
}

void readSong(Project& pr, const string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    Song song;
    song.path = path;
    song.name = fs::path(path).stem().string();
    song.text = ss.str();
    const int si = (int)pr.songs.size();
    const vector<Statement> sts = splitSong(song.text);
    std::map<int, int> pageOf;  // scene -> page
    string cps;
    int scenes = 0;
    for (const auto& st : sts) scenes = std::max(scenes, st.scene);
    auto page = [&](int scene) {
        const auto it = pageOf.find(scene);
        if (it != pageOf.end()) return it->second;
        Page pg;
        pg.song = si, pg.scene = scene;
        const string n = scene ? " " + std::to_string(scene) : "";
        pg.name = pageName(song.name.substr(0, 15 - n.size()) + n);
        pr.pages.push_back(pg);
        return pageOf[scene] = (int)pr.pages.size() - 1;
    };
    for (const auto& st : sts) {
        if (st.kind == Statement::Command) {
            song.stops++;
            continue;
        }
        if (st.kind == Statement::Cps) {
            if (cps.empty()) cps = st.body;
            else if (cps != st.body) song.notes.push_back("line " + std::to_string(st.line) + ": a second setcps, (" + st.body +
                                                          "), is left out: a page has one");
            continue;
        }
        if (st.kind == Statement::Let) {
            std::unique_ptr<tc::Program> p(new tc::Program);
            tc::Error e;
            const string t = song.lets + st.body + "\n\n";
            if (tc::parseFile(*p, t.c_str(), (int)t.size(), e)) song.lets = t, song.notes.push_back("lets are written out where they're used");
            else song.left.push_back(where(st) + "\n      " + e.msg);
            continue;
        }
        if (st.kind == Statement::Unknown) {
            song.left.push_back(where(st) + "\n      " + st.why);
            continue;
        }
        if (st.body == "silence") {
            song.stops++;
            continue;
        }
        std::unique_ptr<Block> b(new Block);
        b->st = st, b->song = si;
        vector<string> notes;
        const string body = rewriteText(st.body, notes);
        for (const auto& n : notes) b->remark(n);
        string err;
        if (load(song, *b, body)) {
            if (!gPlayer.run(*b->prog, rootOf(*b), opt.cycles, err,
                             [&](const tc::Event& e) { b->notes.push_back(noteOf(*b->prog, e)); }))
                b->failed = err;
            else if (b->notes.empty()) b->failed = "plays no notes";
        }
        if (!b->failed.empty()) {
            song.left.push_back(where(st) + "\n      " + b->failed);
            continue;
        }
        if (!st.launch.empty() && st.launch != "jumpMod" && st.launch != "jumpIn")
            b->remark(st.launch + " isn't on the Tracker: the block starts at once");
        b->page = page(st.scene);
        pr.blocks.push_back(std::move(b));
    }
    for (auto& pg : pr.pages)
        if (pg.song == si) pg.cps = cps;
    pr.songs.push_back(song);
}

// ---- converting -------------------------------------------------------------------------

void assignSlots(Project& pr, int song) {
    std::map<int, int> sampleSlot, midiSlot;  // original slot (1..16) -> new (0..15)
    std::set<int> usedS, usedM;
    auto blocks = [&](const std::function<void(Block&)>& f) {
        for (auto& b : pr.blocks)
            if (b->song == song && b->failed.empty()) f(*b);
    };
    auto give = [&](std::map<int, int>& m, std::set<int>& used, int slot, int want) {
        if (m.count(slot)) return;
        if (want < 0 || used.count(want))
            for (want = 0; want < 8 && used.count(want);) want++;
        if (want < 8) m[slot] = want, used.insert(want);
    };
    blocks([&](Block& b) {  // the ones that can stay first
        if (b.engine.empty() && b.st.slot <= 8) give(sampleSlot, usedS, b.st.slot, b.st.slot - 1);
        if (!b.engine.empty() && b.st.slot <= 8) give(midiSlot, usedM, b.st.slot, b.st.slot - 1);
    });
    blocks([&](Block& b) {
        auto& m = b.engine.empty() ? sampleSlot : midiSlot;
        give(m, b.engine.empty() ? usedS : usedM, b.st.slot, b.engine.empty() ? -1 : b.st.slot - 9);
        const auto it = m.find(b.st.slot);
        if (it == m.end()) {
            b.failed = "no free track: the song uses more than 8";
            return;
        }
        b.slot = it->second + (b.engine.empty() ? 0 : 8);
        if (b.engine.empty() && b.slot != b.st.slot - 1)
            b.remark("d" + std::to_string(b.st.slot) + " plays on d" + std::to_string(b.slot + 1) + " (samples have d1 to d8)");
    });
}

void classifySounds(Project& pr) {
    for (auto& b : pr.blocks) {
        std::set<string> names, engines;
        bool samples = false, none = false;
        for (const auto& n : b->notes) n.s.empty() ? (void)(none = true) : (void)names.insert(n.s);
        for (const auto& s : names) {
            const auto it = gSynths.find(s);
            if (gFolders.count(s)) samples = true;
            else if (it != gSynths.end()) engines.insert(it->second), pr.swaps[s] = it->second;
            else samples = true, pr.missing.insert(s);
        }
        if (names.empty()) b->failed = "names no sound (s)";
        else if (!engines.empty() && samples) b->failed = "mixes samples and synths in one pattern";
        else if (engines.size() == 1) b->engine = *engines.begin();
        else if (engines.size() > 1) b->engine = "*";
        for (const auto& e : engines)
            if (b->failed.empty() && !idents().find(e.c_str())) b->failed = "no MIDI file for the synth " + e;
        if (none && b->failed.empty()) b->remark("some notes name no sound and are silent");
    }
}

// Gives the instrument its name: base + tail, or with a number where another
// sound has that. One the project already has just like this is used as it is.
void nameIt(Project& pr, std::map<string, string>& taken, Made& m, const string& base, const string& key, const string& tail = "") {
    string t = sameToken(base);
    t = t.substr(0, 15 - tail.size()) + tail;
    const string first = t;
    for (int k = 2;; k++) {
        const auto old = pr.old ? pr.old->sounds.find(t) : std::map<string, std::pair<int, string>>::iterator();
        const bool here = pr.old && old != pr.old->sounds.end();
        m.in.name = t;
        if (here && samePti(old->second.second, m.in)) {
            m.there = true, m.id = old->second.first;
            break;
        }
        if (!here && (!taken.count(t) || taken[t] == key)) break;
        const string n = std::to_string(k);
        t = first.substr(0, 15 - n.size()) + n;
    }
    taken[t] = key;
}

void planSamples(Project& pr, vector<Use>& uses) {
    for (auto& bp : pr.blocks) {
        Block& b = *bp;
        if (!b.failed.empty() || !b.engine.empty()) continue;
        std::map<string, Use> mine;
        for (const auto& n : b.notes) {
            if (n.s.empty() || !gFolders.count(n.s)) continue;
            Use& u = mine[n.s];
            u.b = &b, u.s = n.s;
            u.ns.insert(n.n);
            u.points |= n.points && (n.begin > 0.0001 || n.stop < 0.9999);
            u.unitC |= n.unitC;
        }
        std::map<string, std::set<int>> index;
        soundApps(*b.prog, rootOf(b), [&](uint16_t app) {
            nameStrings(*b.prog, app, [&](uint16_t a) { index[atomName(*b.prog, a)].insert(std::max(0, atomIndex(*b.prog, a))); });
        });
        for (auto& m : mine) {
            Use& u = m.second;
            const Folder& f = gFolders[u.s];
            const int count = (int)f.files.size();
            bool longOne = false, own = true;
            for (int n : u.ns) {
                longOne |= sound(f.dir + "/" + f.files[(size_t)(((n % count) + count) % count)]).seconds() >= kLongSeconds;
                own &= index[u.s].count(n) != 0;
            }
            u.one = (u.points || u.unitC || longOne) && own;
            if (!u.one && (u.points || u.unitC))
                b.remark(u.s + ": n picks the sample while a function cuts it up. The Tracker can't do both: each note plays its sample from the start");
            uses.push_back(u);
        }
    }
    std::map<string, std::set<int>> cut;  // folder -> samples used by n
    for (const auto& u : uses)
        if (!u.one) cut[u.s].insert(u.ns.begin(), u.ns.end());
    // only ever its first sample: an ordinary instrument
    for (auto& u : uses)
        if (!u.one && cut[u.s] == std::set<int>{0}) u.one = true;
    for (auto it = cut.begin(); it != cut.end();) it = it->second == std::set<int>{0} ? cut.erase(it) : std::next(it);

    std::map<string, string> taken;
    std::map<string, std::set<int>> singles;
    for (const auto& u : uses)
        if (u.one)
            for (int n : u.ns) singles[u.s].insert(n % (int)gFolders[u.s].files.size());
    // what a function cuts up or fits to a cycle counts on the sample's whole length
    std::set<std::pair<string, int>> keepWhole;
    for (const auto& u : uses)
        if (u.one && (u.points || u.unitC))
            for (int n : u.ns) keepWhole.insert({u.s, n % (int)gFolders[u.s].files.size()});
    auto trim = [](Made& m) {
        const size_t gone = trimSilence(m.in.clips.back());
        if (gone) m.trimmed++, m.trimmedSeconds += (double)gone / kRate;
    };
    auto addSliced = [&](const string& s) {
        if (pr.sliced.count(s)) return;
        const Folder& f = gFolders[s];
        const int count = (int)f.files.size();
        const std::set<int>& ns = cut[s];
        auto file = [&](int n) { return ((n % count) + count) % count; };
        // as many slices as files, so every n picks what it did; past 48 files a number that keeps the used ones apart
        int slices = count;
        std::map<int, int> at;
        auto fits = [&](int k) {
            at.clear();
            for (int n : ns) {
                const auto r = at.emplace(((n % k) + k) % k, file(n));
                if (r.first->second != file(n)) return false;
            }
            return true;
        };
        if (count > kMaxSlices) {
            for (slices = kMaxSlices; slices > 1 && !fits(slices);) slices--;
            if (!fits(slices)) {
                slices = kMaxSlices;
                pr.warnings.push_back(s + " uses too many of its " + std::to_string(count) + " samples: an instrument has 48. Some notes play another one");
            }
        }
        fits(slices);
        double bytes = 0;
        if (count <= kMaxSlices)
            for (const auto& n : f.files) bytes += sampleSeconds(f.dir + "/" + n) * kRate * 2;
        const bool whole = count <= kMaxSlices && bytes <= kWholeFolderBytes && !opt.usedOnly;
        Made m;
        m.in.sliced = true;
        int used = 0;
        for (int i = 0; i < slices; i++) {
            const int k = whole ? i : at.count(i) ? at[i] : -1;
            m.in.clips.push_back({});
            m.from.push_back("");
            if (k < 0) continue;
            const string path = f.dir + "/" + f.files[(size_t)k];
            const Sound& snd = sound(path);
            if (!snd.err.empty()) {
                pr.warnings.push_back(path + ": " + snd.err);
                continue;
            }
            m.in.clips.back() = snd.pcm;
            trim(m);
            m.from.back() = path;
            used++;
        }
        m.what = s + (whole ? ": all " + std::to_string(count) + " samples" : ": " + std::to_string(used) + " of " + std::to_string(count) + " samples (the ones the code plays)") + ", one per slice";
        nameIt(pr, taken, m, s, s);
        pr.sliced[s] = (int)pr.made.size();
        pr.made.push_back(m);
    };
    auto addSingle = [&](const string& s, int k) {
        if (pr.oneShots.count({s, k})) return;
        const Folder& f = gFolders[s];
        const string path = f.dir + "/" + f.files[(size_t)k];
        Made m;
        const bool plain = k == 0 && !cut.count(s) && singles[s].size() == 1;
        const Sound& snd = sound(path);
        if (!snd.err.empty()) pr.warnings.push_back(path + ": " + snd.err);
        m.in.clips.push_back(snd.pcm);
        m.full = keepWhole.count({s, k}) != 0;
        if (!m.full) trim(m);
        if (m.in.clips[0].empty()) m.in.clips[0].push_back(0);
        m.from = {path};
        m.what = s + ":" + std::to_string(k) + "  " + f.files[(size_t)k];
        nameIt(pr, taken, m, s, path, plain ? "" : std::to_string(k));
        pr.oneShots[{s, k}] = (int)pr.made.size();
        pr.made.push_back(m);
    };
    for (const auto& u : uses)  // names without a number first: they keep the folder's name
        if (!u.one) addSliced(u.s);
    for (const auto& u : uses)
        if (u.one)
            for (int n : u.ns) addSingle(u.s, n % (int)gFolders[u.s].files.size());
}

void finish(Block& b, const string& cpsFound, Project& pr) {
    Page& pg = pr.pages[(size_t)b.page];
    if (!cpsFound.empty()) {
        if (pg.scene || pg.cps.empty()) pg.cps = cpsFound;
        b.remark("`# cps` became the page's setcps");
    }
}

// The parts of a block neither kind of track has: gone, with a remark
bool dropControls(Block& b, Project& pr) {
    tc::Program& p = *b.prog;
    string cps;
    vector<string>& dropped = b.dropped;
    const tc::Identity* id = b.engine.empty() || b.engine == "*" ? nullptr : idents().find(b.engine.c_str());
    bool hasGate = false;
    if (id)
        for (int i = 1; i < p.nodeEnd(); i++) hasGate |= isFn(p, (uint16_t)i, "gatelen");
    Rewriter rw{p, b, nullptr};
    rw.keep = [&](uint16_t app, const string& name) {
        const int lib = (int)p.at(p.at(app).first).a;
        const uint16_t arg = p.at(p.at(app).first).next;
        if (name == "cps") {
            cps = render(p, arg);
            return false;
        }
        if (b.engine.empty()) {
            if (!tc::trackerLibIssue(lib, b.slot)) return true;
            dropped.push_back(name);
            return false;
        }
        if (name == "legato" && hasGate) return false;
        for (const auto& s : kSwaps) {
            if (name != s.from || !swapFits(s, b.engine)) continue;
            if (s.scale && (!id || !id->param(s.to))) break;
            if (s.scale && !scaleValues(p, arg, s.scale == 1 ? to127 : b.engine == "cp303" ? hzToCp303 : hzTo127)) break;
            if (name != s.to) b.remark(name + " became " + s.to);
            renameControl(p, app, s.to);
            return true;
        }
        if (id && sameValues(b.engine) && id->param(name.c_str())) return true;
        const bool sample = name == "cutoff" || name == "lpf" || name == "resonance" || name == "room" || name == "delay" || name == "pan";
        if (!sample && lib < tc::libStaticCount() && !tc::libIsDeviceParam(lib) && !tc::trackerLibIssue(lib, b.slot)) return true;
        dropped.push_back(name);
        return false;
    };
    const uint16_t root = p.block[b.st.slot - 1];
    if (!rw.walk(p.at(root).first)) return b.failed = "nothing is left of it on the Tracker", false;
    if (!dropped.empty()) {
        std::set<string> seen;
        string l;
        for (const auto& d : dropped)
            if (seen.insert(d).second) l += (l.empty() ? "" : ", ") + d;
        b.remark("left out, not on the " + string(b.engine.empty() ? "Tracker: " : "synth (or part of its patch): ") + l);
    }
    if (!b.patchValues.empty()) {
        string l;
        for (const auto& v : b.patchValues) l += (l.empty() ? "" : ", ") + v;
        b.remark("a note carries " + std::to_string(tc::kMaxParamCcs) + " controls. Set these in the " + b.engine + " patch: " + l);
    }
    if (b.engine == "cx7")
        for (const auto& d : dropped)
            if (!d.compare(0, 3, "amp") || !d.compare(0, 3, "mod") || !d.compare(0, 5, "ratio") || !d.compare(0, 2, "eg") || d == "feedback") {
                b.remark("the sound's own settings (amp, ratio, mod, eg...) become a patch with Tracker Synths' cx7_banks.html: paste them there");
                break;
            }
    finish(b, cps, pr);
    return true;
}

double evalCps(const string& cps) {
    if (cps.empty()) return 0.5625;
    std::unique_ptr<tc::Program> p(new tc::Program);
    tc::Error e;
    const string t = "d1 $ s \"x\" # speed (" + cps + ")";
    double v = 0;
    string err;
    if (tc::parseFile(*p, t.c_str(), (int)t.size(), e) && tc::checkBlock(*p, 0, e))
        gPlayer.run(*p, p->at(p->block[0]).first, 1, err, [&](const tc::Event& ev) { v = noteOf(*p, ev).speed; });
    return v > 0 ? v : 0.5625;
}

void convertNames(Block& b, Project& pr, const vector<Use>& uses) {
    tc::Program& p = *b.prog;
    const double cps = pr.pages[(size_t)b.page].cpsValue;
    if (!b.engine.empty()) {
        soundApps(p, rootOf(b), [&](uint16_t app) {
            nameStrings(p, app, [&](uint16_t a) {
                const auto it = gSynths.find(atomName(p, a));
                if (it == gSynths.end()) return;
                p.at(a).kind = tc::Kind::MWord;
                p.at(a).a = (uint32_t)p.intern(it->second.c_str(), (int)it->second.size());
                p.at(a).b = 0, p.at(a).flags = 0;
            });
        });
        return;
    }
    bool otherN = false;  // an `n` besides the name's own number
    for (int i = 1; i < p.nodeEnd(); i++) otherN |= isFn(p, (uint16_t)i, "n");
    vector<uint16_t> apps;
    soundApps(p, rootOf(b), [&](uint16_t app) { apps.push_back(app); });
    for (const uint16_t app : apps) {
        vector<double> rates;
        nameStrings(p, app, [&](uint16_t a) {
            const string s = atomName(p, a);
            const Use* use = nullptr;
            for (const auto& u : uses)
                if (u.b == &b && u.s == s) use = &u;
            if (!use) return;
            string to;
            uint32_t index = p.at(a).kind == tc::Kind::MWord ? p.at(a).b : 0;
            if (use->one) {
                const int count = (int)gFolders[s].files.size(), k = std::max(0, atomIndex(p, a)) % count;
                const auto it = pr.oneShots.find({s, k});
                if (it == pr.oneShots.end()) return;
                const Made& m = pr.made[(size_t)it->second];
                to = m.in.name;
                index = index && otherN ? 1 : 0;  // name:0 keeps another n from tuning it
                if (use->unitC) rates.push_back((double)m.in.clips[0].size() / kRate * cps);
            } else {
                const auto it = pr.sliced.find(s);
                if (it == pr.sliced.end()) return;
                to = pr.made[(size_t)it->second].in.name;
            }
            p.at(a).kind = tc::Kind::MWord;
            p.at(a).a = (uint32_t)p.intern(to.c_str(), (int)to.size());
            p.at(a).b = index, p.at(a).flags = 0;
        });
        if (rates.empty()) continue;
        // loopAt and splice count in cycles (SuperDirt's unit "c"); the Tracker's speed counts from the
        // sample's own tempo: how many cycles it lasts makes up the difference
        double lo = rates[0], hi = rates[0];
        for (double r : rates) lo = std::min(lo, r), hi = std::max(hi, r);
        if (hi / lo > 1.001) b.remark("samples of different lengths in one looped pattern: only the first is in time");
        if (fabs(rates[0] - 1) < 0.0005) continue;
        const uint16_t op = p.alloc(tc::Kind::Op), sp = expr(p, "speed " + fmt(rates[0]));
        p.at(op).a = (uint32_t)tc::libFind("#", 1);
        p.replace(app, op);
        p.at(app).next = 0;
        p.appendChild(op, app);
        p.appendChild(op, sp);
        b.remark("speed " + fmt(rates[0]) + " keeps the loop in time: the sample lasts that many cycles at this tempo");
    }
}

// Notes sounding together, 1 to 3 (a sample track plays one unless told). A
// cut-up loop's slices overlap a little by themselves (their length is the
// slice's, not the note's): there only code that layers notes counts (jux, off, stack...)
void addVoices(Block& b) {
    if (!b.engine.empty()) return;
    vector<Note> v = b.notes;
    bool loop = false;
    for (const auto& n : v) {
        if (n.cut || n.voices) return;
        loop |= n.unitC;
    }
    std::sort(v.begin(), v.end(), [](const Note& x, const Note& y) { return x.at < y.at; });
    size_t most = 1;
    vector<double> ends;
    for (const auto& n : v) {
        ends.erase(std::remove_if(ends.begin(), ends.end(), [&](double e) { return e <= n.at + 1e-6; }), ends.end());
        ends.push_back(n.end);
        most = std::max(most, ends.size());
    }
    if (loop) most = std::min<size_t>(most, (size_t)tc::voicesNeeded(*b.prog, rootOf(b)));
    if (most < 2) return;
    tc::Program& p = *b.prog;
    uint16_t at = rootOf(b);
    for (;;) {  // the end of the block's `#` chain
        if (p.at(at).kind != tc::Kind::App || !(p.at(at).flags & tc::kDollar)) break;
        at = p.child(at, p.childCount(at) - 1);
    }
    const string n = std::to_string(std::min<size_t>(3, most));
    const uint16_t op = p.alloc(tc::Kind::Op), vo = expr(p, "voices " + n);
    p.at(op).a = (uint32_t)tc::libFind("#", 1);
    p.replace(at, op);
    p.at(at).next = 0;
    p.appendChild(op, at);
    p.appendChild(op, vo);
    if (most > 3) b.remark("up to " + std::to_string(most) + " notes at once: a track plays 3");
}

// ---- comparing with the original -----------------------------------------------------------

struct Host : tc::TrackerHost {
    const Project& pr;
    explicit Host(const Project& p) : pr(p) {}
    int instrumentCount() const override { return (int)std::min<size_t>(pr.made.size(), 127); }
    tc::InstrumentInfo instrument(int i) const override {
        const Instrument& in = pr.made[(size_t)i].in;
        return {true, in.sliced ? tc::InstrKind::Slice : tc::InstrKind::OneShot, (uint8_t)(in.sliced ? in.clips.size() : 0), nullptr};
    }
    int findInstrument(const char* name) const override {
        for (size_t i = 0; i < pr.made.size() && i < 127; i++)
            if (!strcasecmp(pr.made[i].in.name.c_str(), name)) return (int)i;
        return -1;
    }
    uint8_t volumeStep(int, float) const override { return 50; }
};

struct Heard {
    double at;
    string what;
    double pitch, begin, end;
    bool operator<(const Heard& o) const {
        if (fabs(at - o.at) > 1e-7) return at < o.at;
        if (what != o.what) return what < o.what;
        if (fabs(pitch - o.pitch) > 0.03) return pitch < o.pitch;
        return begin < o.begin - 1e-4;
    }
};

void compare(Project& pr, Block& b) {
    const double cps = pr.pages[(size_t)b.page].cpsValue;
    vector<Heard> want, got;
    int missing = 0;
    for (const auto& n : b.notes) {
        if (!b.engine.empty()) {
            const double m = 60 + n.note + n.n + (lround(n.oct) - 1) * 12;
            want.push_back({n.at, gSynths[n.s], std::min(127.0, std::max(0.0, (double)lround(m))), 0, 1});
            continue;
        }
        const auto f = gFolders.find(n.s);
        if (n.s.empty() || n.speed == 0) continue;
        if (f == gFolders.end()) {
            missing++;
            continue;
        }
        const int count = (int)f->second.files.size();
        const string path = f->second.dir + "/" + f->second.files[(size_t)(((n.n % count) + count) % count)];
        double rate = fabs(n.speed);
        if (n.unitC) rate *= sound(path).seconds() * cps;
        want.push_back({n.at, path, std::min(60.0, std::max(-60.0, n.note + 12 * log2(rate))), n.begin, n.stop});
    }
    std::unique_ptr<tc::Program> p(new tc::Program);
    tc::Error e;
    if (!tc::parseFile(*p, b.code.c_str(), (int)b.code.size(), e) || !tc::checkBlock(*p, b.slot, e) ||
        !tc::trackerCheck(*p, b.slot, e)) {
        b.failed = string("the converted code isn't valid: ") + e.msg;
        return;
    }
    Host host(pr);
    static tc::TrackerMapper mapper;
    mapper.init(&host, kRate);
    mapper.setIdentities(&idents());
    string err;
    const bool ok = gPlayer.run(*p, p->at(p->block[b.slot]).first, opt.cycles, err, [&](const tc::Event& ev) {
        tc::Entry en;
        memset((void*)&en, 0, sizeof en);
        const double len = (val(ev.whole.e) - val(ev.whole.s)) * kRate / cps;
        if (!mapper.map(*p, b.slot, ev, (float)(kRate / cps), (float)len, en)) return;
        Heard h{val(ev.whole.s), "", en.note - 60.0, 0, 1};
        if (!b.engine.empty()) {
            h.what = noteOf(*p, ev).s;
            h.pitch = en.note;
        } else {
            const Made& m = pr.made[en.chan];
            size_t slice = 0;
            for (int i = 0; i < en.nmods; i++) {
                const uint16_t v = en.modVal[i];
                switch ((tc::TMod)en.modId[i]) {
                    case tc::TMod::Slice: slice = v; break;
                    case tc::TMod::FineTune: h.pitch += (int16_t)v / 100.0; break;
                    case tc::TMod::Begin: h.begin = v / 65535.0; break;
                    case tc::TMod::End: h.end = v / 65535.0; break;
                    default: break;
                }
            }
            h.what = m.from[slice];
        }
        got.push_back(h);
    });
    if (!ok) {
        b.failed = err;
        return;
    }
    if (missing) b.remark(std::to_string(missing) + " of " + std::to_string(b.notes.size()) + " notes are silent: their sample folder wasn't found");
    std::sort(want.begin(), want.end());
    std::sort(got.begin(), got.end());
    int bad = want.size() > got.size() ? (int)(want.size() - got.size()) : (int)(got.size() - want.size());
    string first;
    for (size_t i = 0; i < want.size() && i < got.size(); i++) {
        const Heard &w = want[i], &g = got[i];
        if (fabs(w.at - g.at) < 1e-6 && w.what == g.what && fabs(w.pitch - g.pitch) < 0.03 && fabs(w.begin - g.begin) < 1e-3 &&
            fabs(w.end - g.end) < 1e-3)
            continue;
        if (!bad || first.empty())
            first = "cycle " + fmt(w.at, 3) + ": " + fs::path(w.what).filename().string() + " " + fmt(w.pitch, 2) + " from " + fmt(w.begin, 3) +
                    " became " + fs::path(g.what).filename().string() + " " + fmt(g.pitch, 2) + " from " + fmt(g.begin, 3);
        bad++;
    }
    pr.compared += (int)want.size();
    pr.differ += std::min(bad, (int)want.size());
    if (bad) b.remark("DIFFERS from the original in " + std::to_string(bad) + " of " + std::to_string(want.size()) + " notes" + (first.empty() ? "" : " (" + first + ")"));
    if (mapper.warnings(b.slot).droppedMods) b.remark("more effects on a note than the Tracker takes: it leaves some out");
    if (mapper.warnings(b.slot).filterClash) b.remark("two filters on a note: the Tracker has one, the last one plays");
}

// ---- writing --------------------------------------------------------------------------------

bool writeText(const string& path, const string& text) {
    std::ofstream f(path, std::ios::binary);
    f << text;
    f.close();
    return !f.fail();
}

void placeInstruments(Project& pr) {
    // a page's sounds in one bank where they fit
    std::map<string, int> byName;
    for (size_t i = 0; i < pr.made.size(); i++) {
        byName[pr.made[i].in.name] = (int)i;
        if (!pr.made[i].there) pr.made[i].id = -1;
    }
    bool taken[tc::kBankSounds] = {};
    int used[tc::kBanks] = {};
    for (int i = 0; i < tc::kBankSounds; i++)
        if (pr.old && pr.old->used[i]) taken[i] = true, used[tc::bankOf(i)]++;
    for (size_t pi = 0; pi < pr.pages.size(); pi++) {
        Page& pg = pr.pages[pi];
        vector<int> mine;
        for (auto& b : pr.blocks) {
            if (b->page != (int)pi || !b->failed.empty() || !b->engine.empty()) continue;
            std::unique_ptr<tc::Program> p(new tc::Program);
            tc::Error e;
            if (!tc::parseFile(*p, b->code.c_str(), (int)b->code.size(), e) || !tc::checkBlock(*p, b->slot, e)) continue;
            soundApps(*p, p->at(p->block[b->slot]).first, [&](uint16_t app) {
                nameStrings(*p, app, [&](uint16_t a) {
                    const auto it = byName.find(atomName(*p, a));
                    if (it != byName.end() && std::find(mine.begin(), mine.end(), it->second) == mine.end()) mine.push_back(it->second);
                });
            });
        }
        int fresh = 0;
        for (int i : mine) pg.memory += memoryOf(pr.made[(size_t)i].in), fresh += pr.made[(size_t)i].id < 0;
        int bank = 0;
        while (bank < tc::kBanks - 1 && used[bank] + fresh > tc::kBankSlots) bank++;
        for (int i : mine) {
            Made& m = pr.made[(size_t)i];
            if (m.id >= 0) continue;
            while (bank < tc::kBanks && used[bank] == tc::kBankSlots) bank++;
            if (bank == tc::kBanks) {
                pr.noRoom = true, pr.warnings.push_back("no room for " + m.in.name + ": a project has 384 instruments");
                break;
            }
            int slot = 0;
            while (taken[tc::soundId(bank, slot)]) slot++;
            m.id = tc::soundId(bank, slot), taken[m.id] = true, used[bank]++;
        }
        pg.bank = mine.empty() ? 0 : std::max(0, tc::bankOf(std::max(0, pr.made[(size_t)mine[0]].id)));
        if (pg.memory > kPageMemory)
            pr.warnings.push_back("page " + pg.name + " names " + fmt(pg.memory / 1048576, 1) +
                                  " MB of sounds; an Original Tracker holds 7.5 MB at a time. Split the page, or use --used-only");
    }
}

string caseless(const string& dir, const string& name) {  // as the card's file system finds it; name if it isn't there
    std::error_code ec;
    if (fs::exists(dir + "/" + name, ec)) return name;
    for (const auto& n : sortedFiles(dir))
        if (!strcasecmp(n.c_str(), name.c_str())) return n;
    return name;
}

bool isType(const string& file, const char* ext) { return !strcasecmp(fs::path(file).extension().string().c_str(), ext); }

string readText(const string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool readExisting(const string& dir, Existing& o, string& err) {
    if (!fs::is_directory(dir)) return err = "no such folder", false;
    o.pages = caseless(dir, "Pages"), o.instruments = caseless(dir, "instruments"), o.midi = caseless(dir, "Midi");
    const bool hasPages = fs::is_directory(dir + "/" + o.pages);
    if (!hasPages && !fs::is_directory(dir + "/" + o.instruments) && !fs::exists(dir + "/" + caseless(dir, "project.mt")))
        return err = "isn't a Tracker project (no Pages, instruments or project.mt in it)", false;
    for (const auto& n : sortedFiles(dir))
        if ((isType(n, ".tidal") && strcasecmp(n.c_str(), "lets.tidal")) || !strcasecmp(n.c_str(), "pages.txt"))
            return err = "has the layout of an earlier version (" + n + "). Change something in it, save it, and import again", false;
    if (hasPages)
        for (const auto& n : sortedFiles(dir + "/" + o.pages)) {
            if (n[0] == '.' || !isType(n, ".tidal")) continue;
            if (!isdigit((unsigned char)n[0]) || !isdigit((unsigned char)n[1])) return err = "a page without a two-digit number: " + n, false;
            o.count++, o.next = std::max(o.next, atoi(n.c_str()) + 1);
        }
    o.lets = readText(dir + "/" + caseless(dir, "lets.tidal"));
    for (char c : readText(dir + "/" + caseless(dir, "banks.txt")))
        if (isalpha((unsigned char)c)) o.banks += c;
    for (int bank = 0; bank < tc::kBanks; bank++) {
        string d = dir + "/" + o.instruments;
        if (bank) d += "/" + caseless(d, string(1, tc::bankLetter(bank)));
        for (const auto& n : sortedFiles(d)) {  // "N <name>.pti"
            if (!isType(n, ".pti") || !isdigit((unsigned char)n[0])) continue;
            const size_t digits = isdigit((unsigned char)n[1]) ? 2 : 1;
            const int at = atoi(n.substr(0, digits).c_str()) - 1;
            if (n[digits] != ' ' || at < 0 || at >= tc::kBankSlots) continue;
            const int id = tc::soundId(bank, at);
            o.used[id] = true;
            desk::Pti p;
            string e;
            if (desk::readPti(d + "/" + n, p, e, false)) o.sounds.emplace(p.token, std::make_pair(id, d + "/" + n));
        }
    }
    return true;
}

// Only new files; on an error they go again
bool addToProject(Project& pr, const string& rep, string& reportPath) {
    const Existing& o = *pr.old;
    vector<string> made;
    std::error_code ec;
    string err;
    auto fail = [&](const string& what) {
        for (const auto& f : made) fs::remove(f, ec);
        fprintf(stderr, "can't write %s\n", what.c_str());
        return false;
    };
    auto fresh = [&](const string& path, const std::function<bool()>& write) {
        if (fs::exists(path)) return false;  // never over a file that is there
        made.push_back(path);
        return write();
    };
    for (const auto& m : pr.made) {
        if (m.id < 0 || m.there) continue;
        string dir = pr.dir + "/" + o.instruments;
        if (tc::bankOf(m.id)) dir += "/" + caseless(dir, string(1, tc::bankLetter(tc::bankOf(m.id))));
        fs::create_directories(dir, ec);
        const string path = dir + "/" + std::to_string(tc::bankSlot(m.id) + 1) + " " + m.in.name + ".pti";
        if (!fresh(path, [&] { return writePti(path, m.in, err); })) return fail(path);
    }
    for (const auto& s : pr.swaps) {
        const string path = pr.dir + "/" + o.midi + "/" + s.second + ".txt";
        if (!gOurEngines.count(s.second) || std::find(made.begin(), made.end(), path) != made.end()) continue;
        if (fs::exists(pr.dir + "/" + o.midi + "/" + caseless(pr.dir + "/" + o.midi, s.second + ".txt"))) continue;  // unreadable, but the project's
        fs::create_directories(pr.dir + "/" + o.midi, ec);
        if (!fresh(path, [&] { return fs::copy_file(opt.midi + "/" + s.second + ".txt", path, ec); })) return fail(path);
    }
    const string kept = pr.dir + "/original";
    fs::create_directories(kept, ec);
    for (size_t i = 0; i < pr.songs.size(); i++) {
        string n = pr.songs[i].name;
        for (int k = 2; fs::exists(kept + "/" + n + ".txt") || fs::exists(kept + "/" + n + "-conversion.txt"); k++) n = pr.songs[i].name + " " + std::to_string(k);
        const string path = kept + "/" + n + ".txt", rp = kept + "/" + n + "-conversion.txt";
        if (!fresh(path, [&] { return writeText(path, pr.songs[i].text); })) return fail(path);
        if (!i) {
            if (!fresh(rp, [&] { return writeText(rp, rep); })) return fail(rp);
            reportPath = rp;
        }
    }
    fs::create_directories(pr.dir + "/" + o.pages, ec);
    string banks = o.banks.substr(0, (size_t)o.count);
    banks.resize((size_t)o.count, 'A');
    const bool hadBanks = !o.banks.empty();
    for (size_t i = 0; i < pr.pages.size(); i++) {
        char num[16];
        snprintf(num, sizeof num, "%02d-", o.next + (int)i);
        const string path = pr.dir + "/" + o.pages + "/" + num + pr.pages[i].name + ".tidal";
        if (!fresh(path, [&] { return writeText(path, pr.pages[i].text); })) return fail(path);
        banks += tc::bankLetter(pr.pages[i].bank);
    }
    if (hadBanks || banks.find_first_not_of('A') != string::npos) {
        const string path = pr.dir + "/" + caseless(pr.dir, "banks.txt"), tmp = path + ".tmp";
        if (!writeText(tmp, banks + "\n")) return fs::remove(tmp, ec), fail(path);
        fs::rename(tmp, path, ec);
        if (ec) return fs::remove(tmp, ec), fail(path);
    }
    return true;
}

bool writeProject(Project& pr) {
    std::error_code ec;
    if (fs::exists(pr.dir)) {
        if (!opt.force) return fprintf(stderr, "%s already exists (--force writes it again)\n", pr.dir.c_str()), false;
        if (!fs::exists(pr.dir + "/conversion.txt"))
            return fprintf(stderr, "%s isn't one of this converter's projects: left alone\n", pr.dir.c_str()), false;
        for (const char* d : {"Pages", "instruments", "Midi", "original"}) fs::remove_all(pr.dir + "/" + d, ec);
        fs::remove(pr.dir + "/banks.txt", ec);
    }
    fs::create_directories(pr.dir + "/Pages", ec);
    fs::create_directories(pr.dir + "/instruments", ec);
    fs::create_directories(pr.dir + "/original", ec);
    if (ec) return fprintf(stderr, "can't write in %s\n", pr.dir.c_str()), false;
    bool ok = true;
    string err;
    for (const auto& m : pr.made) {
        if (m.id < 0) continue;
        const string dir = pr.dir + "/instruments" + tc::bankFolder(tc::bankOf(m.id));
        fs::create_directories(dir, ec);
        if (!writePti(dir + "/" + std::to_string(tc::bankSlot(m.id) + 1) + " " + m.in.name + ".pti", m.in, err)) {
            pr.warnings.push_back(m.in.name + ": " + err);
            ok = false;
        }
    }
    string banks;
    bool allA = true;
    for (size_t i = 0; i < pr.pages.size(); i++) {
        const Page& pg = pr.pages[i];
        char num[8];
        snprintf(num, sizeof num, "%02d-", (int)i + 1);
        ok &= writeText(pr.dir + "/Pages/" + num + pg.name + ".tidal", pg.text);
        banks += tc::bankLetter(pg.bank);
        allA &= pg.bank == 0;
    }
    if (!allA) ok &= writeText(pr.dir + "/banks.txt", banks + "\n");
    std::set<string> engines;
    for (const auto& s : pr.swaps) engines.insert(s.second);
    for (const auto& e : engines) {
        if (!gOurEngines.count(e)) continue;  // the card's /Tidal has it, maybe with your changes
        fs::create_directories(pr.dir + "/Midi", ec);
        fs::copy_file(opt.midi + "/" + e + ".txt", pr.dir + "/Midi/" + e + ".txt", fs::copy_options::overwrite_existing, ec);
    }
    for (const auto& s : pr.songs) ok &= writeText(pr.dir + "/original/" + s.name + ".txt", s.text);
    ok &= writeProjectFile(pr.dir + "/project.mt", pr.name, pr.pages.empty() ? 130 : pr.pages[0].cpsValue * 240);
    return ok;
}

string report(const Project& pr) {
    string r = pr.name + "\n" + string(pr.name.size(), '=') + "\n\n";
    int blocks = 0, left = 0;
    for (const auto& b : pr.blocks) blocks += b->failed.empty();
    for (const auto& s : pr.songs) left += (int)s.left.size();
    double bytes = 0;
    int ins = 0;
    for (const auto& m : pr.made) bytes += memoryOf(m.in), ins += m.id >= 0;
    r += std::to_string(blocks) + " blocks on " + std::to_string(pr.pages.size()) + " page" + (pr.pages.size() == 1 ? "" : "s") + ", " +
         std::to_string(ins) + " instruments (" + fmt(bytes / 1048576, 1) + " MB of sample memory), " + std::to_string(left) +
         " pieces of code not converted.\n";
    r += "Compared with the original over " + std::to_string(opt.cycles) + " cycles: " + std::to_string(pr.compared) + " notes, " +
         (pr.differ ? std::to_string(pr.differ) + " differ (marked below)" : string("all the same sample, pitch and time")) + ".\n";
    if (!pr.swaps.empty()) {
        r += "\nSynths, now MIDI blocks for Tracker Synths on a Mini or Tracker+ (set the patches there):\n";
        std::set<string> extra;
        for (const auto& s : pr.swaps) {
            r += "  " + s.first + " -> " + s.second + "\n";
            if (s.second == "cp303" || s.second == "cpiano" || s.second == "cx7") extra.insert(s.second);
        }
        for (const auto& e : extra)
            r += "  " + e + " isn't one of the module's first eight engines: put it on a synth there, on channel " + std::to_string(idents().find(e.c_str())->chan[0] + 1) + "\n";
        std::map<int, string> on;
        for (const auto& s : pr.swaps) {
            const auto it = on.emplace(idents().find(s.second.c_str())->chan[0], s.second);
            if (it.first->second != s.second)
                r += "  " + s.second + " and " + it.first->second + " are both on channel " + std::to_string(it.first->first + 1) + ": move one, there and in Config > MIDI devices\n";
        }
    }
    if (!pr.missing.empty()) {
        r += "\nSILENT, no sample folder or synth found for:";
        for (const auto& m : pr.missing) r += " " + m;
        r += opt.samples.empty() ? "\nNo folder of samples was given (--samples, or \"Add a folder\" in the desktop app).\n"
                                 : "\nThey aren't in the project's instruments. Folders searched:\n";
        for (const auto& d : opt.samples) r += "  " + d + "\n";
    }
    if (!pr.warnings.empty()) {
        r += "\nLook at:\n";
        for (const auto& w : pr.warnings) r += "  " + w + "\n";
    }
    for (size_t si = 0; si < pr.songs.size(); si++) {
        const Song& s = pr.songs[si];
        r += "\n" + s.name + ".tidal\n" + string(s.name.size() + 6, '-') + "\n";
        for (const auto& pg : pr.pages)
            if (pg.song == (int)si) r += "Page " + pg.name + ": setcps " + (pg.cps.empty() ? "(135/60/4), Tidal's default" : pg.cps) + ", " + fmt(pg.memory / 1048576, 1) + " MB\n";
        for (const auto& b : pr.blocks) {
            if (b->song != (int)si || !b->failed.empty() || b->remarks.empty()) continue;
            r += "  line " + std::to_string(b->st.line) + ", " + tc::slotPrefix(b->slot) + std::to_string(tc::slotNumber(b->slot)) + "\n";
            for (const auto& m : b->remarks) r += "      " + m + "\n";
        }
        std::set<string> seen;
        for (const auto& n : s.notes)
            if (seen.insert(n).second) r += "  " + n + "\n";
        if (s.stops) r += "  " + std::to_string(s.stops) + " silence and hush lines are left out (mute tracks with the pads)\n";
        if (!s.left.empty()) r += "  Not converted:\n";
        for (const auto& l : s.left) r += "    " + l + "\n";
    }
    if (ins) {
        r += "\nInstruments\n-----------\n";
        int trimmed = 0;
        double seconds = 0;
        string full;
        for (const auto& m : pr.made) {
            if (m.id < 0 || m.there) continue;
            trimmed += m.trimmed, seconds += m.trimmedSeconds;
            if (m.full) full += " " + m.in.name;
        }
        if (trimmed) r += "Silence at the start and end is gone: " + fmt(seconds, 2) + " s, from " + std::to_string(trimmed) + (trimmed == 1 ? " sample.\n" : " samples.\n");
        if (!full.empty()) r += "Kept at full length, because the code cuts them up or loops them:" + full + "\n";
        for (const auto& m : pr.made)
            if (m.id >= 0) r += string(1, tc::bankLetter(tc::bankOf(m.id))) + std::to_string(tc::bankSlot(m.id) + 1) + " " + m.in.name + "  <-  " + m.what + (m.there ? " (the project has it already)" : "") + "\n";
    }
    return r;
}

bool convert(const vector<string>& songs, const string& name) {
    Project pr;
    pr.name = name;
    pr.dir = opt.out + "/" + name;
    if (!opt.addTo.empty()) {
        pr.dir = opt.addTo;
        while (pr.dir.size() > 1 && pr.dir.back() == '/') pr.dir.pop_back();
        pr.old.reset(new Existing);
        string err;
        if (!readExisting(pr.dir, *pr.old, err)) return fprintf(stderr, "%s: %s\n", pr.dir.c_str(), err.c_str()), false;
    } else if (opt.newName) {
        for (int k = 2; fs::exists(pr.dir); k++) pr.name = name + " " + std::to_string(k), pr.dir = opt.out + "/" + pr.name;
    }
    tc::libClearDeviceParams();
    idents().registerParams();
    for (const auto& s : songs) readSong(pr, s);
    if (pr.pages.size() + (pr.old ? (size_t)pr.old->count : 0) > 32 || (pr.old && pr.old->next + pr.pages.size() > 100))
        return fprintf(stderr, "%s: more than 32 pages\n", name.c_str()), false;
    if (pr.pages.empty() && (pr.old || opt.newName)) {  // (without them the project still says what is wrong)
        fprintf(stderr, "%s: nothing in it could be converted\n", name.c_str());
        for (const auto& s : pr.songs)
            for (const auto& l : s.left) fprintf(stderr, "  %s\n", l.c_str());
        return false;
    }
    classifySounds(pr);
    for (size_t i = 0; i < pr.songs.size(); i++) assignSlots(pr, (int)i);
    vector<Use> uses;
    planSamples(pr, uses);
    for (auto& b : pr.blocks)
        if (b->failed.empty()) dropControls(*b, pr);
    for (auto& pg : pr.pages) {
        pg.cpsValue = evalCps(pg.cps);
        for (const auto& b : pr.blocks)  // `(` around a sum, as setcps needs
            if (&pr.pages[(size_t)b->page] == &pg && !pg.cps.empty() && pg.cps[0] != '(' && pg.cps.find_first_of("/*+- ") != string::npos) pg.cps = "(" + pg.cps + ")";
    }
    for (auto& b : pr.blocks) {
        if (!b->failed.empty()) continue;
        convertNames(*b, pr, uses);
        addVoices(*b);
        b->code = statement(*b, b->slot, render(*b->prog, rootOf(*b)));
        compare(pr, *b);
    }
    for (auto& b : pr.blocks)
        if (!b->failed.empty()) pr.songs[(size_t)b->song].left.push_back(where(b->st) + "\n      " + b->failed);
    placeInstruments(pr);
    // the pages, written the way the editor writes them
    for (size_t i = 0; i < pr.pages.size(); i++) {
        Page& pg = pr.pages[i];
        string t = "setcps " + (pg.cps.empty() ? string("(135/60/4)") : pg.cps) + "\n";
        int n = 0;
        for (const auto& b : pr.blocks)
            if (b->page == (int)i && b->failed.empty()) t += "\n" + b->st.comment + b->code + "\n", n++;
        std::unique_ptr<tc::Program> p(new tc::Program);
        tc::Error e;
        vector<char> buf(65536);
        tc::Renderer r(buf.data(), (int)buf.size());
        const string lets = pr.old ? pr.old->lets : "";  // a page shares its room with them
        if ((!lets.empty() && !tc::parseFile(*p, lets.c_str(), (int)lets.size(), e)) || !tc::parseFile(*p, t.c_str(), (int)t.size(), e, !lets.empty())) {
            if (pr.old) return fprintf(stderr, "page %s doesn't fit with the project's lets: %s\n", pg.name.c_str(), e.msg), false;
            pr.warnings.push_back("page " + pg.name + " won't load: " + e.msg);
            pg.text = t;
            continue;
        }
        const int len = r.file(*p, tc::Renderer::FilePart::Code);
        pg.text = string(buf.data(), len);
        if (len > 16000) pr.warnings.push_back("page " + pg.name + " is longer than the Tracker's 16 KB");
    }
    const string rep = report(pr);
    string reportPath = pr.dir + "/conversion.txt";
    if (pr.old) {
        if (pr.noRoom) return fprintf(stderr, "no room: a project has %d instruments\n", tc::kBankSounds), false;
        if (!addToProject(pr, rep, reportPath)) return false;
    } else {
        if (!writeProject(pr)) return false;
        writeText(reportPath, report(pr));  // (writing may have found more to say)
    }
    int blocks = 0, left = 0;
    for (const auto& b : pr.blocks) blocks += b->failed.empty();
    for (const auto& s : pr.songs) left += (int)s.left.size();
    printf("%-18s %2d pages %3d blocks %3d instruments %6d notes compared, %d differ, %d pieces not converted\n", name.c_str(), (int)pr.pages.size(), blocks,
           (int)std::count_if(pr.made.begin(), pr.made.end(), [](const Made& m) { return m.id >= 0; }), pr.compared, pr.differ, left);
    if (!pr.missing.empty()) {
        printf("  silent, no sample folder found for:");
        for (const auto& m : pr.missing) printf(" %s", m.c_str());
        printf("\n");
    }
    if (pr.old || opt.newName)  // for the desktop app
        printf("project: %s\npage: %d\nreport: %s\n", pr.dir.c_str(), pr.old ? pr.old->count + 1 : 1, reportPath.c_str());
    return true;
}

// No page yet: the first import becomes page 1
bool createEmpty(const string& name) {
    const string dir = opt.out + "/" + name;
    std::error_code ec;
    if (fs::exists(dir)) return fprintf(stderr, "%s already exists\n", dir.c_str()), false;
    for (const char* d : {"Pages", "instruments"})
        if (fs::create_directories(dir + "/" + d, ec); ec) return fprintf(stderr, "can't write in %s\n", dir.c_str()), false;
    if (!writeProjectFile(dir + "/project.mt", name, 130)) return fprintf(stderr, "can't write in %s\n", dir.c_str()), false;
    printf("%s, with no code yet\nproject: %s\n", name.c_str(), dir.c_str());
    return true;
}

void usage() {
    fputs("tidal2tracker [options] song.tidal ... (or a folder of them)\n"
          "  --samples DIR     a folder of sample folders, as SuperDirt loads them (repeat for more)\n"
          "  --out DIR         where the project folders go (default: here)\n"
          "  --into NAME       all songs in one project of that name, a page or more each\n"
          "                    (without it: a project per song)\n"
          "  --add-to PROJECT  new pages in this project; what it has stays as it is\n"
          "  --new NAME        a project of that name with no code yet, for --add-to (no songs then)\n"
          "  --synth NAME=ENG  play a synth with this engine: acd chip cp303 cpiano cx7 dirt fat perc phz vap wtfm\n"
          "  --used-only       take only the samples the code plays, not whole small folders\n"
          "  --cycles N        how many cycles to read and compare (default 128)\n"
          "  --midi DIR        the engines' MIDI files (default: beside the program)\n"
          "  --tidal DIR       the card's Tidal folder: its MIDI files come before those\n"
          "  --new-name        a number after the project's name if the folder exists\n"
          "  --force           write a converted project again\n", stderr);
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(1, _O_BINARY), _setmode(2, _O_BINARY);  // the app reads it
    for (int i = 1; i < argc; i++)
        for (char* c = argv[i]; *c; c++)
            if (*c == '\\') *c = '/';
#endif
    for (int i = 1; i < argc; i++) {
        const string a = argv[i];
        auto next = [&]() -> string {
            if (i + 1 >= argc) usage(), exit(2);
            return argv[++i];
        };
        if (a == "--samples") {
            opt.samples.push_back(next());
            if (!fs::is_directory(opt.samples.back())) return fprintf(stderr, "--samples %s: no such folder\n", opt.samples.back().c_str()), 1;
        }
        else if (a == "--out") opt.out = next();
        else if (a == "--into") opt.into = next();
        else if (a == "--midi") opt.midi = next();
        else if (a == "--add-to") opt.addTo = next();
        else if (a == "--new") opt.create = next();
        else if (a == "--tidal") opt.tidal = next();
        else if (a == "--new-name") opt.newName = true;
        else if (a == "--force") opt.force = true;
        else if (a == "--used-only") opt.usedOnly = true;
        else if (a == "--cycles") opt.cycles = std::max(1, std::min(1000, atoi(next().c_str())));
        else if (a == "--synth") {
            const string v = next();
            const size_t e = v.find('=');
            if (e == string::npos) return usage(), 2;
            gSynths[v.substr(0, e)] = v.substr(e + 1);
        } else if (a[0] == '-') return usage(), 2;
        else if (fs::is_directory(a)) {
            for (const auto& f : sortedFiles(a))
                if (fs::path(f).extension() == ".tidal") opt.songs.push_back(a + "/" + f);
        } else opt.songs.push_back(a);
    }
    if (!opt.create.empty()) return opt.songs.empty() && opt.addTo.empty() ? !createEmpty(opt.create) : (usage(), 2);
    if (opt.songs.empty()) return usage(), 2;
    if (opt.midi.empty()) {
        std::error_code ec;
#ifdef _WIN32
        wchar_t self[4096] = {};
        GetModuleFileNameW(nullptr, self, 4095);
        const fs::path exe = self;
#else
        const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
#endif
        for (const fs::path& d : {exe.parent_path() / "midi", exe.parent_path().parent_path() / "midi"})
            if (opt.midi.empty() && fs::is_directory(d)) opt.midi = d.generic_string();
    }
    // the project's own MIDI files, the card's, then ours: the first of a name counts, as on the Tracker
    // (of ours only the engines the songs need: the set holds 16, and the card may have a rig of its own)
    std::set<string> needed;
    for (const auto& s : opt.songs) {
        const string text = readText(s);
        for (const auto& y : gSynths)
            if (text.find(y.first) != string::npos) needed.insert(y.second);
    }
    auto midiFiles = [&](const string& dir, bool ours) {
        for (const auto& f : sortedFiles(dir)) {
            if (f[0] == '.' || !isType(f, ".txt")) continue;
            const string text = readText(dir + "/" + f), name = fs::path(f).stem().string();
            if (ours && (!needed.count(name) || idents().find(name.c_str()))) continue;
            const int before = idents().count();
            tc::IdentError e;
            if (idents().load(text.c_str(), (int)text.size(), e)) {
                if (ours && idents().count() > before) gOurEngines.insert(name);
            } else if (!idents().find(name.c_str())) {  // (else: an earlier one goes before it)
                fprintf(stderr, "%s:%d: %s\n", f.c_str(), e.line, e.msg);
            }
        }
    };
    if (!opt.addTo.empty()) midiFiles(opt.addTo + "/" + caseless(opt.addTo, "Midi"), false);
    if (!opt.tidal.empty()) midiFiles(opt.tidal + "/" + caseless(opt.tidal, "Midi"), false);
    midiFiles(opt.midi, true);
    for (const auto& s : gSynths)
        if (needed.count(s.second) && !idents().find(s.second.c_str())) return fprintf(stderr, "no engine %s (for %s) in %s\n", s.second.c_str(), s.first.c_str(), opt.midi.c_str()), 1;
    for (const auto& d : opt.samples) {
        if (!fs::is_directory(d)) return fprintf(stderr, "no folder %s\n", d.c_str()), 1;
        scanSamples(d);
    }
    for (const auto& s : opt.songs)
        if (!std::ifstream(s)) return fprintf(stderr, "can't open %s\n", s.c_str()), 1;
    bool ok = true;
    if (!opt.addTo.empty()) ok = convert(opt.songs, pageName(fs::path(opt.songs[0]).stem().string()));
    else if (!opt.into.empty()) ok = convert(opt.songs, opt.into);
    else
        for (const auto& s : opt.songs) ok &= convert({s}, pageName(fs::path(s).stem().string()));
    return ok ? 0 : 1;
}
