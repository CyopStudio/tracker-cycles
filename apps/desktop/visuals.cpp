// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See visuals.h; the messages: docs/tidal_mirror.md.
#include "visuals.h"

#include <arpa/inet.h>
#include <math.h>
#include <netdb.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>

#include "backend.h"
#include "controls.h"
#include "mapping.h"
#include "output.h"

namespace desk {

using namespace tc;
using proto::steadySeconds;

// ---- OSC --------------------------------------------------------------------------
namespace {
void put32(std::string& b, uint32_t v) {
    v = htonl(v);
    b.append((const char*)&v, 4);
}
void putStr(std::string& b, const std::string& s) {
    b.append(s.c_str(), strlen(s.c_str()));
    b.append(4 - (strlen(s.c_str()) & 3), 0);
}

std::string trackName(int slot) { return (slot < kSampleSlots ? "d" : "m") + std::to_string(slot % kSampleSlots + 1); }
std::string trackNames(uint32_t slots) {
    std::string t;
    for (int i = 0; i < kSlots; i++)
        if (slots >> i & 1) t += (t.empty() ? "" : " ") + trackName(i);
    return t;
}
}  // namespace

Osc& Osc::f(float v) {
    uint32_t u;
    memcpy(&u, &v, 4);
    tags_ += 'f';
    put32(args_, u);
    return *this;
}
Osc& Osc::i(int32_t v) {
    tags_ += 'i';
    put32(args_, (uint32_t)v);
    return *this;
}
Osc& Osc::s(const std::string& v) {
    tags_ += 's';
    putStr(args_, v);
    return *this;
}
std::string Osc::bytes() const {
    std::string b;
    putStr(b, address_);
    putStr(b, tags_);
    return b + args_;
}

static std::string oscText(const std::string& b) {
    auto str = [&](size_t& at) {
        const std::string s = b.c_str() + at;
        at += (s.size() + 4) & ~(size_t)3;
        return s;
    };
    size_t at = 0;
    std::string out = str(at);
    const std::string tags = str(at);
    for (char t : tags.substr(1)) {
        out += ' ';
        if (t == 's') {
            out += str(at);
            continue;
        }
        uint32_t u;
        memcpy(&u, b.data() + at, 4);
        at += 4;
        u = ntohl(u);
        float v;
        memcpy(&v, &u, 4);
        char x[32];
        if (t == 'f') snprintf(x, sizeof x, "%.4g", (double)v);
        else snprintf(x, sizeof x, "%d", (int)u);
        out += x;
    }
    return out;
}

void Visuals::send(const std::vector<Osc>& bundle) {
    std::string b;
    if (bundle.size() != 1) {
        putStr(b, "#bundle");
        put32(b, 0);
        put32(b, 1);  // at once
    }
    for (const Osc& m : bundle) {
        const std::string x = m.bytes();
        if (onOsc) onOsc(oscText(x), steadySeconds());
        if (bundle.size() != 1) put32(b, (uint32_t)x.size());
        b += x;
    }
    if (sock_ >= 0) sendto(sock_, b.data(), b.size(), 0, (const sockaddr*)&to_, toLen_);
}

bool Visuals::setOsc(const std::string& host, int port, double delay, std::string& err) {
    std::lock_guard<std::mutex> g(mu_);
    if (sock_ >= 0) close(sock_);
    sock_ = -1;
    delay_ = delay;
    if (host.empty()) return true;
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) == 0 && res) {
        sock_ = socket(res->ai_family, SOCK_DGRAM, 0);
        memcpy(&to_, res->ai_addr, res->ai_addrlen);
        toLen_ = (socklen_t)res->ai_addrlen;
        freeaddrinfo(res);
        const int on = 1;
        if (sock_ >= 0) setsockopt(sock_, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
    }
    if (sock_ < 0) err = "can't send OSC to " + host + ":" + std::to_string(port);
    return sock_ >= 0;
}

// ---- the stream -------------------------------------------------------------------
Visuals::Visuals() : thread_([this] { run(); }) { back_.line.resize(kCodeLines); }

Visuals::~Visuals() {
    {
        std::lock_guard<std::mutex> g(mu_);
        quit_ = true;
    }
    wake_.notify_all();
    thread_.join();
    if (sock_ >= 0) close(sock_);
}

void Visuals::push(const uint8_t* data, int n) {
    std::lock_guard<std::mutex> g(mu_);
    const double now = steadySeconds();
    in_.insert(in_.end(), data, data + n);
    size_t at = 0;
    while (in_.size() - at >= (size_t)(kMirrorHead + kMirrorTail)) {
        const uint8_t* p = in_.data() + at;
        const int len = p[2] | p[3] << 8;
        if (p[0] != kMirrorSync || len > Mirror::kScratch) {
            at++;
            continue;
        }
        if (in_.size() - at < (size_t)(kMirrorHead + len + kMirrorTail)) break;
        uint8_t sum = 0;
        for (int i = 1; i < kMirrorHead + len; i++) sum = (uint8_t)(sum + p[i]);
        if (sum != p[kMirrorHead + len]) {  // the middle of something: look on
            at++;
            continue;
        }
        message((MirrorMsg)p[1], p + kMirrorHead, len, now);
        at += (size_t)(kMirrorHead + len + kMirrorTail);
    }
    in_.erase(in_.begin(), in_.begin() + (long)at);
    wake_.notify_all();
}

void Visuals::lost() {
    std::lock_guard<std::mutex> g(mu_);
    in_.clear();
    due_.clear();
    synced_ = false;
    clockAt_ = 0;
    dropAt_ = 0;
    state_.playing = 0;
    for (int i = 0; i < kSlots; i++) track(i, false);
}

bool Visuals::frame(MirrorFrame& out) {
    std::lock_guard<std::mutex> g(mu_);
    if (!fresh_) return false;
    fresh_ = false;
    out = front_;
    return true;
}

void Visuals::message(MirrorMsg type, const uint8_t* d, int n, double now) {
    if (type == MirrorMsg::Hello) {
        if (n < 6) return;
        float rate;
        memcpy(&rate, d + 2, 4);
        synced_ = d[0] == kMirrorVersion && rate > 1000;
        if (synced_) rate_ = rate;
        due_.clear();
        for (auto& l : least_) l = {0, 0};
        clockAt_ = 0;
        again_ = now + 10;
        return;
    }
    if (!synced_) return;
    const char* t = (const char*)d;
    auto text = [&](int from) { return n > from ? std::string(t + from, (size_t)(n - from)) : std::string(); };
    switch (type) {
        case MirrorMsg::Note: {
            if (n != 1 + (int)sizeof(Entry) || d[0] >= kSlots) return;
            Due x;
            x.slot = d[0];
            memcpy(&x.e, d + 1, sizeof x.e);
            if (x.e.nmods > kMaxMods) return;
            x.at = (int64_t)x.e.block * kBlockSamples + x.e.offset;
            auto at = std::upper_bound(due_.begin(), due_.end(), x, [](const Due& a, const Due& b) { return a.at < b.at; });
            due_.insert(at, x);
            break;
        }
        case MirrorMsg::Cut: {
            if (n != 6) return;
            uint32_t block;
            memcpy(&block, d + 2, 4);
            const int64_t from = (int64_t)block * kBlockSamples + d[1];
            const int slot = d[0];
            due_.erase(std::remove_if(due_.begin(), due_.end(), [&](const Due& x) { return x.slot == slot && x.at >= from; }), due_.end());
            break;
        }
        case MirrorMsg::Clock: {
            if (n != (int)sizeof(MirrorClock)) return;
            memcpy(&clock_, d, sizeof clock_);
            // the sender's clock in ours: a message is only ever late, so the
            // earliest of the last seconds tells it best
            const double o = now - (double)clock_.block * kBlockSamples / rate_;
            const int64_t sec = (int64_t)now;
            auto& b = least_[sec % 8];
            if (b.sec != sec) b = {sec, o};
            b.least = std::min(b.least, o);
            offset_ = o;
            for (const auto& l : least_)
                if (l.sec && sec - l.sec < 8) offset_ = std::min(offset_, l.least);
            clockAt_ = now;
            send(Osc("/tc/load").i(clock_.load).i(clock_.voices).i(clock_.cap));
            break;
        }
        case MirrorMsg::State: {
            if (n != (int)sizeof(MirrorState)) return;
            const uint8_t mode = state_.mode;
            memcpy(&state_, d, sizeof state_);
            for (int i = 0; i < kSlots; i++) track(i, false);
            if (mode != state_.mode) send(Osc("/tc/perform").i(state_.mode >> 1 & 1));
            break;
        }
        case MirrorMsg::Page:
            if (n < 2) return;
            pageNo_ = d[0] + 1;
            page_ = text(2);
            send(Osc("/tc/page").i(pageNo_).s(page_));
            break;
        case MirrorMsg::Info:
            if (n > 1) send(Osc("/tc/message").s(text(1)).i(d[0]));
            break;
        case MirrorMsg::Menu: {
            std::string title, item;
            if (n > 6) {
                uint16_t h[3];
                memcpy(h, d, sizeof h);
                std::vector<std::string> s;
                for (int at = 6; at < n; at += (int)s.back().size() + 1) s.push_back(std::string(t + at, strnlen(t + at, (size_t)(n - at))));
                title = s[0];
                const size_t sel = 1u + h[0] - h[2];
                if (h[0] >= h[2] && sel < s.size()) item = s[sel];
            }
            send(Osc("/tc/menu").s(title).s(item));
            break;
        }
        case MirrorMsg::Line: line(d, n); break;
        case MirrorMsg::Screen:
            if (n != (int)sizeof(MirrorScreen)) return;
            memcpy(&back_.screen, d, sizeof back_.screen);
            shown();
            break;
        case MirrorMsg::Block:
            if (n < 1 || d[0] >= kSlots) return;
            block_[d[0]] = text(1);
            code(d[0]);
            break;
        case MirrorMsg::Sound:
            if (n < 2 || d[0] >= 48) return;
            volume_[d[0]] = d[1];
            {
                char token[16];
                sampleToken(text(2).c_str(), token, sizeof token);
                sound_[d[0]] = token;
            }
            break;
        case MirrorMsg::Eval:
            if (n == 2) send(Osc("/tc/eval").s(trackName(d[0] % kSlots)).i(d[1]));
            break;
        case MirrorMsg::Move: {
            if (n < 6) return;
            uint16_t slots;
            memcpy(&slots, d, 2);
            memcpy(&dropAt_, d + 2, 4);
            const std::string c = text(6);
            send(Osc("/tc/move").s(c).s(trackNames(slots)).i(dropAt_));
            dropCode_ = c;
            dropTracks_ = trackNames(slots);
            break;
        }
        case MirrorMsg::Key: {
            if (n != 3) return;
            const Control c = (Control)d[0];
            const int8_t k = (int8_t)d[2];
            if (c == Control::JogUp || c == Control::JogDown) send(Osc("/tc/wheel").i(k).i(d[1]));
            else if (isPad(c)) send(Osc("/tc/pad").i(padIndex(c) + 1).i(k).i(d[1]));
            else send(Osc("/tc/button").s(ctlId(c)).i(k).i(d[1]));
            break;
        }
        default: break;  // a newer Tracker's
    }
}

void Visuals::line(const uint8_t* d, int n) {
    if (n < 8 || d[0] >= kCodeLines || n != 8 + d[6] + 4 * d[7]) return;
    MirrorFrame::Line& l = back_.line[d[0]];
    int16_t y;
    memcpy(&y, d + 4, 2);
    l.kind = (LineKind)d[1];
    l.bar = (LineBar)d[2];
    l.dim = d[3];
    l.y = y;
    l.text.assign((const char*)d + 8, d[6]);
    l.runs.clear();
    const uint8_t* r = d + 8 + d[6];
    int from = 0;
    for (int i = 0; i < d[7]; i++, r += 4) {
        uint16_t look;
        memcpy(&look, r + 2, 2);
        if (from + r[0] > d[6]) return;
        l.runs.push_back({from, r[0], r[1], (uint16_t)(look & 0xFFF), (CodeStyle)(look >> 12)});
        from += r[0];
    }
}

// A frame is complete: the picture, and what changed in it as OSC.
void Visuals::shown() {
    front_ = back_;
    front_.line.resize(std::min<size_t>(back_.screen.lines, kCodeLines));
    fresh_ = true;
    if (front_.line.size() < lines_.size())
        for (size_t i = front_.line.size(); i < lines_.size(); i++) send(Osc("/tc/line").i((int)i + 1).s(""));
    lines_.resize(front_.line.size());
    std::vector<std::string> lit;
    std::string track = trackName(state_.slot % kSlots), cursor;
    Osc at("/tc/cursor");
    for (size_t i = 0; i < front_.line.size(); i++) {
        const auto& l = front_.line[i];
        std::string row;  // the text at its columns
        for (const auto& r : l.runs) {
            if ((int)row.size() < r.col) row.resize((size_t)r.col, ' ');
            row += l.text.substr((size_t)r.from, (size_t)r.n);
        }
        if (row != lines_[i]) send(Osc("/tc/line").i((int)i + 1).s(row)), lines_[i] = row;
        if (l.kind == LineKind::Code && !l.runs.empty() && l.runs[0].style >= CodeStyle::SlotPlay)
            track = l.text.substr(0, 2);
        for (size_t k = 0; k < l.runs.size(); k++) {
            const auto& r = l.runs[k];
            if ((r.flags & (kCellSel | kCellHold | kCellGap)) && cursor.empty()) {
                int n = r.n;  // (a selection goes over several styles)
                for (size_t j = k + 1; j < l.runs.size() && (l.runs[j].flags & kCellSel); j++) n = l.runs[j].col + l.runs[j].n - r.col;
                if (!(r.flags & kCellSel)) n = 0;
                at.i((int)i + 1).i(r.col + 1).i(n);
                cursor = at.bytes();
            }
            if ((r.flags & kCellLit) && l.kind == LineKind::Code) {
                Osc m("/tc/lit");
                m.s(track).i((int)i + 1).i(r.col + 1).s(l.text.substr((size_t)r.from, (size_t)r.n));
                lit.push_back(m.bytes());
                if (std::find(lit_.begin(), lit_.end(), lit.back()) == lit_.end()) send(m);
            }
        }
    }
    lit_.swap(lit);
    if (!cursor.empty() && cursor != cursor_) send(at), cursor_ = cursor;
}

void Visuals::track(int i, bool always) {
    const uint16_t on = state_.playing, off = state_.muted;
    const bool playing = on >> i & 1, muted = off >> i & 1;
    // solo mutes the others: the one that is left of several
    const bool solo = playing && !muted && (on & off) && !(on & ~off & ~(1u << i));
    const uint8_t now = (uint8_t)(playing | muted << 1 | solo << 2);
    if (now == track_[i] && !always) return;
    track_[i] = now;
    send(Osc("/tc/track/" + trackName(i)).i(playing).i(muted).i(solo));
}

void Visuals::code(int i) { send(Osc("/tc/code/" + trackName(i)).s(block_[i])); }

void Visuals::note(const Due& d) {
    const Entry& e = d.e;
    if (state_.muted >> d.slot & 1) return;
    const std::string t = trackName(d.slot);
    const bool midi = d.slot >= kSampleSlots;
    std::vector<Osc> out;
    float fine = 0;
    for (int i = 0; i < e.nmods; i++) {
        const uint16_t v = e.modVal[i];
        const float unit = v / 65535.0f, part = v / 100.0f;
        auto fx = [&](const char* name, float x) { out.push_back(Osc("/tc/fx/" + t + "/" + name).f(x)); };
        // Hz: the Tracker's table (tidal/core/mapping.cpp, cutoffValue)
        auto hz = [&] { return 20.0f * exp2f(unit * 477.0f / 50.0f); };
        switch ((TMod)e.modId[i]) {
            case TMod::FineTune: fine = (int16_t)v / 100.0f; break;
            case TMod::Slice: fx("slice", v); break;
            case TMod::CutoffLP: fx("cutoff", hz()); break;
            case TMod::CutoffHP: fx("hcutoff", hz()); break;
            case TMod::CutoffBP: fx("bandf", hz()); break;
            case TMod::Pan: fx("pan", part); break;
            case TMod::Begin: fx("begin", unit); break;
            case TMod::End: fx("end", unit); break;
            case TMod::Reverse: fx("reverse", v); break;
            case TMod::Resonance: fx("resonance", unit); break;
            case TMod::Release: fx("release", v / 1000.0f); break;
            case TMod::Attack: fx("attack", v / 1000.0f); break;
            case TMod::Overdrive: fx("shape", part); break;
            case TMod::BitDepth: fx("crush", v); break;
            case TMod::Reverb: fx("room", part); break;
            case TMod::Delay: fx("delay", part); break;
            case TMod::RevSize: fx("size", unit); break;
            case TMod::DelayTime: fx("delaytime", v / 1000.0f); break;
            case TMod::DelayFb: fx("delayfeedback", part); break;
            case TMod::Cc:
            case TMod::ParamCc:
            case TMod::ParamCcB: fx(("cc" + std::to_string(v >> 8)).c_str(), (v & 127) / 127.0f); break;
            case TMod::Bend: fx("midibend", (v - 8192) / 8192.0f); break;
            case TMod::Program: fx("progNum", v); break;
            case TMod::Touch: fx("miditouch", v / 127.0f); break;
            default: break;
        }
    }
    if (e.kind == EntryKind::Note && !(midi && (e.voices & kEntryTie))) {
        const std::string name = midi ? "midi" + std::to_string(e.chan % 16 + 1) : e.chan < 48 ? sound_[e.chan] : "";
        const int step = e.vel != 255 || midi ? e.vel : e.chan < 48 ? volume_[e.chan] : 100;
        out.push_back(Osc("/tc/note/" + t).s(name).f(e.note + fine).f(midi ? step / 127.0f : step / 100.0f).f((float)(e.dur / rate_)));
    }
    if (!out.empty()) send(out);
}

void Visuals::run() {
    std::unique_lock<std::mutex> g(mu_);
    double tick = 0;
    while (!quit_) {
        const double now = steadySeconds();
        size_t k = 0;
        for (; k < due_.size() && heardAt(due_[k].at) + delay_ <= now; k++)
            if (now - heardAt(due_[k].at) - delay_ < 0.5) note(due_[k]);  // (older: they came too late)
        due_.erase(due_.begin(), due_.begin() + (long)k);
        if (clockAt_ > 0 && now >= tick) {
            tick = std::max(tick + 0.02, now + 0.01);  // 50 a second
            // on from the last message, but not for long
            const double pos = clock_.cycle + (double)clock_.part + std::min(now - clockAt_ - delay_, 1.0) * clock_.cps;
            const int32_t cycle = (int32_t)floor(pos);
            if (dropAt_ && pos >= dropAt_) {
                dropAt_ = 0;
                send(Osc("/tc/drop").s(dropCode_).s(dropTracks_));
            }
            send(Osc("/tc/clock").i(cycle).f((float)(pos - cycle)).f(clock_.cps));
        }
        if (synced_ && now >= again_) {  // for visuals that were started later
            again_ = now + 10;
            send(Osc("/tc/page").i(pageNo_).s(page_));
            for (int i = 0; i < kSlots; i++) track(i, true), code(i);
        }
        double next = now + 0.1;
        if (clockAt_ > 0) next = std::min(next, tick);
        if (!due_.empty()) next = std::min(next, heardAt(due_[0].at) + delay_);
        wake_.wait_for(g, std::chrono::duration<double>(std::max(next - now, 0.0005)));
    }
}

// ---- the app's own editor ---------------------------------------------------------
AppMirror::AppMirror(Editor& ed, Visuals& to, int cols) : ed_(ed), to_(to), geo_{cols, 18, 8, 398} {
    mirror.init(buf_, sizeof buf_, scratch_);
}

void AppMirror::update(double now) {
    proto::Backend* b = proto::appBackend();
    const bool start = !started_;
    started_ = true;
    if (start) mirror.start(1, 750000.0f / 17);
    if (!b || !b->feed(mirror, start)) {  // real Tidal: no notes, but where the music is
        MirrorClock c{};
        if (b && b->clock(c.cycle, c.part, c.cps)) c.block = (uint32_t)(now * (750000.0 / 17) / kBlockSamples), mirror.clock(c);
    }
    if (now - looked_ >= 1) looked_ = now, mirror.recheck();
    if (now - laidOut_ >= 0.03) {
        laidOut_ = now;
        layoutCode(ed_, now, geo_, screen_, layout_);
        mirror.screenChanged();
    }
    auto steps = [&] {
        while (mirror.step(ed_, screen_, geo_, [](int i, uint8_t& volume) -> const char* {
            volume = 100;
            return proto::appBackend() ? proto::appBackend()->mirrorName(i) : "";
        })) {}
    };
    if (b) b->exclusive(steps);
    else steps();
    uint8_t out[4096];
    while (const int n = mirror.take(out, sizeof out)) to_.push(out, n);
}

}  // namespace desk
