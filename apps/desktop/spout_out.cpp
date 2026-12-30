// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See spout_out.h.
#include "spout_out.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

namespace desk {

SpoutOut::SpoutOut(const std::string& program, const std::string& sender, int width, int height)
    : w(width), h(height), program_(program), sender_(sender) {
    signal(SIGPIPE, SIG_IGN);  // it may be closed
    int fd[2];
    if (access(program_.c_str(), F_OK) != 0) {
        problem_ = "Spout needs tc-spout.exe: make -C apps/desktop spout (docs/tidal_mirror.md)";
        fprintf(stderr, "%s\n", problem_.c_str());
        return;
    }
    if (pipe(fd) != 0) return;
    const pid_t pid = fork();
    if (pid == 0) {
        dup2(fd[0], 0);
        close(fd[0]);
        close(fd[1]);
        execl(program_.c_str(), program_.c_str(), sender_.c_str(), (char*)nullptr);
        fprintf(stderr, "Spout: can't run %s\n", program_.c_str());
        _exit(127);
    }
    close(fd[0]);
    if (pid < 0) {
        close(fd[1]);
        return;
    }
    child_ = pid;
    in_ = fd[1];
    fcntl(in_, F_SETFD, FD_CLOEXEC);
    thread_ = std::thread([this] { run(); });
}

SpoutOut::~SpoutOut() {
    {
        std::lock_guard<std::mutex> g(mu_);
        quit_ = true;
    }
    wake_.notify_all();
    if (in_ >= 0) {  // its input ends: it takes its name off the list and goes
        if (thread_.joinable()) thread_.join();
        close(in_);
    }
    for (int i = 0; child_ > 0 && i < 20; i++) {
        if (waitpid(child_, nullptr, WNOHANG) != 0) child_ = -1;
        else usleep(100000);
    }
    if (child_ > 0) kill(child_, SIGTERM), waitpid(child_, nullptr, 0);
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
        const char* b = (const char*)out.data();
        for (size_t left = out.size() * 4; left > 0;) {
            const ssize_t n = write(in_, b, left);
            if (n <= 0) {
                std::lock_guard<std::mutex> g(mu_);
                problem_ = "The Spout sender has stopped";
                fprintf(stderr, "%s\n", problem_.c_str());
                return;
            }
            b += n;
            left -= (size_t)n;
        }
    }
}

}  // namespace desk
