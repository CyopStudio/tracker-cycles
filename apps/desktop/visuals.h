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

constexpr uint16_t kCellMove = 1024;  // the projector's own: from Perform mode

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
    // Where the OSC goes ("" = nowhere).
    bool setOsc(const std::string& host, int port, std::string& err);
    // Seconds before a note is heard (up to about 0.15; less than 0: after it)
    // that its OSC goes and that its steps light, for what is slow behind it.
    void setLead(double osc, double steps);
    int notes();  // OSC notes sent so far
    void push(const uint8_t* data, int n);
    void lost();  // the connection is gone: nothing plays any more
    // The code as it is now; false: as it was at the last call. The steps light
    // by the notes' own times: the Tracker's screen shows them later.
    bool frame(MirrorFrame& out);
    // Tests: OSC messages go here too, as text ("/tc/note/d1 60")
    void (*onOsc)(const std::string& text, double t) = nullptr;

private:
    struct Due {
        int64_t at;  // samples of the sender's clock
        int slot;
        tc::Entry e;
        std::vector<uint16_t> steps;  // the nodes it lights (Step::node)
        bool known;                   // all of them are in the block shown
    };
    struct Step {
        uint16_t node;
        int start, end;  // characters of the block's text
    };
    struct Block {
        std::string raw;             // as the sender has it, and the node of each of its steps
        std::vector<uint16_t> ids;
        std::string move;            // Perform mode's code around it, `silence` in its place; "" = none
        std::string next;            // from cycle nextAt on
        int32_t nextAt = 0;          // 0 = nothing to come
        std::string text;            // raw with the move: what plays
        std::vector<int> from;       // of its characters, blanks aside: the one of raw (blanks aside), -1 the move's
        std::vector<Step> step;      // in text
        bool timed = false;  // its last note told its steps: they light by the clock
    };
    struct Glow {
        int slot;
        int64_t on, off;  // samples of the sender's clock
        std::vector<uint16_t> steps;
    };
    void build(Block& b);  // text, from, step
    bool setMove(int slot, const std::string& code);  // true: it changed
    void movesDue(double now);
    void compose();  // front_: screen_ with the moves in the code
    double position(double now) const { return clock_.cycle + (double)clock_.part + std::min(now - clockAt_, 1.0) * clock_.cps; }
    bool light(double now);  // front_ with the steps lit at `now`, into shown_; false: nothing changed
    void pulse(const std::string& address, double now);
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
    std::string sound_[48], page_;
    Block block_[tc::kSlots];
    uint8_t volume_[48] = {};
    int pageNo_ = 0;
    uint8_t track_[tc::kSlots] = {};
    int32_t dropAt_ = 0;   // the cycle of the drop to come, 0 = none
    MirrorFrame back_, screen_, front_, shown_;  // being received, complete, with the moves, with the steps lit
    bool fresh_ = false;
    std::vector<Glow> glow_;
    std::string glowKey_;
    struct Pulse { double off; std::string address; };
    std::vector<Pulse> pulse_;  // those that are 1 now
    int count_[tc::kSlots] = {}, notes_ = 0;
    int shift_ = 0;
    std::vector<std::string> lit_, lines_;
    std::string cursor_;
    double again_ = 0;     // when the states are next sent again

    int sock_ = -1;
    sockaddr_storage to_{};
    socklen_t toLen_ = 0;
    double oscLead_ = 0, stepLead_ = 0;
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
