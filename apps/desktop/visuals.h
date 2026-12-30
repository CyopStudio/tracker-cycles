// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The mirror's other end (docs/tidal_mirror.md): reads the stream the Tracker
// sends over USB, or the one the app makes of its own editor, and gives
//   - the picture of the code (for the projector and Spout: frame()),
//   - OSC for visuals: a note when it is heard, the clock, what is played,
//     shown and pressed.
// Threads: push() from wherever the bytes come, frame() from the window; a
// thread of its own sends what is due.
#pragma once
#include <netinet/in.h>
#include <stdint.h>

#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "usb_mirror.h"  // tidal/editor

namespace desk {

// What the code view shows: the lines of tc::CodeScreen, as sent.
struct MirrorFrame {
    struct Run {
        int from, n;     // characters of the text
        int col;
        uint16_t flags;  // kCell...
        tc::CodeStyle style;
    };
    struct Line {
        tc::LineKind kind = tc::LineKind::Code;
        tc::LineBar bar = tc::LineBar::None;
        bool dim = false;
        int y = 0;  // px of the sender's own screen, from the top of the code
        std::string text;
        std::vector<Run> runs;
    };
    std::vector<Line> line;
    tc::MirrorScreen screen{};  // cols == 0: nothing yet
};

// One OSC message.
class Osc {
public:
    explicit Osc(const std::string& address) : address_(address) {}
    Osc& f(float v);
    Osc& i(int32_t v);
    Osc& s(const std::string& v);
    std::string bytes() const;
private:
    std::string address_, tags_ = ",", args_;
};

class Visuals {
public:
    Visuals();
    ~Visuals();
    // Where the OSC goes ("" = nowhere). delay: seconds later (or, up to about
    // 0.2, earlier) than the notes are heard, to line visuals up by eye.
    bool setOsc(const std::string& host, int port, double delay, std::string& err);
    void push(const uint8_t* data, int n);
    void lost();  // the connection is gone: nothing plays any more
    // The code as it is now; false: as it was at the last call.
    bool frame(MirrorFrame& out);
    // Tests: OSC messages go here too, as text ("/tc/note/d1 bd 60 0.5 0.1")
    void (*onOsc)(const std::string& text, double t) = nullptr;

private:
    struct Due {
        int64_t at;  // samples of the sender's clock
        int slot;
        tc::Entry e;
    };
    void message(tc::MirrorMsg type, const uint8_t* d, int n, double now);
    void line(const uint8_t* d, int n);
    void shown();
    void track(int slot, bool always);
    void code(int slot);
    void note(const Due& d);
    void send(const Osc& m) { send(std::vector<Osc>{m}); }
    void send(const std::vector<Osc>& bundle);
    void run();
    double heardAt(int64_t samples) const { return samples / rate_ + offset_; }

    std::mutex mu_;
    std::condition_variable wake_;
    std::thread thread_;
    bool quit_ = false;

    // the stream
    std::vector<uint8_t> in_;
    bool synced_ = false;  // a Hello came
    double rate_ = 44117.647;
    double offset_ = 0;    // steadySeconds() of the sender's sample 0
    struct { int64_t sec; double least; } least_[8] = {};  // (the clock messages: the least delayed count)
    std::vector<Due> due_;  // by time

    // what was sent last
    tc::MirrorClock clock_{};
    double clockAt_ = 0;   // when it came, 0 = none yet
    tc::MirrorState state_{};
    std::string sound_[48], block_[tc::kSlots], page_;
    uint8_t volume_[48] = {};
    int pageNo_ = 0;
    uint8_t track_[tc::kSlots] = {};
    int32_t dropAt_ = 0;   // the cycle of the drop to come, 0 = none
    std::string dropCode_, dropTracks_;
    MirrorFrame back_, front_;
    bool fresh_ = false;
    std::vector<std::string> lit_, lines_;
    std::string cursor_;
    double again_ = 0;     // when the states are next sent again

    int sock_ = -1;
    sockaddr_storage to_{};
    socklen_t toLen_ = 0;
    double delay_ = 0;
};

// The app's own editor as such a stream (tc::Mirror, as on the Tracker).
class AppMirror {
public:
    AppMirror(tc::Editor& ed, Visuals& to, int cols);
    void update(double now);  // every pass of the window's loop
    tc::Mirror mirror;
private:
    tc::Editor& ed_;
    Visuals& to_;
    tc::CodeGeometry geo_;
    bool started_ = false;
    double looked_ = 0, laidOut_ = 0;
    uint8_t buf_[1 << 16];
    uint8_t scratch_[tc::Mirror::kScratch];
    tc::CodeScreen screen_{};
    tc::LayoutScratch layout_{};
};

}  // namespace desk
