// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See output.h.
#include "output.h"

#include "usb_mirror.h"

#include <stdio.h>
#include <string.h>

#include <fstream>
#include <sstream>

#include "render.h"

using namespace tc;

namespace proto {

namespace {
Backend* gBackend = nullptr;

std::string launchHead(const Program& p, int slot) {
    const uint16_t b = p.block[slot];
    const std::string n = std::to_string(slot + 1);
    if (!b) return "d" + n;
    const Node& bn = p.at(b);
    switch (blockLaunch(bn)) {
        case Launch::JumpMod: return "jumpMod " + n + " " + std::to_string(bn.b);
        case Launch::JumpIn: return "jumpIn " + n + " " + std::to_string(bn.b);
        default: return "d" + n;
    }
}
}  // namespace

Backend* appBackend() { return gBackend; }
void setAppBackend(Backend* b) { gBackend = b; }

std::string BackendOutput::evalText(const Program& p, int slot, std::string* errOut) {
    static char buf[8192];
    Renderer r(buf, sizeof buf);
    buf[0] = 0;
    const uint16_t b = p.block[slot];
    if (!b || !p.at(b).first) return "d" + std::to_string(slot + 1) + " silence";
    if (slot < kSampleSlots) {
        r.block(p, slot);
        return buf;
    }
    // MIDI channel: route to SuperDirt's MIDI target (spec 9.1); this never
    // goes into the tree or the .tidal file.
    r.expr(p, p.at(b).first);
    if (r.overflow() && errOut) *errOut = "block too long";
    // |< : the block's own values win (a `# midichan` in the code), the
    // slot's channel only fills in (same rule as the device mapper)
    return launchHead(p, slot) + " $ (" + buf + ") |< s \"midi\" |< midichan " +
           std::to_string(slot - kSampleSlots);
}

std::string BackendOutput::numbered(const Program& p, int slot, std::string* err) {
    std::unique_ptr<Program> q(new Program(p));
    const uint16_t b = q->block[slot], x = q->copyExpanded(p, q->at(b).first);
    if (!x) return evalText(p, slot, err);
    q->at(b).first = x;
    encodersToNumbers(*q, x, ~0u, slot >= kSampleSlots, false);
    return evalText(*q, slot, err);
}

void BackendOutput::encodersTurned(uint32_t encoders) {
    if (!backend_ || backend_->encodersTurned(encoders)) return;
    for (int s = 0; s < kSlots; s++) {
        if (!turning_[s] || !before_[s].empty()) continue;  // (a queued switch: not before it)
        const Program& p = *turning_[s];
        if (!(encodersIn(p, p.at(p.block[s]).first) & encoders)) continue;
        const std::string x = numbered(p, s, nullptr);
        const size_t at = x.find(" $ ");
        if (at == std::string::npos) continue;
        const std::string now = "d" + std::to_string(s + 1) + x.substr(at);
        if (now != sent_[s]) send(sent_[s] = now);
    }
}

void BackendOutput::encoderFreeze(int i) {
    if (backend_) backend_->encoderFreeze(i);
    for (int s = 0; s < kSlots; s++) {
        if (!turning_[s]) continue;
        Program& p = *turning_[s];
        const uint16_t x = p.copyExpanded(p, p.at(p.block[s]).first);
        if (!x) continue;
        p.at(p.block[s]).first = x;
        encodersToNumbers(p, x, 1u << i, s >= kSampleSlots, false);
    }
}

bool BackendOutput::encoderPlays(int i, EncoderUse& u) {
    if (backend_ && backend_->encoderPlays(i, u)) return true;
    for (int s = 0; s < kSlots && !u.node; s++)
        if (turning_[s]) u = findEncoder(*turning_[s], turning_[s]->at(turning_[s]->block[s]).first, i, s >= kSampleSlots);
    return u.node != 0;
}

bool BackendOutput::evaluate(const Program& p, int slot, Label& msg) {
    const bool ok = evaluateNow(p, slot, msg);
    if (mirror) mirror->eval(slot, ok);
    return ok;
}

bool BackendOutput::evaluateNow(const Program& p, int slot, Label& msg) {
    std::string err;
    const uint16_t code = p.block[slot] ? p.at(p.block[slot]).first : 0;
    turning_[slot].reset(!encodersKnown() && encodersIn(p, code) ? new Program(p) : nullptr);
    const std::string text = turning_[slot] ? numbered(p, slot, &err) : evalText(p, slot, &err);
    if (!err.empty()) {
        msg = err.c_str();
        return false;
    }
    // the lets first (GHCi needs them defined; one line each)
    for (int i = 0; i < p.allBlockCount(); i++) {
        const uint16_t b = p.allBlockAt(i);
        if (!p.isLet(b) || !p.at(b).first) continue;
        char buf[2048];
        Renderer r(buf, sizeof buf);
        buf[0] = 0;
        r.blockNode(p, b);
        send(buf);
    }
    send(text);
    if (gBackend && !gBackend->failed.empty()) {
        msg = gBackend->failed.c_str();
        return false;
    }
    if (!text.compare(0, 8, "jumpMod ")) {  // may be cancelled
        if (before_[slot].empty()) before_[slot] = sent_[slot].empty() ? "d" + std::to_string(slot + 1) + " silence" : sent_[slot];
    } else {
        before_[slot].clear();
    }
    sent_[slot] = text;
    // remember its steps for highlighting (the old statement's events keep
    // sounding until the switch, so a few are kept)
    Evaluated ev{stmtHash(text), {}};
    atomOrder(p, p.at(p.block[slot]).first, ev.atoms, true);  // n1 / n2: as the engine's split copy
    auto& list = evaluated_[slot];
    list.push_back(std::move(ev));
    if (list.size() > 4) list.erase(list.begin());
    return true;
}

// A backend without punches (real Tidal, print): the same code around the
// slot's last statement, `d3 $ ply 4 $ (s "bd*4")`.
uint32_t BackendOutput::punch(uint32_t slots, const char* code, int32_t from) {
    uint32_t done = 0;
    const bool can = !backend_ || backend_->punch(slots, code, from, done);
    if (!can || !backend_) done = slots;
    if (mirror && done) mirror->move(done, from, code);
    if (can) return done;
    for (int s = 0; s < kSlots; s++) {
        const size_t at = sent_[s].find(" $ ");
        if (!(slots >> s & 1) || at == std::string::npos) continue;
        std::string x = sent_[s].substr(at + 3), c = code;
        const size_t q = c.find("silence");
        if (q != std::string::npos) x = c.replace(q, 7, "(" + x + ")");
        send("d" + std::to_string(s + 1) + " $ " + x);
    }
    return slots;
}

// Real Tidal and print: the statement again, or the one before it
uint32_t BackendOutput::requeue(uint32_t slots, Requeue how) {
    uint32_t done = slots;
    const bool can = how == Requeue::Done || !backend_ || backend_->requeue(slots, how == Requeue::Now, done);
    for (int s = 0; s < kSlots; s++) {
        if (!(done >> s & 1)) continue;
        std::string x = how == Requeue::Cancel ? before_[s] : sent_[s];
        before_[s].clear();
        if (how == Requeue::Cancel) {
            sent_[s] = x;
            if (evaluated_[s].size() > 1) evaluated_[s].pop_back();
        }
        const size_t at = x.find(" $ ");
        if (!can) send("d" + std::to_string(s + 1) + (at == std::string::npos ? " silence" : x.substr(at)));
    }
    return done;
}

void BackendOutput::silence(int slot) { turning_[slot].reset(), send("d" + std::to_string(slot + 1) + " silence"); }
void BackendOutput::hush() {
    for (auto& t : turning_) t.reset();
    send("hush");
}
void BackendOutput::mute(int slot, bool on) { send(std::string(on ? "mute " : "unmute ") + std::to_string(slot + 1)); }
void BackendOutput::unmuteAll() { send("unmuteAll"); }

void BackendOutput::setCps(const Program& p) {
    char buf[256];
    Renderer r(buf, sizeof buf);
    buf[0] = 0;
    r.expr(p, p.cpsExpr);
    send(std::string("setcps (") + buf + ")");
}

bool BackendOutput::save(const Program& p, Label& msg) {
    if (path.empty()) {
        msg = "no file path (use --save)";
        return false;
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        msg = ("can't write " + path).c_str();
        return false;
    }
    static char buf[65536];
    Renderer r(buf, sizeof buf);
    buf[0] = 0;
    r.file(p);
    out << buf;
    msg = ("saved " + path).c_str();
    return true;
}

bool BackendOutput::readFile(int id, const char*& text, int& len, Label& msg) {
    msg = "";
    auto it = files_.find(id);
    if (it == files_.end()) return false;
    text = it->second.c_str();
    len = (int)it->second.size();
    return true;
}

bool BackendOutput::writeFile(int id, const Program* p, const char* text, int len, Label& msg) {
    if (p) {
        static char buf[65536];
        Renderer r(buf, sizeof buf);
        buf[0] = 0;
        const int n = r.file(*p, id == kLetsFile ? Renderer::FilePart::Lets : Renderer::FilePart::Code);
        if (r.overflow()) {
            msg = "file too long";
            return false;
        }
        files_[id] = std::string(buf, n);
    } else {
        files_[id] = std::string(text, len);
    }
    return true;
}

// the slot's last statement: its steps are the reloaded block's now
void BackendOutput::relink(const Program& p, int slot) {
    if (slot < 0 || slot >= kSlots || evaluated_[slot].empty() || !p.block[slot]) return;
    evaluated_[slot].back().atoms.clear();
    atomOrder(p, p.at(p.block[slot]).first, evaluated_[slot].back().atoms, true);
}

int BackendOutput::editorSteps(int slot, uint32_t stmt, const uint16_t* atom, int n, uint16_t* out) const {
    int k = 0;
    for (auto it = evaluated_[slot].rbegin(); it != evaluated_[slot].rend(); ++it) {
        if (it->stmt != stmt) continue;
        for (int i = 0; i < n; i++)
            if (atom[i] < it->atoms.size()) out[k++] = it->atoms[atom[i]];
        break;
    }
    return k;
}

int BackendOutput::litSteps(Lit* out, int cap) {
    if (backend_) {
        std::vector<Highlight> hs;
        backend_->highlights(hs);
        for (const Highlight& h : hs) {
            if (h.slot < 0 || h.slot >= kSlots) continue;
            const auto& list = evaluated_[h.slot];
            for (auto it = list.rbegin(); it != list.rend(); ++it) {
                if (it->stmt != h.stmt) continue;
                for (int k = 0; k < h.n; k++)
                    if (h.atom[k] < it->atoms.size()) pending_.push_back(Lit{h.slot, it->atoms[h.atom[k]], h.on, h.off});
                for (int k = 0; k < h.nfn; k++) {
                    const size_t i = h.fn[k] & ~kFnOn;
                    if (i < it->atoms.size())
                        pending_.push_back(Lit{h.slot, it->atoms[i], h.on, h.off, (h.fn[k] & kFnOn) ? Lit::FnOn : Lit::FnOff});
                }
                break;
            }
        }
    }
    const int n = (int)pending_.size() < cap ? (int)pending_.size() : cap;
    for (int i = 0; i < n; i++) out[i] = pending_[i];
    pending_.erase(pending_.begin(), pending_.begin() + n);
    return n;
}

bool loadFile(Editor& ed, const std::string& path, std::string& err) {
    std::ifstream in(path);
    if (!in) {
        err = "can't open " + path;
        return false;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    Label e;
    if (!ed.loadText(text.c_str(), (int)text.size(), e)) {
        err = e.c_str();
        return false;
    }
    return true;
}

std::string litReport(Editor& ed) {
    std::string out;
    const Program& p = ed.prog();
    static Span spans[kMaxNodes];
    for (int s = 0; s < kSlots; s++) {
        const uint16_t b = ed.playingBlock(s);
        if (!b || !p.at(b).first) continue;
        std::vector<bool> on(kMaxNodes, false);
        bool any = false;
        for (const auto& l : ed.litSeen())
            if (l.slot == s && l.node < kMaxNodes) on[l.node] = any = true;
        if (!any) continue;
        memset(spans, 0, sizeof spans);
        char buf[8192];
        Renderer r(buf, sizeof buf, spans);
        buf[0] = 0;
        r.blockNode(p, b);
        std::string text = buf;
        std::vector<int> open(text.size() + 1, 0), close(text.size() + 1, 0);
        for (int n = 1; n < kMaxNodes; n++)
            if (on[n] && spans[n].end > spans[n].start && spans[n].end <= text.size()) {
                open[spans[n].start]++;
                close[spans[n].end]++;
            }
        std::string line;
        for (size_t i = 0; i <= text.size(); i++) {
            for (int k = 0; k < close[i]; k++) line += "]]";
            for (int k = 0; k < open[i]; k++) line += "[[";
            if (i < text.size()) line += text[i];
        }
        out += "lit: " + line + "\n";
    }
    ed.clearLitSeen();
    return out;
}

}  // namespace proto
