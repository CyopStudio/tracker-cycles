// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See mirror.h.
#include "mirror.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <locale>
#include <set>
#include <sstream>

namespace desk {

namespace {

constexpr int kFormat = 1;  // of settings.txt: a new one rebuilds the mirrors

uint32_t fnv(const std::string& s) {
    uint32_t h = 2166136261u;
    for (char c : s) h = (h ^ (uint8_t)c) * 16777619u;
    return h;
}

// one "key value" a line; source says which .pti (and which version of it) this is
std::string settings(const Instrument& in) {
    const Pti& p = in.pti;
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << "source " << kFormat << " " << in.stamp << " " << in.path << "\n";
    o << "mode " << (int)p.mode << "\nchannels " << p.channels << "\nframes " << p.frames << "\n";
    o << "start " << p.start << "\nloop1 " << p.loop1 << "\nloop2 " << p.loop2 << "\nend " << p.end << "\n";
    if (!p.slices.empty()) {
        o << "slices";
        for (uint32_t s : p.slices) o << " " << s;
        o << "\nthrough " << (p.sliceThrough ? 1 : 0) << "\n";
    }
    o << "tune " << p.tune << "\ngain " << p.gain << "\npan " << p.pan << "\n";
    o << "env " << (p.env ? 1 : 0) << "\ndelay " << p.delay << "\nattack " << p.attack << "\nhold " << p.hold
      << "\ndecay " << p.decay << "\nsustain " << p.sustain << "\nrelease " << p.release << "\n";
    o << "filter " << p.filter << "\ncutoff " << p.cutoff << "\nq " << p.q << "\n";
    return o.str();
}

void oscStr(std::string& b, const std::string& s) {
    b += s;
    b.append(4 - s.size() % 4, '\0');
}
// reads a padded string at `at`; false past the end
bool oscGet(const char* b, int n, int& at, std::string& s) {
    int e = at;
    while (e < n && b[e]) e++;
    if (e >= n) return false;
    s.assign(b + at, e - at);
    at = e + 4 - (e - at) % 4;
    return at <= n;
}

}  // namespace

bool makeDirs(const std::string& path) {
    for (size_t i = 1; i <= path.size(); i++)
        if (i == path.size() || path[i] == '/') mkdir(path.substr(0, i).c_str(), 0777);
    return isDir(path);
}

std::string mirrorRoot(const std::string& prefDir, bool wsl) {
    if (wsl) {
        // from /mnt/c, or cmd.exe complains about the Linux folder it starts in
        if (FILE* p = popen("cd /mnt/c 2>/dev/null && /mnt/c/Windows/System32/cmd.exe /c 'echo %LOCALAPPDATA%' "
                            "2>/dev/null </dev/null", "r")) {
            char b[512] = {};
            const bool got = fgets(b, sizeof b, p) != nullptr;
            pclose(p);
            std::string s = b;
            while (!s.empty() && strchr("\r\n ", s.back())) s.pop_back();
            if (got && s.size() > 3 && s[1] == ':' && s[2] == '\\') {
                std::string l = "/mnt/";
                l += (char)tolower((unsigned char)s[0]);
                for (char c : s.substr(2)) l += c == '\\' ? '/' : c;
                if (isDir(l)) return l + "/TrackerCycles";
            }
        }
    }
    std::string d = prefDir;
    while (d.size() > 1 && d.back() == '/') d.pop_back();
    return d;
}

std::string superColliderPath(const std::string& path, bool wsl) {
    if (!wsl) return path;
    if (path.size() > 6 && path.compare(0, 5, "/mnt/") == 0 && path[6] == '/')
        return std::string(1, (char)toupper((unsigned char)path[5])) + ":" + path.substr(6);
    const char* distro = getenv("WSL_DISTRO_NAME");
    return std::string("//wsl.localhost/") + (distro ? distro : "Ubuntu") + path;
}

Mirror::Mirror(const std::string& root, const std::string& name, const std::string& from) {
    std::string n;
    for (char c : name) n += isalnum((unsigned char)c) || strchr("-_", c) ? c : '_';
    char h[16];
    snprintf(h, sizeof h, "-%08x", fnv(from));  // two projects of the same name
    dir_ = root + "/instruments/" + n + h;
}

bool Mirror::update(const Instruments& ins, std::string& err) {
    written = 0;
    if (!makeDirs(dir_)) return err = "can't make " + dir_, false;
    std::string list;
    std::set<std::string> done;
    for (const auto& in : ins.list) {
        if (!in.error.empty() || !in.pti.playable()) continue;
        const std::string& t = in.pti.token;
        if (!done.insert(t).second) continue;  // the first of a name plays
        // the folder is the slot's number: a name could be one Windows refuses
        const std::string slot = (in.slot < 9 ? "0" : "") + std::to_string(in.slot + 1);
        const std::string d = dir_ + "/" + slot, want = settings(in), line = slot + " " + t + "\n";
        std::string have;
        if (!readText(d + "/settings.txt", have) || have != want || access((d + "/audio.wav").c_str(), R_OK) != 0) {
            Pti p;
            std::string e;
            if (!readPti(in.path, p, e, true)) {  // changed or gone since: what is there stays
                if (!have.empty()) list += line;
                continue;
            }
            mkdir(d.c_str(), 0777);
            unlink((d + "/settings.txt").c_str());  // last, so half a mirror is never taken for a whole one
            if (!writeWav(d + "/audio.wav", p) || !writeText(d + "/settings.txt", want))
                return err = "can't write " + d, false;
            written++;
        }
        list += line;
    }
    std::string have;
    if ((!readText(dir_ + "/instruments.txt", have) || have != list) && !writeText(dir_ + "/instruments.txt", list))
        return err = "can't write " + dir_, false;
    return true;
}

SuperColliderLink::SuperColliderLink(const std::string& host, int port) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) return;
    sock_ = socket(res->ai_family, SOCK_DGRAM, 0);
    memcpy(&addr_, res->ai_addr, res->ai_addrlen);
    addrLen_ = res->ai_addrlen;
    freeaddrinfo(res);
    if (sock_ >= 0) fcntl(sock_, F_SETFL, O_NONBLOCK);
}

SuperColliderLink::~SuperColliderLink() {
    if (sock_ >= 0) close(sock_);
}

void SuperColliderLink::send() {
    std::string b;
    oscStr(b, "/tc/load");
    oscStr(b, ",s");
    oscStr(b, folder_);
    if (sock_ >= 0) sendto(sock_, b.data(), b.size(), 0, (const sockaddr*)&addr_, addrLen_);
}

void SuperColliderLink::load(const std::string& folder) {
    folder_ = folder;
    waiting_ = true;
    first_ = last_ = 0;
}

SuperColliderLink::News SuperColliderLink::poll(double now) {
    char b[1500];
    for (;;) {
        const int n = sock_ < 0 ? -1 : (int)recv(sock_, b, sizeof b, 0);
        if (n <= 0) break;
        int at = 0;
        std::string path, tags, folder;
        if (!oscGet(b, n, at, path) || path != "/tc/loaded" || !oscGet(b, n, at, tags) || tags != ",si" ||
            !oscGet(b, n, at, folder) || at + 4 > n || folder != folder_)
            continue;
        uint32_t v;
        memcpy(&v, b + at, 4);
        count = (int)ntohl(v);
        if (!waiting_) continue;
        waiting_ = told_ = false;
        return News::Loaded;
    }
    if (!waiting_) return News::None;
    if (first_ == 0) first_ = now;
    if (last_ == 0 || now - last_ >= 2) {  // SuperCollider may start later
        last_ = now;
        send();
    }
    if (!told_ && now - first_ > 5) {
        told_ = true;
        return News::Silent;
    }
    return News::None;
}

}  // namespace desk
