// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// A Tracker project folder in the desktop app: the same files the Tracker
// reads and writes (docs/tidal_pages.md): Pages/NN-<name>.tidal, lets.tidal
// instruments/N <name>.pti (bank A; B to H in instruments/B ...) and
// banks.txt (the pages' banks). Saving writes only what was changed here.
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "output.h"
#include "pti.h"

namespace desk {

bool isDir(const std::string& path);
bool readText(const std::string& path, std::string& out);
bool writeText(const std::string& path, const std::string& text);  // all of it or nothing
std::vector<std::string> listDir(const std::string& dir);          // sorted, no hidden files
// `name` in `dir` whatever its case (the card's file system ignores it); "" if it isn't there
std::string findIn(const std::string& dir, const std::string& name);

struct Instrument {
    int slot;  // bank * 48 + slot (tidal/core/sound_banks.h)
    std::string path;
    Pti pti;  // without the audio
    std::string error;
    std::string stamp;  // size and time of the file, to see it change
};

class Instruments {
public:
    std::vector<Instrument> list;  // by slot
    void addProject(const std::string& projectDir);
    bool add(const std::string& path, std::string& err);  // a .pti, or a folder of them, in the next slots
    bool refresh();  // reads changed files again; true if there were any
    const Instrument* find(const std::string& token) const;  // the first slot with that name, as on the Tracker
    std::string report() const;  // "12 instruments, 3.1 MB"
    std::vector<std::string> problems() const;
private:
    void put(int slot, const std::string& path);
};

class ProjectOutput : public proto::BackendOutput {
public:
    explicit ProjectOutput(proto::Backend* b) : BackendOutput(b) {}
    bool open(const std::string& dir, std::string& err);  // then Editor::loadProject()
    const std::string& dir() const { return dir_; }
    const Instruments* instruments = nullptr;
    // names a played block uses that aren't instruments here ("" = none), once
    std::string takeMissing();

    bool evaluate(const tc::Program& p, int slot, tc::Label& msg) override;
    Sound sound(const char* name) override;  // names that aren't instruments here show red
    bool save(const tc::Program& p, tc::Label& msg) override;
    // save() only looks: is there something to write?
    bool dry = false, unsaved = false;
    bool readFile(int id, const char*& text, int& len, tc::Label& msg) override;
    bool writeFile(int id, const tc::Program* p, const char* text, int len, tc::Label& msg) override;

private:
    struct File {
        std::string text;   // as it is in the folder, until it changes here
        std::string canon;  // how the editor writes that text (to tell an edit from a reformat)
        bool known = false;
    };
    std::string dir_;
    std::map<int, File> files_;                 // by EditorOutput file id
    std::map<std::string, std::string> disk_;   // the folder's files as last read or written, by path in it
    std::vector<std::string> pagePath_;         // each page's file when it was opened / saved
    std::vector<std::string> names_;            // and its name
    std::map<std::string, std::string> asked_;  // conflicts the last Save reported
    bool oldLayout_ = false;
    std::string missing_;

    std::vector<std::string> pageNames() const;
    std::string canonical(int id, const std::string& text) const;
};

}  // namespace desk
