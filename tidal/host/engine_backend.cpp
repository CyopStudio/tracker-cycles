// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See engine_backend.h. Message format checked against real Tidal 1.10.3
// output (captured with a UDP listener in place of SuperDirt): one
// /dirt/play message per bundle, arguments as key / value pairs sorted by
// key: _id_ (slot number as a string), cps, cycle (event start), delta
// (event length in seconds), then the controls; strings 's', ints 'i'
// (cut, orbit, ...), everything else 'f'. The bundle time is the event
// time + latency (+ nudge, which is also sent as a control).
#include "engine_backend.h"

#include <arpa/inet.h>
#include <math.h>
#include <netdb.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

#include "check.h"
#include "engine.h"
#include "mapping.h"
#include "usb_mirror.h"
#include "parse.h"
#include "scheduler.h"

namespace proto {

using namespace tc;

namespace {

constexpr int kMsgMax = 512;
constexpr int kSide = 256;  // per slot; > kRingSize so ids outlive their entries
constexpr int64_t kFsNum = 750000, kFsDen = 17;  // the Tracker's 44117.647 Hz

std::mutex gIsrMu;  // the "interrupts off" of the host
void isrLock() { gIsrMu.lock(); }
void isrUnlock() { gIsrMu.unlock(); }

struct Msg {
    int len;
    unsigned char b[kMsgMax];
    // highlighting: the event's steps (Highlight)
    uint32_t stmt;
    uint8_t nsrc;
    uint16_t atom[kMaxSrc];
    uint8_t nfn;
    uint16_t fn[kMaxFnMarks];
    float lenSec;
};

// a live-program node that is a step: which statement, which step of it
struct AtomRef {
    uint32_t stmt;
    uint16_t idx;
    bool valid;
};

// OSC encoding
struct OscWriter {
    unsigned char* b;
    int cap, n = 0;
    bool ok = true;
    void raw(const void* p, int len) {
        if (n + len > cap) {
            ok = false;
            return;
        }
        memcpy(b + n, p, len);
        n += len;
    }
    void str(const char* s) {
        int len = (int)strlen(s) + 1;
        raw(s, len);
        static const char zero[4] = {0, 0, 0, 0};
        if (len & 3) raw(zero, 4 - (len & 3));
    }
    void i32(int32_t v) {
        uint32_t u = htonl((uint32_t)v);
        raw(&u, 4);
    }
    void f32(float f) {
        uint32_t u;
        memcpy(&u, &f, 4);
        i32((int32_t)u);
    }
};

// The mirror's notes are the Tracker's own (Entry), so visuals get the same
// from both: the Tracker's mapper makes them, with the names the code uses as
// its 48 instruments.
struct MirrorNames : TrackerHost {
    char name[48][24] = {};
    uint32_t used[48] = {}, clock = 0;
    uint64_t news = 0;  // slots the mirror hasn't told of yet
    int instrumentCount() const override { return 48; }
    InstrumentInfo instrument(int i) const override { return {name[i][0] != 0, InstrKind::OneShot, 0, name[i]}; }
    uint8_t volumeStep(int, float ratio) const override {
        const float v = 100.0f * ratio;  // (the Tracker: by its volume curve)
        return (uint8_t)(v > 100 ? 100 : v < 0 ? 0 : v);
    }
    // a name's slot: the one it has, else the one unused for longest
    int slotOf(const char* n) {
        int at = 0;
        for (int i = 0; i < 48; i++) {
            if (!strncmp(name[i], n, sizeof name[i] - 1)) return used[i] = ++clock, i;
            if (used[i] < used[at]) at = i;
        }
        snprintf(name[at], sizeof name[at], "%s", n);
        news |= 1ull << at;
        used[at] = ++clock;
        return at;
    }
};

struct Arg {
    const char* key;
    char tag;  // s i f
    char s[64];
    int32_t i;
    float f;
};

}  // namespace

struct EngineBackend::Impl : Mapper, Voice {
    // engine side (main loop thread)
    Program edit, live;
    Event buf[1024];
    Entry storage[Scheduler::kStorageEntries];
    Scheduler sched;
    Msg staging[kSlots][kRingSize];
    int nStaged[kSlots] = {0};
    Msg side[kSlots][kSide];
    uint32_t seq[kSlots] = {0};

    // the same events as the Tracker's entries, for the mirror
    MirrorNames mirrorNames;
    TrackerMapper mirrorMap;
    Entry mirrorStaged[kSlots][kRingSize];
    Entry mirrorSide[kSlots][kSide];

    const std::vector<std::string>* names = nullptr;  // Backend::instruments

    // output
    int sock = -1;
    sockaddr_storage addr{};
    socklen_t addrLen = 0;
    double latency = 0.1;
    double wall0 = 0;  // unix time of block 0
    double steady0 = 0;  // steadySeconds() of block 0
    std::chrono::steady_clock::time_point t0;

    // threads
    std::mutex mainMu, logMu;
    std::vector<std::string> pending;
    std::atomic<bool> quit{false};
    std::thread audio, mainLoop;
    bool slotFailed[kSlots] = {false};
    AtomRef atomRef[kMaxNodes] = {};   // by live node id (main loop, mainMu)
    std::mutex hlMu;
    std::vector<Highlight> hl;         // audio thread -> UI

    void say(const std::string& s) {
        std::lock_guard<std::mutex> g(logMu);
        pending.push_back(s);
    }

    // ---- Mapper (main loop) ------------------------------------------------------
    void begin(int slot) override { nStaged[slot] = 0; }

    bool map(const Program& p, int slot, const Event& e, float samplesPerCycle, float lenSamples,
             Entry& out) override {
        if (!e.isMap) return false;
        const float fs = (float)kFsNum / (float)kFsDen;
        const float cps = fs / samplesPerCycle;
        Arg args[kMaxCtl + 6];
        int na = 0;
        auto add = [&](const char* key, char tag) -> Arg& {
            Arg& a = args[na++];
            a.key = key;
            a.tag = tag;
            return a;
        };
        snprintf(add("_id_", 's').s, sizeof args[0].s, "%d", slot + 1);
        add("cps", 'f').f = cps;
        add("cycle", 'f').f = (float)e.whole.s.n / (float)e.whole.s.d;
        add("delta", 'f').f = lenSamples / fs;
        for (int i = 0; i < e.nctl; i++) {
            const Ctl& c = e.ctl[i];
            const char* key = controlDef(c.key).name;
            bool dup = false;
            for (int j = 0; j < na; j++) dup |= !strcmp(args[j].key, key);
            if (dup) continue;
            if (c.tag == 's') {
                char* t = add(key, 's').s;
                formatCtl(p, c, t, sizeof args[0].s);
                if (names && !strcmp(key, "s"))
                    for (const auto& k : *names)
                        if (!strcasecmp(k.c_str(), t)) strcpy(t, k.c_str());
            }
            else if (c.tag == 'i' || c.tag == 'b') add(key, 'i').i = (int32_t)lroundf(c.f);
            else add(key, 'f').f = c.f;
        }
        if (slot < kSampleSlots) {  // `voices` routing, as boot.ghci's tcRoute
            int voicesAt = -1, cutAt = -1;
            for (int j = 0; j < na; j++) {
                if (!strcmp(args[j].key, "voices")) voicesAt = j;
                if (!strcmp(args[j].key, "cut")) cutAt = j;
            }
            if (voicesAt < 0) {
                add("voices", 'i').i = 1;
                voicesAt = na - 1;
            }
            if (args[voicesAt].i == 1 && cutAt < 0) add("cut", 'i').i = slot + 1;
        }
        std::sort(args, args + na, [](const Arg& a, const Arg& b) { return strcmp(a.key, b.key) < 0; });
        int k = nStaged[slot]++;
        Msg& m = staging[slot][k];
        OscWriter w{m.b, kMsgMax};
        w.str("/dirt/play");
        char tags[2 * (kMaxCtl + 6) + 2] = ",";
        for (int j = 0; j < na; j++) {
            size_t l = strlen(tags);
            tags[l] = 's';
            tags[l + 1] = args[j].tag;
            tags[l + 2] = 0;
        }
        w.str(tags);
        for (int j = 0; j < na; j++) {
            w.str(args[j].key);
            if (args[j].tag == 's') w.str(args[j].s);
            else if (args[j].tag == 'i') w.i32(args[j].i);
            else w.f32(args[j].f);
        }
        m.len = w.ok ? w.n : 0;
        m.lenSec = lenSamples / fs;
        m.nsrc = m.nfn = 0;
        m.stmt = 0;
#if TC_EVENT_SRC
        for (int k = 0; k < e.nsrc; k++) {
            const AtomRef& r = atomRef[e.src[k]];
            if (!r.valid || (m.nsrc && r.stmt != m.stmt)) continue;
            m.stmt = r.stmt;
            m.atom[m.nsrc++] = r.idx;
        }
        for (int k = 0; k < e.nfn; k++) {
            const AtomRef& r = atomRef[e.fn[k] & ~kFnOn];
            if (!r.valid || ((m.nsrc || m.nfn) && r.stmt != m.stmt)) continue;
            m.stmt = r.stmt;
            m.fn[m.nfn++] = (uint16_t)(r.idx | (e.fn[k] & kFnOn));
        }
#endif
        mirrorNote(p, slot, e, samplesPerCycle, lenSamples, mirrorStaged[slot][k]);
        out.kind = EntryKind::Note;
        out.chan = (uint8_t)slot;
        out.modVal[0] = (uint16_t)k;
        return w.ok;
    }

    void mirrorNote(const Program& p, int slot, const Event& e, float samplesPerCycle, float lenSamples, Entry& x) {
        int at = -1;
        for (int i = 0; i < e.nctl && slot < kSampleSlots; i++) {
            if (strcmp(controlDef(e.ctl[i].key).name, "s") || e.ctl[i].tag != 's') continue;
            char full[64], t[16];
            formatCtl(p, e.ctl[i], full, sizeof full);
            sampleToken(full, t, sizeof t);
            const uint64_t before = mirrorNames.news;
            at = mirrorNames.slotOf(t);
            if (mirrorNames.news != before) mirrorMap.instrumentsChanged();
            break;
        }
        memset(&x, 0, sizeof x);
        if (mirrorMap.map(p, slot, e, samplesPerCycle, lenSamples, x)) return;
        // something the Tracker wouldn't play: that there was a note, all the same
        memset(&x, 0, sizeof x);
        x.chan = (uint8_t)(slot < kSampleSlots ? (at < 0 ? 255 : at) : slot - kSampleSlots);
        x.note = 60;
        x.vel = 100;
        x.dur = (uint32_t)lenSamples;
    }

    void commit(int slot, Entry* e, int n) override {
        for (int j = 0; j < n; j++) {
            uint32_t id = seq[slot]++ % kSide;
            side[slot][id] = staging[slot][e[j].modVal[0]];
            mirrorSide[slot][id] = mirrorStaged[slot][e[j].modVal[0]];
            e[j].modVal[0] = (uint16_t)id;
        }
    }

    // ---- Voice (audio thread) ------------------------------------------------------
    uint16_t noteOn(int slot, const Entry& e, uint32_t) override {
        const Msg& m = side[slot][e.modVal[0] % kSide];
        const double rel = ((double)e.block * kBlockSamples + e.offset) * kFsDen / kFsNum + latency;
        if (m.nsrc || m.nfn) {
            Highlight h;
            h.slot = slot;
            h.stmt = m.stmt;
            h.n = m.nsrc;
            for (int k = 0; k < m.nsrc; k++) h.atom[k] = m.atom[k];
            h.nfn = m.nfn;
            for (int k = 0; k < m.nfn; k++) h.fn[k] = m.fn[k];
            h.on = steady0 + rel;
            h.off = h.on + m.lenSec;
            std::lock_guard<std::mutex> g(hlMu);
            if (hl.size() < 4096) hl.push_back(h);
        }
        if (!m.len || sock < 0) return 0;
        double t = wall0 + rel;
        double sec = floor(t);
        uint32_t ntpSec = (uint32_t)((uint64_t)sec + 2208988800ULL);
        uint32_t ntpFrac = (uint32_t)((t - sec) * 4294967296.0);
        unsigned char b[kMsgMax + 32];
        OscWriter w{b, (int)sizeof b};
        w.str("#bundle");
        w.i32((int32_t)ntpSec);
        w.i32((int32_t)ntpFrac);
        w.i32(m.len);
        w.raw(m.b, m.len);
        if (w.ok) sendto(sock, b, w.n, 0, (const sockaddr*)&addr, addrLen);
        return 0;
    }
    void noteOff(int, uint8_t, uint8_t, uint8_t, uint16_t) override {}  // SuperDirt plays events out by delta / legato
    void allOff() override {}

    // ---- threads ---------------------------------------------------------------------
    void audioThread() {
        using namespace std::chrono;
        for (uint64_t b = 0; !quit; b++) {
            auto due = t0 + nanoseconds((int64_t)(b * kBlockSamples * 1e9 * kFsDen / kFsNum));
            std::this_thread::sleep_until(due);
            std::lock_guard<std::mutex> g(gIsrMu);
            sched.tick(*this);
        }
    }
    void mainThread() {
        while (!quit) {
            {
                std::lock_guard<std::mutex> g(mainMu);
                sched.update();
                for (int i = 0; i < kSlots; i++) {
                    const Error* err = sched.error(i);
                    if (err && !slotFailed[i]) say("d" + std::to_string(i + 1) + ": " + err->msg);
                    slotFailed[i] = err != nullptr;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    bool setCpsFrom(const Program& p) {
        Error err;
        int n = queryPattern(p, p.cpsExpr, Arc{Q{0, 1}, Q{1, 1}}, buf, 1024, err);
        if (n <= 0 || buf[0].v.t != VT::Num) {
            say(std::string("setcps: ") + (n < 0 ? err.msg : "needs a number"));
            return false;
        }
        const Val& v = buf[0].v;
        Q c = v.exact ? v.q : qmake(llroundf(v.fl * 100000.0f), 100000);
        if (c.n <= 0) {
            say("setcps: needs a positive number");
            return false;
        }
        sched.setCps(c);
        return true;
    }
};

EngineBackend::EngineBackend(const std::string& host, int port, double latency) : impl_(new Impl) {
    Impl& m = *impl_;
    m.names = &instruments;
    m.latency = latency;
    m.live.clear();
    m.sched.init(&m.live, m.buf, 1024, &m, m.storage, Scheduler::Hooks{isrLock, isrUnlock});
    m.sched.setSampleRate(kFsNum, kFsDen);
    m.mirrorMap.init(&m.mirrorNames, (float)kFsNum / (float)kFsDen);

    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    std::string ps = std::to_string(port);
    if (getaddrinfo(host.c_str(), ps.c_str(), &hints, &res) == 0 && res) {
        m.sock = socket(res->ai_family, SOCK_DGRAM, 0);
        memcpy(&m.addr, res->ai_addr, res->ai_addrlen);
        m.addrLen = res->ai_addrlen;
        freeaddrinfo(res);
    }
    if (m.sock < 0) addLog("engine: can't open a UDP socket to " + host + ":" + ps);
    else addLog("engine: OSC to " + host + ":" + ps + ", latency " + std::to_string(latency) + " s");

    m.t0 = std::chrono::steady_clock::now();
    m.wall0 = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    m.steady0 = std::chrono::duration<double>(m.t0.time_since_epoch()).count();
    m.audio = std::thread([&m] { m.audioThread(); });
    m.mainLoop = std::thread([&m] { m.mainThread(); });
}

EngineBackend::~EngineBackend() {
    impl_->quit = true;
    impl_->audio.join();
    impl_->mainLoop.join();
    if (impl_->sock >= 0) close(impl_->sock);
}

bool EngineBackend::alive() const { return impl_->sock >= 0; }

void EngineBackend::send(const std::string& stmt) {
    Impl& m = *impl_;
    addLog("> " + stmt);
    failed.clear();
    std::string s = stmt;
    s.erase(0, s.find_first_not_of(" \t\n"));
    s.erase(s.find_last_not_of(" \t\n") + 1);
    if (s.rfind("let ", 0) == 0) {
        if (!letsOpen_) lets_.clear();  // a new list
        letsOpen_ = true;
        lets_ += s + "\n\n";
        return;
    }
    letsOpen_ = false;
    std::lock_guard<std::mutex> g(m.mainMu);
    if (s == "hush") {
        m.sched.hush();
        return;
    }
    // mute N / unmute N / unmuteAll (as in boot.ghci; editor v2 Play + pad)
    if (s == "unmuteAll") {
        m.sched.unmuteAll();
        return;
    }
    if (s.rfind("mute ", 0) == 0 || s.rfind("unmute ", 0) == 0) {
        const bool on = s[0] == 'm';
        const int n = atoi(s.c_str() + (on ? 5 : 7));
        if (n >= 1 && n <= kSlots) m.sched.setMuted(n - 1, on);
        return;
    }
    Error e, ce;
    m.edit.clear();
    const std::string text = lets_ + s + "\n";
    if (!parseFile(m.edit, text.c_str(), (int)text.size(), e)) {
        fail(std::string("parse error: ") + e.msg);
        return;
    }
    if (!checkProgram(m.edit, ce)) {
        fail(std::string("type error: ") + ce.msg);
        return;
    }
    if (m.edit.cpsExpr) m.setCpsFrom(m.edit);
    const uint32_t h = stmtHash(s);
    for (int i = 0; i < kSlots; i++) {
        if (!m.edit.block[i]) continue;
        Error err;
        uint16_t root = 0;
        if (!m.sched.evaluate(m.edit, i, err, &root)) {
            fail("d" + std::to_string(i + 1) + ": " + err.msg);
            continue;
        }
        // the copy's steps -> (this statement, step index); ids of freed
        // trees are simply overwritten when reused
        std::vector<uint16_t> atoms;
        atomOrder(m.live, root, atoms);
        for (size_t k = 0; k < atoms.size(); k++) m.atomRef[atoms[k]] = AtomRef{h, (uint16_t)k, true};
    }
}

bool EngineBackend::punch(uint32_t slots, const std::string& code, int32_t from, uint32_t& done) {
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.mainMu);
    done = 0;
    uint16_t root = 0;
    if (!code.empty()) {
        Error e, ce;
        m.edit.clear();
        const std::string text = "d1 $ " + code + "\n";
        if (!parseFile(m.edit, text.c_str(), (int)text.size(), e) || !checkProgram(m.edit, ce)) {
            addLog("moves: " + std::string(e.msg[0] ? e.msg : ce.msg) + " in " + code);
            done = slots;  // no use trying again
            return true;
        }
        root = m.edit.at(m.edit.block[0]).first;
    }
    const Q at = qint(from);
    for (int s = 0; s < kSlots; s++) {
        uint16_t was = 0, is = 0;
        if (!(slots >> s & 1) || !m.sched.punch(s, m.edit, root, (uint32_t)(0.04 * kFsNum / kFsDen), &was, &is, at)) continue;
        done |= 1u << s;
        // the moves' own steps light nothing; the track's go on as before
        std::vector<uint16_t> a, b;
        if (const uint16_t p = m.sched.punchRoot(s)) atomOrder(m.live, p, a);
        for (const uint16_t n : a) m.atomRef[n].valid = false;
        a.clear();
        atomOrder(m.live, was, a);
        atomOrder(m.live, is, b);
        for (size_t k = 0; k < a.size() && k < b.size(); k++) m.atomRef[b[k]] = m.atomRef[a[k]];
    }
    m.sched.update();
    return true;
}

bool EngineBackend::requeue(uint32_t slots, bool now, uint32_t& done) {
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.mainMu);
    done = 0;
    for (int s = 0; s < kSlots; s++)
        if ((slots >> s & 1) && (now ? m.sched.switchNow(s, (uint32_t)(0.04 * kFsNum / kFsDen)) : m.sched.cancelSwitch(s)))
            done |= 1u << s;
    m.sched.update();
    return true;
}

bool EngineBackend::encodersTurned(uint32_t encoders) {
    if (!encoders) return true;
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.mainMu);
    const uint32_t slots = m.sched.encoderSlots(encoders);
    for (int s = 0; s < kSlots; s++)
        if (slots >> s & 1) m.sched.requery(s, (uint32_t)(0.04 * kFsNum / kFsDen));
    m.sched.update();
    return true;
}

void EngineBackend::encoderFreeze(int i) {
    std::lock_guard<std::mutex> g(impl_->mainMu);
    impl_->sched.encoderFreeze(i);
}

bool EngineBackend::encoderPlays(int i, EncoderUse& u) {
    std::lock_guard<std::mutex> g(impl_->mainMu);
    return impl_->sched.encoderPlays(i, u);
}

uint32_t EngineBackend::punchFailed() {
    std::lock_guard<std::mutex> g(impl_->mainMu);
    return impl_->sched.takePunchFailed();
}

uint32_t EngineBackend::notes(int slot, uint32_t hold) {
    std::lock_guard<std::mutex> g(impl_->mainMu);
    impl_->sched.holdNotes(hold);
    return impl_->sched.notes(slot);
}

bool EngineBackend::clock(int32_t& cycle, float& part, float& cps) {
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.mainMu);
    const Q c = m.sched.cycleAt((int64_t)m.sched.block() * kBlockSamples), r = m.sched.cps();
    cycle = (int32_t)qfloor(c);
    const Q f = c - qint(cycle);
    part = (float)f.n / (float)f.d;
    cps = (float)r.n / (float)r.d;
    return true;
}

const char* EngineBackend::mirrorName(int slot) { return impl_->mirrorNames.name[slot]; }

void EngineBackend::setIdentities(const IdentitySet* ids) {
    std::lock_guard<std::mutex> g(impl_->mainMu);
    impl_->mirrorMap.setIdentities(ids);
}

bool EngineBackend::feed(Mirror& out, bool start) {
    Impl& m = *impl_;
    std::lock_guard<std::mutex> g(m.mainMu);
    if (start) {
        m.sched.feedFrom();
        m.mirrorNames.news = ~0ull >> 16;
    }
    // SuperDirt plays them `latency` after their block
    const int64_t late = (int64_t)(m.latency * kFsNum / kFsDen);
    for (int i = 0; i < 48; i++)
        if (m.mirrorNames.news >> i & 1) out.sound(i, 100, m.mirrorNames.name[i]);
    m.mirrorNames.news = 0;
    for (int i = 0; i < kSlots; i++) {
        int64_t from;
        if (m.sched.takeCut(i, from)) out.cut(i, from + late);
        while (const Entry* q = m.sched.takeQueued(i)) {
            Entry e = m.mirrorSide[i][q->modVal[0] % kSide];
            const int64_t at = (int64_t)q->block * kBlockSamples + q->offset + late;
            e.block = (uint32_t)(at / kBlockSamples);
            e.offset = (uint8_t)(at % kBlockSamples);
            uint16_t steps[kMaxSrc];
            const Msg& src = m.side[i][q->modVal[0] % kSide];
            const int n = editorSteps ? editorSteps(i, src.stmt, src.atom, src.nsrc, steps) : 0;
            out.note(i, e, steps, n < kLitSrc ? n : kLitSrc);
        }
    }
    MirrorClock c{};
    c.block = m.sched.block();
    const int64_t heard = (int64_t)c.block * kBlockSamples - late;
    const Q r = m.sched.cps();
    c.cps = (float)r.n / (float)r.d;
    const Q at = m.sched.cycleAt(heard > 0 ? heard : 0);
    c.cycle = (int32_t)qfloor(at);
    const Q f = at - qint(c.cycle);
    c.part = (float)f.n / (float)f.d;
    out.clock(c);
    return true;
}

void EngineBackend::highlights(std::vector<Highlight>& out) {
    std::lock_guard<std::mutex> g(impl_->hlMu);
    out.insert(out.end(), impl_->hl.begin(), impl_->hl.end());
    impl_->hl.clear();
}

void EngineBackend::exclusive(const std::function<void()>& f) {
    std::lock_guard<std::mutex> g(impl_->mainMu);
    f();
}

void EngineBackend::poll() {
    std::vector<std::string> p;
    {
        std::lock_guard<std::mutex> g(impl_->logMu);
        p.swap(impl_->pending);
    }
    for (auto& l : p) addLog(l);
}

}  // namespace proto
