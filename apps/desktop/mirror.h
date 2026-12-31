// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The instruments for SuperCollider: a WAV and a small settings file for
// each .pti, in a folder of our own (never in the project), and the messages
// that tell supercollider/tracker.scd to load them.
#pragma once
#include <stdint.h>

#include <string>

#include "os.h"
#include "project.h"

namespace desk {

bool makeDirs(const std::string& path);  // with its parents; true: it is there

// Where the mirrors go: a folder SuperCollider can read. In WSL it is on
// Windows, as in the Windows app (%LOCALAPPDATA%\TrackerCycles), else `prefDir`.
std::string mirrorRoot(const std::string& prefDir, bool wsl);
// The same path as SuperCollider sees it (/mnt/c/x -> C:/x)
std::string superColliderPath(const std::string& path, bool wsl);

class Mirror {
public:
    // name: what this set is called (the project's folder); from: its full path
    Mirror(const std::string& root, const std::string& name, const std::string& from);
    const std::string& dir() const { return dir_; }
    // Bring the folder up to date (only what changed is written again)
    bool update(const Instruments& ins, std::string& err);
    int written = 0;  // WAVs the last update() wrote

private:
    std::string dir_;
};

// Tells tracker.scd which mirror to play ("/tc/load <folder>" to SuperDirt's
// port) until it answers "/tc/loaded <folder> <count>".
class SuperColliderLink {
public:
    SuperColliderLink(const std::string& host, int port);
    ~SuperColliderLink();
    void load(const std::string& folder);
    enum class News { None, Loaded, Silent };  // Silent: no answer for 5 s (said once)
    News poll(double now);
    int count = 0;  // instruments it has loaded

private:
    int sock_ = -1;
    sockaddr_storage addr_{};
    socklen_t addrLen_ = 0;
    std::string folder_;
    bool waiting_ = false, told_ = false;
    double first_ = 0, last_ = 0;
    void send();
};

}  // namespace desk
