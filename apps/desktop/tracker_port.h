// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The Tracker's USB serial port, for the mirror (docs/tidal_mirror.md): finds
// it, reads it, and waits for it again when the cable is pulled. In WSL,
// which can't see the PC's ports, a hidden PowerShell reads it on Windows.
#pragma once
#include <stdint.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace desk {

class TrackerPort {
public:
    // name: /dev/ttyACM0, COM5 (Windows, WSL), any file or pipe; "" = look for a Tracker
    TrackerPort(const std::string& name, bool wsl, std::function<void(const uint8_t*, int)> got, std::function<void()> lost);
    ~TrackerPort();
    bool connected() const { return connected_; }
    std::string status() const;  // for the person: what it is waiting for, "" when connected

private:
    void run();
    intptr_t openPort(std::string& why);  // -1: none, and why
    int readPort(intptr_t port, uint8_t* b, int size);  // bytes, 0 = it is gone, -1 = nothing for a moment
    void closePort(intptr_t port, std::string& why);
    int openWindows(std::string& why);
    void say(const std::string& s);

    std::string name_;
    bool wsl_;
    std::function<void(const uint8_t*, int)> got_;
    std::function<void()> lost_;
    std::atomic<bool> quit_{false}, connected_{false};
    mutable std::mutex mu_;
    std::string status_;
    int child_ = -1;
    std::thread thread_;
};

}  // namespace desk
