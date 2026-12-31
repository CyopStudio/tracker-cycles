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
#include "split.h"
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
    uint16_t litSrc[Scheduler::kLitSrcWords];
    LitRecord litRing[kLitRing];
    CodeScreen scr;
    LayoutScratch lay;
    Host host;
    TrackerMapper map;
    Scheduler sched;
    Mirror mirror;
    Editor ed{prog, cp, undo, (int)sizeof undo};
    uint16_t toEd[kMaxNodes] = {};
    std::mutex mu;
    std::atomic<bool> quit{false};
    bool again = false, restart = false;
    int fd = -1;
    std::multimap<double, std::string> played;  // when, "d1"
    std::thread thread;

    explicit FakeTracker(int port) : fd(port) {
        live.clear();
        map.init(&host, 44117.647f);
        sched.init(&live, buf, 1024, &map, storage);
        sched.setLitStorage(litSrc, litRing);
        mirror.init(fifo, sizeof fifo, scratch);
        ed.setOutput(this);
        for (int i = 0; i < 4; i++) ed.setInstrument(i, host.name[i]);
    }
    bool evaluate(const Program& p, int slot, Label&) override {
        Error e;
        uint16_t root = 0;
        const bool ok = sched.evaluate(p, slot, e, &root);
        mirror.eval(slot, ok);
        static uint16_t a[kMaxNodes], b[kMaxNodes];
        const int n = ok ? atomOrder(live, root, a, kMaxNodes) : 0;
        liveAtomOrder(p, p.at(p.block[slot]).first, b, kMaxNodes);
        for (int i = 0; i < n; i++) toEd[a[i]] = b[i];
        return ok;
    }
    uint32_t punch(uint32_t slots, const char* code, int32_t from) override {
        Error e;
        move.clear();
        const uint16_t root = code[0] ? parseExpr(move, code, (int)strlen(code), e) : 0;
        uint32_t done = 0;
        for (int i = 0; i < kSlots; i++) {
            uint16_t was = 0, is = 0;
            if (!(slots >> i & 1) || !sched.punch(i, move, root, 1764, &was, &is, qint(from))) continue;
            done |= 1u << i;
            static uint16_t a[kMaxNodes], b[kMaxNodes];
            const int n = atomOrder(live, was, a, kMaxNodes);
            atomOrder(live, is, b, kMaxNodes);
            for (int k = 0; k < n; k++) toEd[b[k]] = toEd[a[k]];
        }
        if (done) mirror.move(done, from, code);
        return done;
    }
    bool clock(int32_t& cycle, float& part, float& cps) override {
        const Q at = sched.cycleAt((int64_t)sched.block() * 128), r = sched.cps(), f = at - qint((int)qfloor(at));
        cycle = (int32_t)qfloor(at), part = (float)f.n / (float)f.d, cps = (float)r.n / (float)r.d;
        return true;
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
                if (first || restart || (again && now - started > 3)) started = now, first = true, restart = false, mirror.start(0, 44117.647f), mirror.moves(ed), sched.feedFrom();
                mirror.feed(sched, toEd);
                ed.pollHighlights(now);
                if (first || now - clockAt >= 0.04) {
                    clockAt = now;
                    MirrorClock c{};
                    c.block = sched.block();
                    clock(c.cycle, c.part, c.cps);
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

// The code of the first line that starts with `track` and those below it
std::string code(const desk::MirrorFrame& f, const std::string& track, bool lit = false) {
    std::string t;
    bool in = false;
    for (const auto& l : f.line) {
        if (l.text.size() > 2 && l.text[2] == ' ' && isdigit((unsigned char)l.text[1])) in = l.text.compare(0, 2, track) == 0;
        if (!in || l.kind != LineKind::Code) continue;
        for (const auto& r : l.runs)
            if (!lit || (r.flags & kCellLit)) t += l.text.substr((size_t)r.from, (size_t)r.n);
    }
    return t;
}

// How long after the note (s, on average) d1's step lights
double litAfter(FakeTracker& t, Visuals& v) {
    desk::MirrorFrame f;
    std::string was = "?";
    std::vector<double> on;
    // four notes: two seconds could hold only two of a slow pattern that has just begun
    for (const double end = steadySeconds() + 5; on.size() < 4 && steadySeconds() < end; usleep(500)) {
        if (!v.frame(f)) continue;
        const std::string now = code(f, "d1", true);
        if (was.empty() && !now.empty()) on.push_back(steadySeconds());
        was = now;
    }
    std::lock_guard<std::mutex> g(t.mu);
    double sum = 0;
    int n = 0;
    for (const double x : on) {
        double best = 1;
        for (const auto& p : t.played)
            if (p.second == "d1" && fabs(x - p.first) < fabs(best)) best = x - p.first;
        if (fabs(best) < 0.12) sum += best, n++;
    }
    return n > 2 ? sum / n : 9;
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
        const std::string link = "/tmp/mirror_test_port_" + std::to_string(getpid());  // the port's name stays
        unlink(link.c_str());
        if (symlink(port.c_str(), link.c_str())) return 1;
        desk::TrackerPort p(link, false, [](const uint8_t* d, int n) { v.push(d, n); }, [&] { v.lost(), lost++; });
        usleep(200000);
        const char* const kCode = "d1 $ s \"bd_01 ~ bd_01 ~\" # cutoff 1000 # pan 0.25\n\nd2 $ s \"hh*8\" # gain 1\n\nd9 $ n \"0 4\" # legato 0.5\n";
        play(t, kCode);
        t.sched.setCps(Q{1, 1});
        t.start();
        sleep(1);
        play(t, kCode);
        sleep(3);
        check(p.connected() && p.status().empty(), "the port is read");
        check(sent("/tc/sound/d1 bd_01") && sent("/tc/note/d1 60"), "a note and its instrument's name");
        check(sent("/tc/fx/d1/pan 0.25"), "an effect's value");
        check(sent("/tc/fx/d1/cutoff 99") || sent("/tc/fx/d1/cutoff 100"), "cutoff in Hz");
        check(sent("/tc/sound/m1 midi1") && sent("/tc/note/m1 64"), "a MIDI note");
        check(sent("/tc/code/d2 d2 $ s \"hh*8\" # gain 1"), "a block's code");
        check(sent("/tc/playing/d1 1") && sent("/tc/muted/d1 0"), "a track plays");
        check(sent("/tc/cycle 1") && sent("/tc/phase 0."), "the clock");
        check(sent("/tc/load 42"), "the audio load");
        check(sent("/tc/eval/d1 1") && sent("/tc/eval/d1 0"), "an evaluate");
        desk::MirrorFrame f;
        check(v.frame(f) && f.line.size() == 3 && f.line[1].text == "d2 $ s \"hh*8\" # gain 1", "the screen's lines");

        double late = litAfter(t, v), early;
        v.setLead(0, 0.05);
        usleep(200000);
        early = litAfter(t, v);
        v.setLead(0, 0);
        char ms[80];
        snprintf(ms, sizeof ms, "%.1f ms after it; 50 ms early: %.1f", late * 1000, early * 1000);
        check(fabs(late) < 0.012 && fabs(early + 0.05) < 0.012, "a step lights with its note", ms);

        // Perform mode: the first track in, and a move; the code shows it
        auto shows = [&](const std::string& want) {
            for (int k = 0; k < 40; k++, usleep(10000))
                if (v.frame(f), code(f, "d1") == want) return true;
            printf("     %s\n", code(f, "d1").c_str());
            return false;
        };
        const std::string plain = "d1 $ s \"bd_01 ~ bd_01 ~\" # cutoff 1000 # pan 0.25";
        const int below = f.line[2].y;
        {
            std::lock_guard<std::mutex> g(t.mu);
            t.ed.gotoSlot(0);
            tc::press(t.ed, Control::Perform, false);
            tc::press(t.ed, padCtl(0), false), tc::release(t.ed, padCtl(0));
            tc::press(t.ed, padCtl(12 + 9), false), tc::release(t.ed, padCtl(12 + 9));
        }
        const std::string moved = "d1 $ ply 2 $ s \"bd_01 ~ bd_01 ~\" # cutoff 1000 # pan 0.25 # cutoff 2000";
        check(shows(moved) && f.line.size() == 4 && f.line[3].y > below, "a move is in the code, the rest below it");
        check(sent("/tc/moves/d1 ply 2 $ silence # cutoff 2000"), "a track's moves");
        late = litAfter(t, v);
        snprintf(ms, sizeof ms, "%.1f ms after it", late * 1000);
        check(fabs(late) < 0.012, "a step still lights with its note", ms);
        double at = steadySeconds();
        {
            std::lock_guard<std::mutex> g(t.mu);
            t.restart = true;
        }
        usleep(400000);
        check(shows(moved) && !sent("/tc/move 1", at), "a computer that comes later sees it too");
        {
            std::lock_guard<std::mutex> g(t.mu);
            tc::press(t.ed, padCtl(0), false), tc::release(t.ed, padCtl(0));
        }
        check(shows(plain + " # cutoff 2000"), "one move off");
        {
            std::lock_guard<std::mutex> g(t.mu);
            tc::press(t.ed, Control::Perform, false), tc::press(t.ed, Control::Perform, false);
            t.ed.act(Action::Evaluate);
        }
        check(shows(plain), "an evaluate ends the moves");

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
        check(sent("/tc/muted/d2 1") && !sent("/tc/muted/d1 0", mutedAt - 0.2), "a mute is told once");
        check(!sent("/tc/trig/d2 1", mutedAt), "a muted track's notes are not sent");
        check(sent("/tc/move/code ply 2 $ silence") && sent("/tc/move/tracks d1") && sent("/tc/move/cycle 1000") && sent("/tc/move 1", mutedAt - 0.2), "a move");
        check(!sent("/tc/drop"), "a drop waits for its cycle");
        check(sent("/tc/shift 1") && sent("/tc/button/play 1") && sent("/tc/pad/5 1") && sent("/tc/wheel -3") && sent("/tc/wheel 0"), "button, pad, wheel");
        {
            std::lock_guard<std::mutex> g(t.mu);
            t.mirror.move(1, 1, "");
        }
        usleep(200000);
        check(sent("/tc/drop"), "the drop");

        {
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
                    if (o.second == "/tc/trig/" + x.second + " 1" && fabs(o.first - x.first) < fabs(best)) best = o.first - x.first;
                if (fabs(best) > 0.05) missing++;
                else n++, sum += best, worst = std::max(worst, fabs(best));
            }
            char r[120];
            snprintf(r, sizeof r, "%d notes, %d missing, OSC after the note by %.1f ms on average, %.1f at most", n, missing, 1000 * sum / (n ? n : 1), 1000 * worst);
            check(n > 30 && !missing && worst < 0.03, "every note, on time", r);
        }

        // The Tracker restarts (the Original does when its cable is pulled) while
        // a move is on, a drop is to come and notes are queued: another program,
        // its clock from 0
        {
            std::lock_guard<std::mutex> g(t.mu);
            t.punch(1, "ply 2 $ silence", 0);
            t.mirror.move(1, 100000, "rev $ silence");
        }
        check(shows("d1 $ ply 2 $ s \"bd_01 ~ bd_01 ~\" # cutoff 1000 # pan 0.25"), "a move before the restart");
        t.stop();
        close(fd);
        for (int k = 0; k < 30 && p.connected(); k++) usleep(100000);
        check(!p.connected() && !p.status().empty(), "a restart is noticed", p.status());
        const double gone = steadySeconds();
        usleep(500000);
        const int fd2 = openPty(port);
        unlink(link.c_str());
        if (fd2 < 0 || symlink(port.c_str(), link.c_str())) return 1;
        static FakeTracker t2(fd2);
        play(t2, "d1 $ s \"sn ~ hh ~\"\n");
        t2.sched.setCps(Q{1, 1});
        t2.start();
        for (int k = 0; k < 50 && !p.connected(); k++) usleep(100000);
        check(p.connected(), "it is found again by itself");
        usleep(800000);
        check(shows("d1 $ s \"sn ~ hh ~\"") && f.line.size() == 1, "its code, nothing of before");
        check(!sent("/tc/trig/d2 1", gone) && !sent("/tc/trig/m1 1", gone) && !sent("/tc/sound/d1 bd_01", gone), "no old notes");
        late = litAfter(t2, v);
        snprintf(ms, sizeof ms, "%.1f ms after it", late * 1000);
        check(fabs(late) < 0.012, "its steps light with their notes", ms);
        check(sent("/tc/sound/d1 sn", gone) && sent("/tc/moves/d1 ", gone - 1) && sent("/tc/code/d2 ", gone), "its notes, no moves, no old code by OSC");
        play(t2, "d1 $ slice 8 \"0 [2 3]\" $ s \"sn\"\n");
        std::string steps;
        for (const double end = steadySeconds() + 3; steadySeconds() < end; usleep(5000)) {
            if (!v.frame(f)) continue;
            const std::string now = code(f, "d1", true);
            if (steps.find("(" + now + ")") == std::string::npos) steps += "(" + now + ")";
        }
        check(steps.find("(0sn)") != std::string::npos && steps.find("(2sn)") != std::string::npos && steps.find("(3sn)") != std::string::npos,
              "slice's steps light, each with its slice", steps);
        t2.stop();
        close(fd2);
        unlink(link.c_str());
        for (int k = 0; k < 30 && lost < 2; k++) usleep(100000);
    }
    check(lost == 2, "the end is noticed");
    return failed ? 1 : 0;
}
