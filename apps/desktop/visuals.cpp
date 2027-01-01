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
#include <map>

#include "backend.h"
#include "check.h"
#include "controls.h"
#include "engine.h"
#include "mapping.h"
#include "output.h"
#include "parse.h"
#include "render.h"
#include "scheduler.h"
#include "wrap.h"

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
    // (every message has one value: several in one would be d11, d12 ... in
    // TouchDesigner, which numbers them behind the address)
    for (const Osc& m : bundle) {
        const std::string x = m.bytes();
        if (onOsc) onOsc(oscText(x), steadySeconds());
        if (bundle.size() != 1) put32(b, (uint32_t)x.size());
        b += x;
    }
    if (sock_ >= 0) sendto(sock_, b.data(), b.size(), 0, (const sockaddr*)&to_, toLen_);
}

// 1, and 0 a little later: longer than a frame of the visuals.
void Visuals::pulse(const std::string& address, double now) {
    constexpr double kPulse = 0.04;
    for (Pulse& p : pulse_)
        if (p.address == address) {
            p.off = now + kPulse;
            return send({Osc(address).i(0), Osc(address).i(1)});
        }
    pulse_.push_back({now + kPulse, address});
    send(Osc(address).i(1));
}

bool Visuals::setOsc(const std::string& host, int port, std::string& err) {
    std::lock_guard<std::mutex> g(mu_);
    if (sock_ >= 0) close(sock_);
    sock_ = -1;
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
    if (sock_ >= 0) again_ = 0;  // the states, for the new one
    return sock_ >= 0;
}

void Visuals::setLead(double osc, double steps) {
    std::lock_guard<std::mutex> g(mu_);
    oscLead_ = osc;
    stepLead_ = steps;
    wake_.notify_all();
}

int Visuals::notes() {
    std::lock_guard<std::mutex> g(mu_);
    return notes_;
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
    glow_.clear();
    for (auto& b : block_) b.timed = false;
    synced_ = false;
    clockAt_ = 0;
    dropAt_ = 0;
    state_.playing = 0;
    for (int i = 0; i < kSlots; i++) track(i, false), setMove(i, "");
    shown();
}

bool Visuals::frame(MirrorFrame& out) {
    std::lock_guard<std::mutex> g(mu_);
    const double now = steadySeconds() + stepLead_;
    movesDue(now);
    if (!light(now)) return false;
    out = shown_;
    return true;
}

static std::string solid(const std::string& s) {  // without blanks and breaks
    std::string t;
    for (const char c : s)
        if (!isspace((unsigned char)c)) t += c;
    return t;
}

// What plays: the sender's text parsed again, with Perform mode's code around
// it as the Tracker does it; and where its steps are, with the sender's node
// for each (both list them in atomOrder).
void Visuals::build(Block& b) {
    static Program p;
    static Span spans[kMaxNodes];
    static char text[kLayoutText + 1];
    static uint16_t node[kMaxNodes];
    b.step.clear();
    b.from.clear();
    b.text = b.raw;
    const bool timed = b.timed;  // (an edit leaves the other steps their nodes)
    b.timed = false;
    Error e;
    p.clear();
    const std::string file = b.raw + "\n";
    if (b.raw.empty() || !parseFile(p, file.c_str(), (int)file.size(), e)) return;
    uint16_t blk = 0;
    for (int i = 0; i < kSlots && !blk; i++) blk = p.block[i];
    if (!blk || !p.at(blk).first) return;
    const uint16_t base = p.at(blk).first;
    auto render = [&] {
        memset(spans, 0, sizeof spans);
        Renderer r(text, sizeof text, spans);
        r.setBreaks(true);
        const int n = r.blockNode(p, blk);
        return r.overflow() ? std::string() : std::string(text, (size_t)std::min(n, kLayoutText));
    };
    if (render() != b.raw) return;
    const int k = atomOrder(p, base, node, kMaxNodes);
    if (!b.move.empty()) {
        const std::string head = solid(b.raw.substr(0, spans[base].start)), own = solid(b.raw).substr(head.size());
        const uint16_t root = parseExpr(p, b.move.c_str(), (int)b.move.size(), e), quiet = root ? findSilence(p, root) : 0;
        if (quiet) {
            p.at(blk).first = quiet == root ? base : root;
            if (quiet != root) p.replace(quiet, base);
            const std::string t = render(), all = solid(t);
            const size_t before = t.empty() ? 0 : solid(t.substr(0, spans[base].start)).size();
            const size_t at = all.find(own, std::max(head.size(), before ? before - 1 : 0));
            if (!t.empty() && at != std::string::npos) {
                b.text = t;
                b.from.assign(all.size(), -1);
                for (size_t i = 0; i < head.size(); i++) b.from[i] = (int)i;
                for (size_t i = 0; i < own.size(); i++) b.from[at + i] = (int)(head.size() + i);
            } else {
                p.clear();  // (as it is, then)
                if (!parseFile(p, file.c_str(), (int)file.size(), e)) return;
                render();
            }
        }
    }
    if (k != (int)b.ids.size()) return;  // (a let: its steps are elsewhere)
    for (int j = 0; j < k; j++)
        if (isStepAtom(p.at(node[j]).kind)) b.step.push_back({b.ids[(size_t)j], spans[node[j]].start, spans[node[j]].end});
    b.timed = timed;
}

bool Visuals::setMove(int slot, const std::string& code) {
    Block& b = block_[slot];
    b.nextAt = 0;
    std::string c = code;
    for (const char* more : {" |< voices 2", " |< voices 3"})  // (the Tracker's help for echoes)
        if (c.size() > strlen(more) && c.compare(c.size() - strlen(more), std::string::npos, more) == 0) c.resize(c.size() - strlen(more));
    if (c == b.move) return false;
    b.move = c;
    build(b);
    send(Osc("/tc/moves/" + trackName(slot)).s(c));
    return true;
}

// The drops whose cycle has come
void Visuals::movesDue(double now) {
    bool any = false;
    for (int i = 0; i < kSlots; i++)
        if (block_[i].nextAt && clockAt_ > 0 && position(now) >= block_[i].nextAt) any |= setMove(i, std::string(block_[i].next));
    if (any) shown();
}

// Where `text` is on the lines from `at` on: line and character of each of its
// own, blanks and breaks aside; empty if the lines show something else.
static std::vector<std::pair<int, int>> placed(const MirrorFrame& f, size_t at, const std::string& text) {
    std::vector<std::pair<int, int>> out(text.size(), {-1, 0});
    size_t line = at;
    int c = 0;
    for (size_t i = 0; i < text.size(); i++) {
        if (isspace((unsigned char)text[i])) continue;
        for (;; c++) {
            if (line >= f.line.size() || f.line[line].kind != LineKind::Code) return {};
            const std::string& l = f.line[line].text;
            while (c < (int)l.size() && l[(size_t)c] == ' ') c++;
            if (c < (int)l.size()) break;
            line++;
            c = -1;
        }
        if (f.line[line].text[(size_t)c] != text[i]) return {};
        out[i] = {(int)line, c++};
    }
    for (; line < f.line.size() && c < (int)f.line[line].text.size(); c++)  // more than the text: being typed
        if (f.line[line].text[(size_t)c] != ' ') return {};
    return out;
}

static bool startsBlock(const MirrorFrame::Line& l) {
    return l.kind == LineKind::Code && l.text.size() > 2 && (l.text[0] == 'd' || l.text[0] == 'm') && isdigit((unsigned char)l.text[1]) && l.text[2] == ' ';
}

// The screen's lines with the code of the moves in it, what is below moved
// down (and the picture made smaller if it wouldn't fit).
void Visuals::compose() {
    front_ = screen_;
    MirrorScreen& scr = front_.screen;
    const int lineH = std::max<int>(scr.lineH, 1);
    int added = 0;
    for (size_t i = 0; i < front_.line.size(); i++) {
        if (!startsBlock(front_.line[i]) || front_.line[i].bar != LineBar::Playing) continue;
        const int slot = front_.line[i].text[1] - '1' + (front_.line[i].text[0] == 'm' ? kSampleSlots : 0);
        if (slot < 0 || slot >= kSlots || block_[slot].move.empty() || block_[slot].from.empty()) continue;
        const Block& b = block_[slot];
        const auto at = placed(front_, i, b.raw);
        if (at.empty()) continue;
        std::vector<MirrorFrame::Run> look;  // of the characters of raw, blanks aside
        size_t last = i;
        for (const auto& c : at) {
            if (c.first < 0) continue;
            last = std::max(last, (size_t)c.first);
            for (const auto& run : front_.line[(size_t)c.first].runs)
                if (c.second >= run.from && c.second < run.from + run.n) look.push_back(run);
        }
        const int cols = std::max<int>(scr.cols, 8), n = (int)b.text.size();
        TextWrap w(b.text.c_str(), n, cols);
        std::vector<MirrorFrame::Line> lines;
        size_t solidAt = 0;
        bool quote = false;
        for (int k = 0; k < n; k++) {
            int row, col;
            w.at(k, row, col);
            while ((int)lines.size() <= row) {
                lines.push_back(front_.line[i]);
                lines.back().text.clear();
                lines.back().runs.clear();
                lines.back().y = front_.line[i].y + ((int)lines.size() - 1) * lineH;
            }
            auto& l = lines[(size_t)row];
            const char c = b.text[(size_t)k];
            MirrorFrame::Run run{(int)l.text.size(), 1, col, 0, CodeStyle::Text};
            if (!isspace((unsigned char)c)) {
                const int from = solidAt < b.from.size() ? b.from[solidAt] : -1;
                solidAt++;
                if (from >= 0 && from < (int)look.size()) {
                    run.flags = look[(size_t)from].flags, run.style = look[(size_t)from].style;
                } else {
                    run.flags = kCellMove;
                    if (c == '"') quote = !quote, run.style = CodeStyle::Quote;
                    else if (isdigit((unsigned char)c) || c == '.') run.style = CodeStyle::Num;
                    else if (isalpha((unsigned char)c)) run.style = quote ? CodeStyle::Word : CodeStyle::Fn;
                }
            } else if (!l.runs.empty() && c == ' ') {  // a blank goes with what is on both sides of it
                const int next = solidAt < b.from.size() ? b.from[solidAt] : -1;
                const uint16_t before = l.runs.back().flags;
                if (next < 0) run.flags = before & kCellMove;
                else if (next < (int)look.size()) run.flags = before & look[(size_t)next].flags & kCellSel;
            }
            l.text += c == '\n' ? ' ' : c;
            if (!l.runs.empty() && l.runs.back().flags == run.flags && l.runs.back().style == run.style && l.runs.back().col + l.runs.back().n == col) l.runs.back().n++;
            else l.runs.push_back(run);
        }
        const int more = ((int)lines.size() - (int)(last - i + 1)) * lineH, y = front_.line[i].y;
        front_.line.erase(front_.line.begin() + (long)i, front_.line.begin() + (long)last + 1);
        front_.line.insert(front_.line.begin() + (long)i, lines.begin(), lines.end());
        for (size_t k = i + lines.size(); k < front_.line.size(); k++) front_.line[k].y += more;
        if (scr.flashY > y) scr.flashY = (int16_t)(scr.flashY + more);
        else if (scr.flashY + scr.flashH > y) scr.flashH = (int16_t)(scr.flashH + more);
        added += more;
        i += lines.size() - 1;
    }
    if (added > 0 && !front_.line.empty())
        scr.areaH = (int16_t)(scr.areaH + std::max(0, std::min(added, front_.line.back().y + lineH - scr.areaH)));
}

bool Visuals::light(double now) {
    glow_.erase(std::remove_if(glow_.begin(), glow_.end(), [&](const Glow& g) { return heardAt(g.off) <= now; }), glow_.end());
    std::string key;  // what is lit
    for (const Glow& g : glow_)
        if (heardAt(g.on) <= now && !(state_.muted >> g.slot & 1)) {
            key += (char)('A' + g.slot);
            for (const uint16_t s : g.steps) key += std::to_string(s) + ",";
        }
    if (!fresh_ && key == glowKey_) return false;
    fresh_ = false;
    glowKey_ = key;
    shown_ = front_;
    for (size_t i = 0; i < shown_.line.size(); i++) {
        if (!startsBlock(shown_.line[i])) continue;
        const int slot = shown_.line[i].text[1] - '1' + (shown_.line[i].text[0] == 'm' ? kSampleSlots : 0);
        if (slot < 0 || slot >= kSlots) continue;
        const Block& b = block_[slot];
        if (!b.timed) continue;  // as the sender shows it
        const auto at = placed(front_, i, b.text);
        if (at.empty()) continue;
        std::map<int, std::vector<int>> cells;  // by line: 1 a step, 2 it is lit
        auto mark = [&](const Step& s, int what) {
            for (int c = s.start; c < s.end && c < (int)at.size(); c++) {
                if (at[(size_t)c].first < 0) continue;
                auto& v = cells[at[(size_t)c].first];
                v.resize(shown_.line[(size_t)at[(size_t)c].first].text.size());
                v[(size_t)at[(size_t)c].second] = what;
            }
        };
        for (const Step& s : b.step) mark(s, 1);
        for (const Glow& g : glow_)
            if (g.slot == slot && heardAt(g.on) <= now && !(state_.muted >> slot & 1))
                for (const uint16_t node : g.steps)
                    for (const Step& s : b.step)
                        if (s.node == node) mark(s, 2);
        for (const auto& x : cells) {
            auto& l = shown_.line[(size_t)x.first];
            std::vector<MirrorFrame::Run> runs;
            for (const auto& r : l.runs)
                for (int c = 0; c < r.n; c++) {
                    MirrorFrame::Run one{r.from + c, 1, r.col + c, r.flags, r.style};
                    const int what = (size_t)one.from < x.second.size() ? x.second[(size_t)one.from] : 0;
                    if (what) one.flags = (uint16_t)((one.flags & ~kCellLit) | (what == 2 ? kCellLit : 0));
                    if (c && runs.back().flags == one.flags) runs.back().n++;
                    else runs.push_back(one);
                }
            l.runs.swap(runs);
        }
    }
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
        // (it may have been restarted: nothing from before counts)
        glow_.clear();
        dropAt_ = 0;
        for (int i = 0; i < kSlots; i++) {
            setMove(i, "");
            block_[i] = Block();
        }
        for (auto& name : sound_) name.clear();
        return;
    }
    if (!synced_) return;
    const char* t = (const char*)d;
    auto text = [&](int from) { return n > from ? std::string(t + from, (size_t)(n - from)) : std::string(); };
    switch (type) {
        case MirrorMsg::Note: {
            const int more = n - 1 - (int)sizeof(Entry);
            if (more < 0 || more % 2 || d[0] >= kSlots) return;
            Due x;
            x.slot = d[0];
            memcpy(&x.e, d + 1, sizeof x.e);
            if (x.e.nmods > kMaxMods) return;
            Block& b = block_[x.slot];
            x.known = more > 0;
            for (int i = 0; i < more; i += 2) {
                uint16_t id;
                memcpy(&id, d + 1 + sizeof x.e + i, 2);
                x.steps.push_back(id);
                x.known &= std::any_of(b.step.begin(), b.step.end(), [&](const Step& s) { return s.node == id; });
            }
            b.timed = x.known;
            x.at = (int64_t)x.e.block * kBlockSamples + x.e.offset;
            auto at = std::upper_bound(due_.begin(), due_.end(), x, [](const Due& a, const Due& b) { return a.at < b.at; });
            due_.insert(at, x);
            if (x.known && x.e.kind == EntryKind::Note) {
                // as the editor lights them (Editor::pollHighlights)
                Glow g{x.slot, x.at, 0, x.steps};
                g.off = g.on + (int64_t)(std::max(x.e.dur ? x.e.dur / rate_ : 0.25, 0.08) * rate_);
                for (Glow& o : glow_)
                    if (o.slot == g.slot && o.on < g.on && o.off > g.on) o.off = g.on;
                glow_.push_back(g);
            }
            break;
        }
        case MirrorMsg::Cut: {
            if (n != 6) return;
            uint32_t block;
            memcpy(&block, d + 2, 4);
            const int64_t from = (int64_t)block * kBlockSamples + d[1];
            const int slot = d[0];
            due_.erase(std::remove_if(due_.begin(), due_.end(), [&](const Due& x) { return x.slot == slot && x.at >= from; }), due_.end());
            glow_.erase(std::remove_if(glow_.begin(), glow_.end(), [&](const Glow& x) { return x.slot == slot && x.on >= from; }), glow_.end());
            break;
        }
        case MirrorMsg::Clock: {
            if (n != (int)sizeof(MirrorClock)) return;
            memcpy(&clock_, d, sizeof clock_);
            // the sender's clock in ours: a message is only ever late, so the
            // earliest of the last seconds tells it best
            const double o = now - (double)clock_.block * kBlockSamples / rate_;
            const int64_t sec = (int64_t)now;
            if (o - offset_ > 0.3)  // the Tracker's clock stood still (MIDI Stop from outside)
                for (auto& l : least_) l = {};
            auto& b = least_[sec % 8];
            if (b.sec != sec) b = {sec, o};
            b.least = std::min(b.least, o);
            offset_ = o;
            for (const auto& l : least_)
                if (l.sec && sec - l.sec < 8) offset_ = std::min(offset_, l.least);
            clockAt_ = now;
            send({Osc("/tc/load").i(clock_.load), Osc("/tc/voices").i(clock_.voices)});
            break;
        }
        case MirrorMsg::State: {
            if (n != (int)sizeof(MirrorState)) return;
            const uint8_t mode = state_.mode;
            const uint16_t before = state_.playing;
            memcpy(&state_, d, sizeof state_);
            bool ended = false;
            for (int i = 0; i < kSlots; i++)
                if ((before & ~state_.playing) >> i & 1) ended |= setMove(i, "");
            if (ended) shown();
            for (int i = 0; i < kSlots; i++) track(i, false);
            if (mode != state_.mode) send(Osc("/tc/perform").i(state_.mode >> 1 & 1));
            break;
        }
        case MirrorMsg::Page:
            if (n < 2) return;
            pageNo_ = d[0] + 1;
            page_ = text(2);
            send({Osc("/tc/page").i(pageNo_), Osc("/tc/page/name").s(page_)});
            break;
        case MirrorMsg::Info:
            if (n > 1) send({Osc("/tc/message/error").i(d[0]), Osc("/tc/message").s(text(1))});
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
            send({Osc("/tc/menu").s(title), Osc("/tc/menu/item").s(item)});
            break;
        }
        case MirrorMsg::Line: line(d, n); break;
        case MirrorMsg::Screen:
            if (n != (int)sizeof(MirrorScreen)) return;
            memcpy(&back_.screen, d, sizeof back_.screen);
            screen_ = back_;
            screen_.line.resize(std::min<size_t>(back_.screen.lines, kCodeLines));
            shown();
            break;
        case MirrorMsg::Block:
            if (n < 1 || d[0] >= kSlots) return;
            {
                Block& b = block_[d[0]];
                b.raw = text(1).c_str();
                const int ids = 2 + (int)b.raw.size();
                b.ids.resize(n > ids ? (size_t)(n - ids) / 2 : 0);
                if (!b.ids.empty()) memcpy(b.ids.data(), d + ids, 2 * b.ids.size());
                build(b);
                if (!b.move.empty()) shown();
                fresh_ = true;
            }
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
            // what it plays now has no moves yet (Editor::perfForget)
            if (n == 2 && d[1] && setMove(d[0] % kSlots, "")) shown();
            if (n == 2) pulse((d[1] ? "/tc/eval/" : "/tc/refused/") + trackName(d[0] % kSlots), now);
            break;
        case MirrorMsg::Move: {
            if (n < 6) return;
            uint16_t slots;
            memcpy(&slots, d, 2);
            int32_t from;
            memcpy(&from, d + 2, 4);
            const std::string c = text(6);
            for (int i = 0; i < kSlots; i++) {
                if (!(slots >> i & 1)) continue;
                block_[i].next = c;
                block_[i].nextAt = from;
                if (from <= 0) fresh_ |= setMove(i, c);
            }
            if (fresh_) shown();
            if (from < 0) break;  // (it was on before we listened: nothing happens now)
            dropAt_ = from;
            send({Osc("/tc/move/code").s(c), Osc("/tc/move/tracks").s(trackNames(slots)), Osc("/tc/move/cycle").i(dropAt_)});
            pulse("/tc/move", now);
            break;
        }
        case MirrorMsg::Key: {
            if (n != 3) return;
            const Control c = (Control)d[0];
            const int8_t k = (int8_t)d[2];
            if (k && shift_ != d[1]) send(Osc("/tc/shift").i(shift_ = d[1]));
            if (c == Control::JogUp || c == Control::JogDown) send({Osc("/tc/wheel").i(k), Osc("/tc/wheel").i(0)});
            else if (isPad(c)) send(Osc("/tc/pad/" + std::to_string(padIndex(c) + 1)).i(k));
            else send(Osc(std::string("/tc/button/") + ctlId(c)).i(k));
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

static std::vector<Osc> litStep(const std::string& track, int line, int col, const std::string& text) {
    const std::string a = "/tc/lit/" + track;
    return {Osc(a + "/line").i(line + 1), Osc(a + "/column").i(col + 1), Osc(a).s(text)};
}

// A frame is complete, or the moves changed: the picture, and what changed in it as OSC.
void Visuals::shown() {
    compose();
    fresh_ = true;
    if (front_.line.size() < lines_.size())
        for (size_t i = front_.line.size(); i < lines_.size(); i++) send(Osc("/tc/line/" + std::to_string(i + 1)).s(""));
    lines_.resize(front_.line.size());
    std::vector<std::string> lit;
    std::string track = trackName(state_.slot % kSlots), cursor;
    std::vector<Osc> at;
    for (size_t i = 0; i < front_.line.size(); i++) {
        const auto& l = front_.line[i];
        std::string row;  // the text at its columns
        for (const auto& r : l.runs) {
            if ((int)row.size() < r.col) row.resize((size_t)r.col, ' ');
            row += l.text.substr((size_t)r.from, (size_t)r.n);
        }
        if (row != lines_[i]) send(Osc("/tc/line/" + std::to_string(i + 1)).s(row)), lines_[i] = row;
        if (l.kind == LineKind::Code && !l.runs.empty() && l.runs[0].style >= CodeStyle::SlotPlay && l.runs[0].style != CodeStyle::Encoder)
            track = l.text.substr(0, 2);
        for (size_t k = 0; k < l.runs.size(); k++) {
            const auto& r = l.runs[k];
            if ((r.flags & (kCellSel | kCellHold | kCellGap)) && cursor.empty()) {
                int n = r.n;  // (a selection goes over several styles)
                for (size_t j = k + 1; j < l.runs.size() && (l.runs[j].flags & kCellSel); j++) n = l.runs[j].col + l.runs[j].n - r.col;
                if (!(r.flags & kCellSel)) n = 0;
                at = {Osc("/tc/cursor/line").i((int)i + 1), Osc("/tc/cursor/column").i(r.col + 1), Osc("/tc/cursor/length").i(n)};
                cursor = at[0].bytes() + at[1].bytes() + at[2].bytes();
            }
            const int slot = track[1] - '1' + (track[0] == 'm' ? kSampleSlots : 0);
            if ((r.flags & kCellLit) && l.kind == LineKind::Code && slot >= 0 && slot < kSlots && !block_[slot].timed) {  // (else note() tells)
                const auto m = litStep(track, (int)i, r.col, l.text.substr((size_t)r.from, (size_t)r.n));
                lit.push_back(m[0].bytes() + m[1].bytes() + m[2].bytes());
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
    const std::string t = trackName(i);
    send({Osc("/tc/playing/" + t).i(playing), Osc("/tc/muted/" + t).i(muted), Osc("/tc/solo/" + t).i(solo)});
}

void Visuals::code(int i) { send(Osc("/tc/code/" + trackName(i)).s(block_[i].raw)); }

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
        out.push_back(Osc("/tc/sound/" + t).s(name));
        out.push_back(Osc("/tc/volume/" + t).f(midi ? step / 127.0f : step / 100.0f));
        out.push_back(Osc("/tc/length/" + t).f((float)(e.dur / rate_)));
        out.push_back(Osc("/tc/note/" + t).f(e.note + fine));
        out.push_back(Osc("/tc/count/" + t).i(++count_[d.slot]));
        send(out);
        notes_++;
        pulse("/tc/trig/" + t, steadySeconds());  // last: what it plays is there
        for (size_t i = 0; d.known && i < front_.line.size(); i++) {
            if (!startsBlock(front_.line[i]) || front_.line[i].text.compare(0, 2, t)) continue;
            const Block& b = block_[d.slot];
            const auto at = placed(front_, i, b.text);
            for (const Step& s : b.step) {
                if (at.empty() || std::find(d.steps.begin(), d.steps.end(), s.node) == d.steps.end() || s.start >= (int)at.size()) continue;
                const auto& p = at[(size_t)s.start];
                for (const auto& r : front_.line[(size_t)std::max(0, p.first)].runs)
                    if (p.first >= 0 && p.second >= r.from && p.second < r.from + r.n)
                        send(litStep(t, p.first, r.col + p.second - r.from, b.text.substr((size_t)s.start, (size_t)(s.end - s.start))));
            }
            if (!at.empty()) break;
        }
    } else if (!out.empty()) {
        send(out);
    }
}

void Visuals::run() {
    std::unique_lock<std::mutex> g(mu_);
    double tick = 0;
    while (!quit_) {
        const double now = steadySeconds();
        movesDue(now + stepLead_);
        for (size_t i = 0; i < pulse_.size();)
            if (pulse_[i].off <= now) send(Osc(pulse_[i].address).i(0)), pulse_.erase(pulse_.begin() + (long)i);
            else i++;
        size_t k = 0;
        for (; clockAt_ > 0 && k < due_.size() && heardAt(due_[k].at) - oscLead_ <= now; k++)
            if (now - heardAt(due_[k].at) + oscLead_ < 0.5) note(due_[k]);  // (older: they came too late)
        due_.erase(due_.begin(), due_.begin() + (long)k);
        if (clockAt_ > 0 && now >= tick) {
            tick = std::max(tick + 0.02, now + 0.01);  // 50 a second
            // on from the last message, but not for long
            const double pos = position(now + oscLead_);
            const int32_t cycle = (int32_t)floor(pos);
            if (dropAt_ && pos >= dropAt_) {
                dropAt_ = 0;
                pulse("/tc/drop", now);
            }
            send({Osc("/tc/cycle").i(cycle), Osc("/tc/phase").f((float)(pos - cycle)), Osc("/tc/cps").f(clock_.cps)});
        }
        if (synced_ && now >= again_) {  // for visuals that were started later
            again_ = now + 10;
            send({Osc("/tc/page").i(pageNo_), Osc("/tc/page/name").s(page_)});
            for (int i = 0; i < kSlots; i++) track(i, true), code(i), send(Osc("/tc/moves/" + trackName(i)).s(block_[i].move));
        }
        double next = now + 0.1;
        if (clockAt_ > 0) next = std::min(next, tick);
        if (clockAt_ > 0 && !due_.empty()) next = std::min(next, heardAt(due_[0].at) - oscLead_);
        for (const Pulse& p : pulse_) next = std::min(next, p.off);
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
    if (start) mirror.start(1, 750000.0f / 17), mirror.moves(ed_);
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
