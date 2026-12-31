// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The projector view into Spout: starts tc-spout.exe (spout/tc-spout.cpp) and
// hands it the frames. One that comes while it still takes the last waits for
// it, or is replaced by a newer one: the app never does.
#pragma once
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "os.h"
#include "projector.h"

namespace desk {

class SpoutOut {
public:
    SpoutOut(const std::string& program, const std::string& sender, int w, int h);
    ~SpoutOut();
    void show(const MirrorFrame& f);
    const int w, h;
    std::string problem() const;  // why nothing is sent, "" = it works
private:
    void run();
    std::string program_, sender_;
    mutable std::mutex mu_;
    std::string problem_;
    std::condition_variable wake_;
    MirrorFrame next_;
    bool have_ = true, quit_ = false;  // (an empty picture first: the sender is there from the start)
    proto::Child child_;
    std::thread thread_;
};

}  // namespace desk
