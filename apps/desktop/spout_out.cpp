// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See spout_out.h.
#include "spout_out.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

namespace desk {

SpoutOut::SpoutOut(const std::string& program, const std::string& sender, int width, int height)
    : w(width), h(height), program_(program), sender_(sender) {
    if (access(program_.c_str(), F_OK) != 0) {
#ifdef _WIN32
        problem_ = "Spout needs tc-spout.exe in the app's folder";
#else
        problem_ = "Spout needs tc-spout.exe: make -C apps/desktop spout (docs/tidal_mirror.md)";
#endif
    } else if (!child_.start({program_, sender_}, proto::Child::kIn)) {
        problem_ = "Spout: can't run " + program_;
    }
    if (!problem_.empty()) fprintf(stderr, "%s\n", problem_.c_str());
    else thread_ = std::thread([this] { run(); });
}

SpoutOut::~SpoutOut() {
    {
        std::lock_guard<std::mutex> g(mu_);
        quit_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
    child_.closeIn();  // its input ends: it takes its name off the list and goes
    for (int i = 0; i < 20 && !child_.ended(); i++) usleep(100000);
    child_.stop();
}

std::string SpoutOut::problem() const {
    std::lock_guard<std::mutex> g(mu_);
    return problem_;
}

void SpoutOut::show(const MirrorFrame& f) {
    std::lock_guard<std::mutex> g(mu_);
    next_ = f;
    have_ = true;
    wake_.notify_all();
}

void SpoutOut::run() {
    Image im;
    std::vector<uint32_t> out;
    for (;;) {
        MirrorFrame f;
        {
            std::unique_lock<std::mutex> g(mu_);
            wake_.wait(g, [&] { return have_ || quit_; });
            if (quit_) return;
            f = std::move(next_);
            next_ = MirrorFrame{};
            have_ = false;
        }
        drawProjector(f, w, h, 0, "", im);
        out.assign(4, 0);
        memcpy(out.data(), "TCSF", 4);
        out[1] = (uint32_t)w;
        out[2] = (uint32_t)h;
        for (const uint32_t p : im.px) {
            if (out.size() > 4 && out.back() == p) out[out.size() - 2]++;
            else out.push_back(1), out.push_back(p);
        }
        out[3] = (uint32_t)(out.size() - 4) / 2;
        if (!child_.write((const char*)out.data(), out.size() * 4)) {
            std::lock_guard<std::mutex> g(mu_);
            problem_ = "The Spout sender has stopped";
            fprintf(stderr, "%s\n", problem_.c_str());
            return;
        }
    }
}

}  // namespace desk
