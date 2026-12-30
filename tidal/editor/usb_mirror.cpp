// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See usb_mirror.h.
#include "usb_mirror.h"

#include <string.h>

#include "cold.h"

TC_COLD_BEGIN
namespace tc {

void Mirror::init(uint8_t* buf, int cap, uint8_t* scratch) {
    buf_ = buf;
    cap_ = (uint32_t)cap;
    tmp_ = scratch;
    in_ = out_ = 0;
}

void Mirror::start(uint8_t device, float sampleRate) {
    out_ = in_;
    memset(sent_, 0, sizeof sent_);
    quick_ = 0;
    slow_ = kBlocks;
    uint8_t h[6] = {kMirrorVersion, device};
    memcpy(h + 2, &sampleRate, 4);
    put(MirrorMsg::Hello, h, sizeof h);
}

void Mirror::moves(const Editor& ed) {
    for (int s = 0; s < kSlots; s++) {
        const Text code = ed.perfCodeOf(s, false);
        if (!code.empty()) move(1u << s, -1, code.c_str());
    }
}

bool Mirror::put(MirrorMsg type, const void* data, int n, int spare) {
    if (cap_ - (in_ - out_) < (uint32_t)(n + kMirrorHead + kMirrorTail + spare)) return false;
    uint8_t sum = 0;
    auto add = [&](uint8_t b) {
        buf_[in_++ & (cap_ - 1)] = b;
        sum = (uint8_t)(sum + b);
    };
    add(kMirrorSync);
    sum = 0;
    add((uint8_t)type);
    add((uint8_t)n);
    add((uint8_t)(n >> 8));
    for (const uint8_t* p = static_cast<const uint8_t*>(data); n > 0; n--) add(*p++);
    add(sum);
    return true;
}

int Mirror::take(uint8_t* out, int max) {
    int n = 0;
    while (n < max && out_ != in_) out[n++] = buf_[out_++ & (cap_ - 1)];
    return n;
}

void Mirror::feed(Scheduler& s, const uint16_t* toEd) {
    for (int i = 0; i < kSlots; i++) {
        int64_t from;
        if (s.takeCut(i, from)) cut(i, from);
        while (const Entry* e = s.takeQueued(i)) {
            uint16_t steps[kLitSrc];
            int n = 0;
            if (const uint16_t* live = toEd ? s.takenLit(i) : nullptr)
                for (; n < kLitSrc && live[n]; n++) steps[n] = live[n] < kMaxNodes ? toEd[live[n]] : 0;
            note(i, *e, steps, n);
        }
    }
}

void Mirror::note(int slot, const Entry& e, const uint16_t* steps, int n) {
    uint8_t m[1 + sizeof e + 2 * kLitSrc];
    m[0] = (uint8_t)slot;
    memcpy(m + 1, &e, sizeof e);
    if (n) memcpy(m + 1 + sizeof e, steps, 2 * (size_t)n);
    put(MirrorMsg::Note, m, 1 + (int)sizeof e + 2 * n);
}

void Mirror::cut(int slot, int64_t from) {
    const uint32_t block = (uint32_t)(from / kBlockSamples);
    uint8_t m[6] = {(uint8_t)slot, (uint8_t)(from % kBlockSamples)};
    memcpy(m + 2, &block, 4);
    put(MirrorMsg::Cut, m, sizeof m);
}

void Mirror::eval(int slot, bool ok) {
    const uint8_t m[2] = {(uint8_t)slot, ok};
    put(MirrorMsg::Eval, m, sizeof m);
    recheck();  // another of its blocks may play now
}

void Mirror::move(uint32_t slots, int32_t from, const char* code) {
    if (!cap_) return;
    memcpy(tmp_, &slots, 2);
    memcpy(tmp_ + 2, &from, 4);
    int n = (int)strlen(code);
    if (n > kLayoutText) n = kLayoutText;
    memcpy(tmp_ + 6, code, (size_t)n);
    put(MirrorMsg::Move, tmp_, 6 + n);
}

void Mirror::key(uint8_t control, bool shift, int n) {
    const uint8_t m[3] = {control, shift, (uint8_t)n};
    put(MirrorMsg::Key, m, sizeof m);
}

void Mirror::sound(int slot, uint8_t volume, const char* name) {
    char m[34] = {(char)slot, (char)volume};
    strncpy(m + 2, name, sizeof m - 3);
    put(MirrorMsg::Sound, m, 2 + (int)strlen(m + 2));
}

int Mirror::line(const CodeLine& l, int index) {
    uint8_t* m = tmp_;
    m[0] = (uint8_t)index;
    m[1] = (uint8_t)l.kind;
    m[2] = (uint8_t)l.bar;
    m[3] = l.dim;
    memcpy(m + 4, &l.y, 2);
    m[6] = l.n;
    uint8_t* run = m + 8 + l.n;
    const bool columns = l.kind == LineKind::Code || l.kind == LineKind::Cps;  // (else not set)
    int runs = 0;
    for (int i = 0, end = -1; i < l.n; i++) {
        const CodeCell& c = l.cell[i];
        const int col = columns ? l.col[i] : i;
        const uint16_t look = (uint16_t)(c.flags | (unsigned)c.style << 12);
        m[8 + i] = (uint8_t)c.ch;
        if (runs && col == end && !memcmp(run - 2, &look, 2)) {
            run[-4]++;
        } else {
            run[0] = 1;
            run[1] = (uint8_t)col;
            memcpy(run + 2, &look, 2);
            run += 4;
            runs++;
        }
        end = col + 1;
    }
    m[7] = (uint8_t)runs;
    return (int)(run - m);
}

int Mirror::menu(const Editor& ed) {
    int from;
    if (!ed.menuOpen() && !ed.typeOffers(from)) return 0;
    const MenuList& items = ed.menu();
    constexpr int kShown = 13;  // as the Tracker's own menu
    int first = ed.menuSel() - kShown / 2;
    if (first > items.size() - kShown) first = items.size() - kShown;
    if (first < 0) first = 0;
    const uint16_t head[3] = {(uint16_t)ed.menuSel(), (uint16_t)items.size(), (uint16_t)first};
    memcpy(tmp_, head, sizeof head);
    int n = sizeof head;
    auto text = [&](const Label& t) {
        memcpy(tmp_ + n, t.c_str(), (size_t)t.size() + 1);
        n += t.size() + 1;
    };
    text(ed.menuOpen() ? ed.menuTitle() : Label());
    for (int i = first; i < items.size() && i < first + kShown; i++) text(items[i].label);
    return n;
}

bool Mirror::step(const Editor& ed, const CodeScreen& scr, const CodeGeometry& g, const char* (*name)(int slot, uint8_t& volume)) {
    if (ed.changes() != code_) code_ = ed.changes(), slow_ = kBlocks;
    const bool quick = quick_ < kBlocks;
    uint8_t& at = quick ? quick_ : slow_;
    if (at >= kPieces) return false;
    int n = 0;
    auto text = [&](const char* t) {
        const int k = (int)strlen(t);
        memcpy(tmp_ + n, t, (size_t)k);
        n += k;
    };
    MirrorMsg type;
    if (at == kState) {
        type = MirrorMsg::State;
        MirrorState s{};
        for (int i = 0; i < kSlots; i++) {
            const uint16_t bit = (uint16_t)(1u << i);
            if (ed.playingBlock(i) || ed.playsElsewhere(i)) s.playing |= bit;
            if (ed.muted(i)) s.muted |= bit;
            if (ed.slotState(i) == SlotState::Error) s.error |= bit;
        }
        s.slot = (uint8_t)ed.slot();
        s.mode = (uint8_t)(ed.cursorMode() | ed.performOpen() << 1 | ed.launchOpen() << 2 | ed.timeOpen() << 3 |
                           ed.textTyping() << 4 | ed.letsPage() << 5);
        memcpy(tmp_, &s, n = sizeof s);
    } else if (at == kPage) {
        type = MirrorMsg::Page;
        tmp_[n++] = (uint8_t)ed.page();
        tmp_[n++] = (uint8_t)ed.pageCount();
        text(ed.pageName(ed.page()));
    } else if (at == kInfo) {
        type = MirrorMsg::Info;
        tmp_[n++] = ed.messageIsError();
        text(ed.message().c_str());
    } else if (at == kMenu) {
        type = MirrorMsg::Menu;
        n = menu(ed);
    } else if (at < kScreen) {
        if (at - kLines >= scr.n) return at = kScreen, true;
        type = MirrorMsg::Line;
        n = line(scr.line[at - kLines], at - kLines);
    } else if (at == kScreen) {
        type = MirrorMsg::Screen;
        const bool flash = scr.flash.on;
        const MirrorScreen s{scr.scroll, scr.contentH, flash ? scr.flash.y : (int16_t)0, flash ? scr.flash.h : (int16_t)0, (int16_t)g.lineH, (int16_t)g.areaH,
                             (uint8_t)scr.n, (uint8_t)g.cols,
                             (uint8_t)(scr.tokenMode | flash << 1 | (flash && scr.flash.ok) << 2), 0};
        memcpy(tmp_, &s, n = sizeof s);
    } else if (at < kSounds) {
        type = MirrorMsg::Block;
        const int slot = at - kBlocks;
        tmp_[n++] = (uint8_t)slot;
        const uint16_t live = ed.playingBlock(slot);
        if (const uint16_t b = live ? live : ed.prog().block[slot]) {
            Renderer r(reinterpret_cast<char*>(tmp_) + 1, kLayoutText);
            r.setBreaks(true);
            n += r.blockNode(ed.prog(), b);
            tmp_[n++] = 0;
            uint16_t steps[256];
            const int k = 2 * atomOrder(ed.prog(), ed.prog().at(b).first, steps, 256);
            if (n + k <= kScratch) memcpy(tmp_ + n, steps, (size_t)k), n += k;
        }
    } else {
        type = MirrorMsg::Sound;
        tmp_[n++] = (uint8_t)(at - kSounds);
        const char* t = name(at - kSounds, tmp_[n++]);
        text(t);
    }
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) h = (h ^ tmp_[i]) * 16777619u;
    h |= 1;
    if (h != sent_[at] || (at == kScreen && lines_)) {
        if (!put(type, tmp_, n, kSpare)) return false;  // no room: the same piece next time
        sent_[at] = h;
        lines_ = type == MirrorMsg::Line || (lines_ && type != MirrorMsg::Screen);
    }
    at++;
    return true;
}

}  // namespace tc
TC_COLD_END
