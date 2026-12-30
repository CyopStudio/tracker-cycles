// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// A stand-in Tracker on a pseudo serial port, sending as the real one does
// (core/tidal/tidal_editor.cpp, updateMirror): is it found readable by
// TrackerPort, and does Visuals send the right OSC at the right time?
//   mirror_test            the checks
//   mirror_test serve FILE a stand-in for --tracker-port: prints its port, plays FILE
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include <atomic>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#include "backend.h"
#include "check.h"
#include "controls.h"
#include "mapping.h"
#include "parse.h"
#include "tracker_port.h"
#include "visuals.h"

using namespace tc;
using desk::Visuals;
using proto::steadySeconds;

namespace {

struct Host : TrackerHost {
    const char* name[4] = {"BD 01.wav", "SN.wav", "hh.wav", "bass.wav"};
    int instrumentCount() const override { return 4; }
    InstrumentInfo instrument(int i) const override { return {true, InstrKind::OneShot, 0, name[i]}; }
    uint8_t volumeStep(int, float r) const override { return (uint8_t)(100 * (r > 1 ? 1 : r)); }
};

// Plays on a thread: 128 samples each 2.9 ms, notes at once told to `on`.
struct FakeTracker : EditorOutput, Voice {
    Program prog, live, move;
    Checkpoint cp;
    uint8_t undo[65536], fifo[8192], scratch[Mirror::kScratch];
    Event buf[1024];
    Entry storage[Scheduler::kStorageEntries];
    CodeScreen scr;
    LayoutScratch lay;
    Host host;
    TrackerMapper map;
    Scheduler sched;
    Mirror mirror;
    Editor ed{prog, cp, undo, (int)sizeof undo};
    std::mutex mu;
    std::atomic<bool> quit{false};
    bool again = false;
    int fd = -1;
    std::multimap<double, std::string> played;  // when, "d1"
    std::thread thread;

    explicit FakeTracker(int port) : fd(port) {
        live.clear();
        map.init(&host, 44117.647f);
        sched.init(&live, buf, 1024, &map, storage);
        mirror.init(fifo, sizeof fifo, scratch);
        ed.setOutput(this);
        for (int i = 0; i < 4; i++) ed.setInstrument(i, host.name[i]);
    }
    bool evaluate(const Program& p, int slot, Label&) override {
        Error e;
        const bool ok = sched.evaluate(p, slot, e);
        mirror.eval(slot, ok);
        return ok;
    }
    void silence(int s) override { sched.silence(s); }
    void hush() override { sched.hush(); }
    void mute(int s, bool on) override { sched.setMuted(s, on); }
    void unmuteAll() override { sched.unmuteAll(); }
    void setCps(const Program&) override {}
    bool save(const Program&, Label&) override { return true; }
    uint16_t noteOn(int slot, const Entry&, uint32_t) override {
        played.insert({steadySeconds(), (slot < 8 ? "d" : "m") + std::to_string(slot % 8 + 1)});
        return 0;
    }
    void noteOff(int, uint8_t, uint8_t, uint8_t, uint16_t) override {}
    void allOff() override {}
    void start() { thread = std::thread([this] { run(); }); }
    void stop() {
        quit = true;
        thread.join();
    }
    void run() {
        const double from = steadySeconds();
        const CodeGeometry g{60, 18, 8, 398};
        bool first = true;
        double started = 0;
        double clockAt = 0, shown = 0;
        uint8_t packet[63];
        int left = 0;
        for (uint32_t b = 1; !quit;) {
            {
                std::lock_guard<std::mutex> l(mu);
                const double now = steadySeconds();
                for (; from + b * 128 / 44117.647 <= now; b++) sched.tick(*this);
                sched.update();
                // (a real one is told when its port is opened)
                if (first || (again && now - started > 3)) started = now, first = true, mirror.start(0, 44117.647f), sched.feedFrom();
                mirror.feed(sched);
                if (first || now - clockAt >= 0.04) {
                    clockAt = now;
                    MirrorClock c{};
                    c.block = sched.block();
                    const Q at = sched.cycleAt((int64_t)c.block * 128), r = sched.cps();
                    c.cycle = (int32_t)qfloor(at);
                    const Q f = at - qint(c.cycle);
                    c.part = (float)f.n / (float)f.d;
                    c.cps = (float)r.n / (float)r.d;
                    c.load = 42;
                    mirror.clock(c);
                }
                first = false;
                if (now - shown > 0.04) shown = now, layoutCode(ed, now, g, scr, lay), mirror.screenChanged();
                for (int k = 0; k < 4 && mirror.step(ed, scr, g, [](int i, uint8_t& v) -> const char* {
                         static Host h;
                         v = 50;
                         return i < 4 ? h.name[i] : "";
                     }); k++) {}
                for (int k = 0; k < 4; k++) {
                    if (!left) left = mirror.take(packet, sizeof packet);
                    if (!left || write(fd, packet, (size_t)left) != left) break;
                    left = 0;
                }
            }
            usleep(1000);
        }
    }
};

int openPty(std::string& name) {
    const int fd = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0 || grantpt(fd) || unlockpt(fd)) return -1;
    termios t;
    tcgetattr(fd, &t);
    cfmakeraw(&t);
    tcsetattr(fd, TCSANOW, &t);
    name = ptsname(fd);
    return fd;
}

int failed = 0;
void check(bool ok, const char* what, const std::string& more = "") {
    if (!ok) failed++;
    printf("%s %s%s%s\n", ok ? "ok  " : "FAIL", what, more.empty() ? "" : ": ", more.c_str());
}

std::mutex gMu;
std::multimap<double, std::string> gOsc;
bool sent(const std::string& s, double from = 0) {
    std::lock_guard<std::mutex> g(gMu);
    for (const auto& o : gOsc)
        if (o.first >= from && !o.second.compare(0, s.size(), s)) return true;
    return false;
}

// Text or file played whole
bool play(FakeTracker& t, const std::string& text) {
    std::lock_guard<std::mutex> g(t.mu);
    Label err;
    if (!t.ed.loadText(text.c_str(), (int)text.size(), err)) return fprintf(stderr, "%s\n", err.c_str()), false;
    for (int s = 0; s < kSlots; s++)
        if (t.ed.prog().block[s]) t.ed.gotoSlot(s), t.ed.act(Action::Evaluate);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    std::string port;
    const int fd = openPty(port);
    if (fd < 0) return printf("no pseudo terminals here\n"), 1;
    static FakeTracker t(fd);
    if (argc > 2 && !strcmp(argv[1], "serve")) {
        std::ifstream f(argv[2]);
        std::ostringstream s;
        s << f.rdbuf();
        const int keep = open(port.c_str(), O_RDWR | O_NOCTTY);  // (it stays there when a reader goes)
        if (!play(t, s.str())) return 1;
        printf("%s\n", port.c_str());
        fflush(stdout);
        t.again = true;
        t.start();
        t.thread.join();
        close(keep);
        return 0;
    }

    static Visuals v;
    v.onOsc = [](const std::string& s, double at) {
        std::lock_guard<std::mutex> g(gMu);
        gOsc.insert({at, s});
    };
    int lost = 0;
    {
        desk::TrackerPort p(port, false, [](const uint8_t* d, int n) { v.push(d, n); }, [&] { v.lost(), lost++; });
        usleep(200000);
        const char* const kCode = "d1 $ s \"bd_01*4\" # cutoff 1000 # pan 0.25\n\nd2 $ s \"hh*8\" # gain 1\n\nd9 $ n \"0 4\" # legato 0.5\n";
        play(t, kCode);
        t.sched.setCps(Q{1, 1});
        t.start();
        sleep(1);
        play(t, kCode);
        sleep(3);
        check(p.connected() && p.status().empty(), "the port is read");
        check(sent("/tc/note/d1 bd_01 60 "), "a note has its instrument's name");
        check(sent("/tc/fx/d1/pan 0.25"), "an effect's value");
        check(sent("/tc/fx/d1/cutoff 99") || sent("/tc/fx/d1/cutoff 100"), "cutoff in Hz");
        check(sent("/tc/note/m1 midi1 64 "), "a MIDI note");
        check(sent("/tc/code/d2 d2 $ s \"hh*8\" # gain 1"), "a block's code");
        check(sent("/tc/track/d1 1 0 0"), "a track plays");
        check(sent("/tc/clock 1 0."), "the clock");
        check(sent("/tc/load 42 "), "the audio load");
        check(sent("/tc/eval d1 1"), "an evaluate");
        desk::MirrorFrame f;
        check(v.frame(f) && f.line.size() == 3 && f.line[1].text == "d2 $ s \"hh*8\" # gain 1", "the screen's lines");

        double mutedAt;
        {
            std::lock_guard<std::mutex> g(t.mu);
            tc::press(t.ed, Control::Pattern, false), tc::press(t.ed, padCtl(1), false), tc::release(t.ed, padCtl(1)), tc::release(t.ed, Control::Pattern);
            t.mirror.move(1, 1000, "ply 2 $ silence");
            t.mirror.key((uint8_t)Control::Play, true, 1);
            t.mirror.key((uint8_t)padCtl(4), false, 1);
            t.mirror.key((uint8_t)Control::JogUp, false, -3);
            mutedAt = steadySeconds() + 0.15;
        }
        usleep(1000000);
        check(sent("/tc/track/d2 1 1 0") && sent("/tc/track/d1 1 0 0", mutedAt - 0.2) == false, "a mute is told once");
        check(!sent("/tc/note/d2", mutedAt), "a muted track's notes are not sent");
        check(sent("/tc/move ply 2 $ silence d1 1000"), "a move");
        check(!sent("/tc/drop"), "a drop waits for its cycle");
        check(sent("/tc/button play 1 1") && sent("/tc/pad 5 1 0") && sent("/tc/wheel -3 0"), "button, pad, wheel");
        {
            std::lock_guard<std::mutex> g(t.mu);
            t.mirror.move(1, 1, "");
        }
        usleep(200000);
        check(sent("/tc/drop"), "the drop");

        // each note played has its OSC, and when
        std::lock_guard<std::mutex> g(t.mu);
        std::lock_guard<std::mutex> g2(gMu);
        double worst = 0, sum = 0;
        int n = 0, missing = 0;
        std::multimap<double, std::string> osc = gOsc;
        const double end = steadySeconds() - 0.1;
        const double begin = t.played.empty() ? 0 : t.played.begin()->first;
        for (const auto& x : t.played) {
            if (x.first > end || x.first < begin + 0.5 || (x.second == "d2" && x.first > mutedAt - 0.3)) continue;
            double best = 1;
            for (const auto& o : osc)
                if (!o.second.compare(0, 11, "/tc/note/" + x.second) && fabs(o.first - x.first) < fabs(best)) best = o.first - x.first;
            if (fabs(best) > 0.05) missing++;
            else n++, sum += best, worst = std::max(worst, fabs(best));
        }
        char r[120];
        snprintf(r, sizeof r, "%d notes, %d missing, OSC after the note by %.1f ms on average, %.1f at most", n, missing, 1000 * sum / (n ? n : 1), 1000 * worst);
        check(n > 30 && !missing && worst < 0.03, "every note, on time", r);
    }
    check(lost == 1, "the end is noticed");
    t.stop();
    return failed ? 1 : 0;
}
