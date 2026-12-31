// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See project.h.
#include "project.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>

#include "check.h"
#include "os.h"
#include "parse.h"
#include "render.h"

namespace desk {

// ---- files ---------------------------------------------------------------------

bool isDir(const std::string& path) {
    struct stat st;
#ifdef _WIN32
    if (path.size() == 2 && path[1] == ':') return isDir(path + "/");
    if (path.size() > 3 && path.back() == '/') return isDir(path.substr(0, path.size() - 1));  // (its stat finds none with a / at the end)
#endif
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool readText(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f || isDir(path)) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return !f.bad();
}

bool writeText(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary);
        f << text;
        f.close();
        if (f.fail()) {
            unlink(tmp.c_str());
            return false;
        }
    }
    if (proto::replaceFile(tmp, path)) return true;
    unlink(tmp.c_str());
    return false;
}

std::vector<std::string> listDir(const std::string& dir) {
    std::vector<std::string> v;
#ifdef _WIN32
    if (dir == "/") {  // the drives, for the song page
        for (int i = 0; i < 26; i++)
            if (GetLogicalDrives() >> i & 1) v.push_back(std::string(1, (char)('A' + i)) + ":");
        return v;
    }
    if (dir.size() == 2 && dir[1] == ':') return listDir(dir + "/");
#endif
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d))
            if (e->d_name[0] != '.') v.push_back(e->d_name);
        closedir(d);
    }
    std::sort(v.begin(), v.end());
    return v;
}

std::string findIn(const std::string& dir, const std::string& name) {
    struct stat st;
    if (stat((dir + "/" + name).c_str(), &st) == 0) return name;
    for (const auto& n : listDir(dir))
        if (!strcasecmp(n.c_str(), name.c_str())) return n;
    return "";
}

namespace {

bool hasExt(const std::string& n, const char* ext) {
    const size_t l = strlen(ext);
    return n.size() > l && !strcasecmp(n.c_str() + n.size() - l, ext);
}

std::string stampOf(const std::string& path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return "";
    char b[80];
#ifdef _WIN32
    std::error_code ec;  // (stat's times are whole seconds there)
    const auto t = std::filesystem::last_write_time(path, ec).time_since_epoch().count();
    snprintf(b, sizeof b, "%lld %lld", (long long)st.st_size, (long long)t);
    return b;
#else
    snprintf(b, sizeof b, "%lld %lld.%09ld", (long long)st.st_size, (long long)st.st_mtim.tv_sec, st.st_mtim.tv_nsec);
    return b;
#endif
}

// Page file names, as the Tracker's pageFileName / pageNameOf (core/tidal/tidal_editor.cpp)
std::string pageFileName(int page, const std::string& name) {
    std::string n;
    for (char c : name.substr(0, tc::kPageNameLen))
        n += isalnum((unsigned char)c) || strchr("-+@ ", c) ? c : '-';
    while (!n.empty() && n.back() == ' ') n.pop_back();
    char num[8];
    snprintf(num, sizeof num, "%02d", page + 1);
    return n.empty() ? std::string(num) + ".tidal" : std::string(num) + "-" + n + ".tidal";
}

std::string pageNameOf(const std::string& file) {
    size_t i = 0;
    const size_t end = file.size() - 6;  // ".tidal"
    while (i < end && isdigit((unsigned char)file[i])) i++;
    if (i > 0) {
        if (i >= end || !strchr("- _", file[i])) return "";
        i++;
    }
    return file.substr(i, std::min<size_t>(end - i, tc::kPageNameLen));
}

std::string sameCase(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

}  // namespace

// ---- instruments -----------------------------------------------------------------

// "3", in bank B "B3"
static std::string slotName(int slot) {
    const std::string n = std::to_string(tc::bankSlot(slot) + 1);
    return tc::bankOf(slot) ? tc::bankLetter(tc::bankOf(slot)) + n : n;
}

void Instruments::put(int slot, const std::string& path) {
    Instrument in{slot, path, Pti(), "", stampOf(path)};
    readPti(path, in.pti, in.error, false);
    list.push_back(in);
}

void Instruments::addProject(const std::string& projectDir) {
    const std::string sub = findIn(projectDir, "instruments");
    if (sub.empty()) return;
    for (int bank = 0; bank < tc::kBanks; bank++) {  // bank A in the folder itself, B to H in their own
        std::string dir = projectDir + "/" + sub;
        if (bank) {
            const std::string b = findIn(dir, std::string(1, tc::bankLetter(bank)));
            if (b.empty()) continue;
            dir += "/" + b;
        }
        for (const auto& n : listDir(dir)) {  // "N <name>.pti", N = 1..48 in one or two digits
            if (!hasExt(n, ".pti") || !isdigit((unsigned char)n[0])) continue;
            const size_t digits = isdigit((unsigned char)n[1]) ? 2 : 1;
            const int at = atoi(n.substr(0, digits).c_str()) - 1, slot = tc::soundId(bank, at);
            if (n[digits] != ' ' || at < 0 || at >= tc::kBankSlots) continue;
            bool taken = false;
            for (const auto& in : list) taken |= in.slot == slot;
            if (!taken) put(slot, dir + "/" + n);
        }
    }
    std::sort(list.begin(), list.end(), [](const Instrument& a, const Instrument& b) { return a.slot < b.slot; });
}

bool Instruments::add(const std::string& path, std::string& err) {
    std::vector<std::string> files;
    if (isDir(path)) {
        for (const auto& n : listDir(path))
            if (hasExt(n, ".pti")) files.push_back(path + "/" + n);
        if (files.empty()) return err = "no .pti files in " + path, false;
    } else {
        files.push_back(path);
    }
    for (const auto& f : files) {
        const int slot = list.empty() ? 0 : list.back().slot + 1;
        if (slot >= tc::kBankSounds) return err = "more than " + std::to_string(tc::kBankSounds) + " instruments", false;
        put(slot, f);
        if (files.size() == 1 && !list.back().error.empty()) return err = f + ": " + list.back().error, false;
    }
    return true;
}

bool Instruments::refresh() {
    bool any = false;
    for (auto& in : list) {
        const std::string now = stampOf(in.path);
        if (now.empty() || now == in.stamp) continue;  // gone (the card is out): keep what we have
        Pti p;
        std::string err;
        const bool ok = readPti(in.path, p, err, false);
        in.stamp = now;
        if (ok) in.pti = p;
        in.error = err;
        any = true;
    }
    return any;
}

const Instrument* Instruments::find(const std::string& token) const {
    for (const auto& in : list)
        if (in.error.empty() && !strcasecmp(in.pti.token.c_str(), token.c_str())) return &in;
    return nullptr;
}

std::string Instruments::report() const {
    double bytes = 0;
    int n = 0;
    for (const auto& in : list)
        if (in.error.empty()) bytes += in.pti.trackerBytes(), n++;
    char b[128];
    // (an Original Tracker holds 7.5 MB at a time: what plays and what the page names)
    snprintf(b, sizeof b, "%d instrument%s, %.1f MB", n, n == 1 ? "" : "s", bytes / (1024 * 1024));
    return b;
}

std::vector<std::string> Instruments::problems() const {
    std::vector<std::string> v;
    for (const auto& in : list) {
        const std::string slot = "instrument " + slotName(in.slot) + " ";
        if (!in.error.empty()) {
            v.push_back(slot + in.path + ": " + in.error);
            continue;
        }
        if (!in.pti.playable())
            v.push_back(slot + in.pti.token + ": " + (in.pti.mode == kGranular ? "granular" : "wavetable") +
                        " instruments are silent on the PC for now");
        const Instrument* first = find(in.pti.token);
        if (first && first->slot != in.slot)
            v.push_back(slot + in.pti.token + ": instrument " + slotName(first->slot) +
                        " has the same name, so that one plays");
    }
    return v;
}

// ---- the project --------------------------------------------------------------------

bool ProjectOutput::open(const std::string& dir, std::string& err) {
    dir_ = dir;
    while (dir_.size() > 1 && dir_.back() == '/') dir_.pop_back();
    dir_ = proto::fullPath(dir_);
    const std::string base = dir_.substr(dir_.find_last_of('/') + 1);

    files_.clear(), disk_.clear(), pagePath_.clear(), names_.clear(), asked_.clear();
    oldLayout_ = false;
    auto load = [&](const std::string& rel) {
        std::string t;
        if (!readText(dir_ + "/" + rel, t)) return false;
        disk_[rel] = t;
        return true;
    };
    std::vector<std::string> inPages;
    const std::string pages = findIn(dir_, "Pages");
    if (!pages.empty())
        for (const auto& n : listDir(dir_ + "/" + pages))
            if (hasExt(n, ".tidal")) inPages.push_back(n);

    // earlier layouts: page 1 in <project>.tidal or project.tidal (or, in a
    // renamed folder, the only other .tidal file), names in pages.txt
    std::vector<std::string> oldNames;
    std::string f = findIn(dir_, "pages.txt");
    if (!f.empty() && load(f)) {
        char n[tc::kMaxPages][tc::kPageNameLen + 1];
        const int k = tc::parsePageNames(disk_[f].c_str(), (int)disk_[f].size(), n);
        oldNames.assign(n, n + k);
        oldLayout_ = true;
    }
    std::string first = findIn(dir_, base + ".tidal");
    if (first.empty()) first = findIn(dir_, "project.tidal");
    if (first.empty()) {
        bool page1 = false;
        for (const auto& n : inPages) page1 |= atoi(n.c_str()) == 1;
        std::vector<std::string> stray;
        for (const auto& n : listDir(dir_))
            if (hasExt(n, ".tidal") && strcasecmp(n.c_str(), "lets.tidal")) stray.push_back(n);
        if (!page1 && stray.size() == 1) first = stray[0];
    }
    if (!first.empty()) {
        pagePath_.push_back(first);
        names_.push_back(oldNames.empty() ? "" : oldNames[0]);
        oldLayout_ = true;
    }
    for (const auto& n : inPages) {
        if (pagePath_.size() >= (size_t)tc::kMaxPages) {
            err = "more than " + std::to_string(tc::kMaxPages) + " pages in " + pages;
            return false;
        }
        const size_t i = pagePath_.size();
        pagePath_.push_back(pages + "/" + n);
        names_.push_back(pageNameOf(n));
        if (names_[i].empty() && i < oldNames.size()) names_[i] = oldNames[i];
    }
    if (pagePath_.empty() && findIn(dir_, "project.mt").empty() && findIn(dir_, "instruments").empty()) {
        err = "isn't a Tracker project (no Pages, instruments or project.mt in it)";
        return false;
    }
    std::string list;
    for (size_t i = 0; i < pagePath_.size(); i++) {
        if (!load(pagePath_[i])) return err = "can't read " + pagePath_[i], false;
        if (names_[i].empty()) names_[i] = "page" + std::to_string(i + 1);
        files_[(int)i].text = disk_[pagePath_[i]];
        list += names_[i] + "\n";
    }
    if (names_.empty()) names_.push_back("page1");  // no code yet
    else files_[tc::kPageListFile].text = list;
    f = findIn(dir_, "banks.txt");
    if (!f.empty() && load(f)) files_[tc::kPageBanksFile].text = disk_[f];
    f = findIn(dir_, "lets.tidal");
    if (!f.empty()) {
        if (!load(f)) return err = "can't read lets.tidal", false;
        files_[tc::kLetsFile].text = disk_[f];
    }
    return true;
}

// The text as the editor would write it back; "" if it doesn't parse
std::string ProjectOutput::canonical(int id, const std::string& text) const {
    std::unique_ptr<tc::Program> p(new tc::Program);
    p->clear();
    tc::Error e;
    const auto lets = files_.find(tc::kLetsFile);
    if (id == tc::kLetsFile) {
        if (!tc::parseFile(*p, text.c_str(), (int)text.size(), e)) return "";
    } else {
        if (lets != files_.end() && !tc::parseFile(*p, lets->second.text.c_str(), (int)lets->second.text.size(), e))
            return "";
        if (!tc::parseFile(*p, text.c_str(), (int)text.size(), e, true)) return "";
    }
    std::vector<char> buf(65536);
    tc::Renderer r(buf.data(), (int)buf.size());
    const int n = r.file(*p, id == tc::kLetsFile ? tc::Renderer::FilePart::Lets : tc::Renderer::FilePart::Code);
    return r.overflow() ? "" : std::string(buf.data(), n);
}

bool ProjectOutput::readFile(int id, const char*& text, int& len, tc::Label& msg) {
    msg = "";
    const auto it = files_.find(id);
    if (it == files_.end()) return false;
    if (id != tc::kPageListFile && id != tc::kPageBanksFile) {
        it->second.canon = canonical(id, it->second.text);
        it->second.known = true;
    }
    text = it->second.text.c_str();
    len = (int)it->second.text.size();
    return true;
}

bool ProjectOutput::writeFile(int id, const tc::Program* p, const char* text, int len, tc::Label& msg) {
    std::string t;
    if (p) {
        std::vector<char> buf(65536);
        tc::Renderer r(buf.data(), (int)buf.size());
        const int n = r.file(*p, id == tc::kLetsFile ? tc::Renderer::FilePart::Lets : tc::Renderer::FilePart::Code);
        if (r.overflow()) return msg = "file too long", false;
        t.assign(buf.data(), n);
        const auto it = files_.find(id);
        if (it != files_.end() && it->second.known && it->second.canon == t) return true;  // not edited: the file's own text
        if (it == files_.end() && id == tc::kLetsFile && t.empty()) return true;
    } else {
        t.assign(text, len);
    }
    File& f = files_[id];
    f.text = f.canon = t;
    f.known = p != nullptr;
    return true;
}

std::vector<std::string> ProjectOutput::pageNames() const {
    const auto it = files_.find(tc::kPageListFile);
    if (it == files_.end()) return names_;
    char n[tc::kMaxPages][tc::kPageNameLen + 1];
    const int k = tc::parsePageNames(it->second.text.c_str(), (int)it->second.text.size(), n);
    return std::vector<std::string>(n, n + k);
}

bool ProjectOutput::save(const tc::Program&, tc::Label& msg) {
    const std::vector<std::string> names = pageNames();
    auto textOf = [&](int id) {
        const auto it = files_.find(id);
        return it == files_.end() ? std::string() : it->second.text;
    };
    std::string pagesDir = findIn(dir_, "Pages");
    if (pagesDir.empty()) pagesDir = "Pages";

    // is anything different from the folder?
    const std::string letsFound = findIn(dir_, "lets.tidal");
    const std::string letsPath = letsFound.empty() ? "lets.tidal" : letsFound;
    const std::string lets = textOf(tc::kLetsFile);
    const bool hadLets = disk_.count(letsPath) != 0;
    const bool renamed = names != names_;
    // the pages' banks: no file while all have bank A, as before 1.2
    const std::string banksFound = findIn(dir_, "banks.txt");
    const std::string banksPath = banksFound.empty() ? "banks.txt" : banksFound;
    const std::string banks = textOf(tc::kPageBanksFile);
    const bool wantBanks = disk_.count(banksPath) || banks.find_first_not_of("A\n") != std::string::npos;
    const bool blank = pagePath_.empty() && names.size() == 1 && textOf(0).empty();
    bool any = renamed || (wantBanks && disk_[banksPath] != banks) || (hadLets ? disk_[letsPath] != lets : !lets.empty());
    if (!blank)
        for (size_t i = 0; i < names.size(); i++)
            any |= i >= pagePath_.size() || disk_[pagePath_[i]] != textOf((int)i);
    unsaved = any;
    if (dry) return true;
    if (!any) return msg = "nothing changed since the last save", true;

    // the files as they should be. A page keeps its file's name unless the
    // list of pages changed or the project has an earlier layout: then all
    // are named as the Tracker names them
    const bool rename = renamed || oldLayout_ || pagePath_.size() != names.size();
    std::vector<std::string> paths;
    std::map<std::string, std::string> want;
    if (!blank)
        for (size_t i = 0; i < names.size(); i++) {
            paths.push_back(rename ? pagesDir + "/" + pageFileName((int)i, names[i]) : pagePath_[i]);
            want[paths[i]] = textOf((int)i);
        }
    if (!lets.empty() || (hadLets && disk_[letsPath].empty())) want[letsPath] = lets;
    if (wantBanks) want[banksPath] = banks;

    std::vector<std::string> writes, removes;
    std::set<std::string> kept;
    for (const auto& w : want) {
        kept.insert(sameCase(w.first));
        const auto d = disk_.find(w.first);
        if (d == disk_.end() || d->second != w.second) writes.push_back(w.first);
    }
    for (const auto& d : disk_)
        if (!kept.count(sameCase(d.first))) removes.push_back(d.first);

    // changed there too since we read it (the Tracker, a copy)? Ask once
    std::map<std::string, std::string> conflicts;
    auto check = [&](const std::string& rel) {
        std::string now;
        const bool there = readText(dir_ + "/" + rel, now);
        const auto d = disk_.find(rel);
        if (!there || (d != disk_.end() && d->second == now) || (want.count(rel) && want[rel] == now)) return;
        conflicts[rel] = now;
    };
    for (const auto& w : writes) check(w);
    for (const auto& r : removes) check(r);
    if (!conflicts.empty() && conflicts != asked_) {
        asked_ = conflicts;
        std::string l;
        for (const auto& c : conflicts) l += (l.empty() ? "" : ", ") + c.first;
        msg = ("changed outside the app: " + l + ". Not saved; save again to replace").c_str();
        return false;
    }
    asked_.clear();

    if (!blank && !isDir(dir_ + "/" + pagesDir)) proto::makeDir(dir_ + "/" + pagesDir);
    for (const auto& w : writes) {
        if (!writeText(dir_ + "/" + w, want[w])) return msg = ("can't write " + w).c_str(), false;
        disk_[w] = want[w];
    }
    // only once all of it is written: a renamed page's old file, an emptied lets.tidal
    for (const auto& r : removes) {
        unlink((dir_ + "/" + r).c_str());
        disk_.erase(r);
    }
    pagePath_ = paths;
    names_ = names;
    oldLayout_ = false;
    std::string l;
    for (const auto& w : writes) l += (l.empty() ? "" : ", ") + w.substr(w.find_last_of('/') + 1);
    msg = (writes.empty() ? std::string("saved") : writes.size() > 3
               ? "saved " + std::to_string(writes.size()) + " files" : "saved " + l).c_str();
    return true;
}

bool ProjectOutput::evaluate(const tc::Program& p, int slot, tc::Label& msg) {
    if (!BackendOutput::evaluate(p, slot, msg)) return false;
    if (slot >= tc::kSampleSlots || !instruments) return true;
    // the names its first cycles play
    static tc::Event buf[1024];
    std::set<std::string> seen;
    const int key = tc::controlKey("s");
    auto look = [&](int c) {
        tc::Error e;
        const int n = tc::queryPattern(p, p.at(p.block[slot]).first, tc::Arc{tc::Q{c, 1}, tc::Q{c + 1, 1}}, buf, 1024, e);
        for (int i = 0; i < n; i++)
            for (int k = 0; k < buf[i].nctl; k++) {
                if (buf[i].ctl[k].key != key) continue;
                char name[64];
                tc::formatCtl(p, buf[i].ctl[k], name, sizeof name);
                if (!instruments->find(name)) seen.insert(name);
            }
    };
    auto cycles = [&] {
        for (int c = 0; c < 8; c++) look(c);
    };
    if (proto::appBackend()) proto::appBackend()->exclusive(cycles);
    else cycles();
    missing_.clear();
    for (const auto& s : seen) missing_ += (missing_.empty() ? "" : ", ") + s;
    return true;
}

tc::EditorOutput::Sound ProjectOutput::sound(const char* name) {
    return !instruments || instruments->find(name) ? Sound::Ready : Sound::Missing;
}

std::string ProjectOutput::takeMissing() {
    std::string s;
    s.swap(missing_);
    return s;
}

}  // namespace desk
