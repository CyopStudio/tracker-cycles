// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The mirror (tidal/editor/usb_mirror.h): the notes it is given are the notes
// that play, whatever is evaluated, moved or hushed in between; a slow or a
// late reader ends up with what the screen shows; no message is ever cut.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "check.h"
#include "controls.h"
#include "editor.h"
#include "engine.h"
#include "layout.h"
#include "parse.h"
#include "scheduler.h"
#include "usb_mirror.h"

using namespace tc;

#define EXPECT(cond, ...)                               \
    do {                                                \
        if (cond) {                                     \
            pass++;                                     \
        } else {                                        \
            fail++;                                     \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

namespace {

using Played = std::tuple<int, int64_t, int>;  // slot, sample, id

struct NumberMapper : Mapper {
    uint16_t id = 0;
    bool map(const Program&, int, const Event&, float, float, Entry& out) override {
        out.kind = EntryKind::Note;
        out.note = 60;
        out.modVal[0] = ++id;
        return true;
    }
};
struct Recorder : Voice {
    std::multiset<Played> on;
    uint16_t noteOn(int slot, const Entry& e, uint32_t) override {
        return on.insert({slot, (int64_t)e.block * kBlockSamples + e.offset, e.modVal[0]}), 0;
    }
    void noteOff(int, uint8_t, uint8_t, uint8_t, uint16_t) override {}
    void allOff() override {}
};

// The other end: whole messages, by type
struct Reader {
    std::vector<uint8_t> in;
    int bad = 0;
    std::multiset<Played> notes;
    std::map<int, std::string> line, block, sound;
    MirrorScreen screen{};
    int screens = 0, hellos = 0;
    void read(Mirror& m, int most) {
        uint8_t b[63];
        while (most > 0) {
            const int n = m.take(b, most < 63 ? most : 63);
            if (!n) break;
            in.insert(in.end(), b, b + n);
            most -= n;
        }
        size_t at = 0;
        while (in.size() - at >= 5) {
            const uint8_t* p = in.data() + at;
            const size_t len = p[2] | p[3] << 8;
            if (p[0] != kMirrorSync || len > 5000) {
                bad++;
                at++;
                continue;
            }
            if (in.size() - at < len + 5) break;
            uint8_t sum = 0;
            for (size_t i = 1; i < 4 + len; i++) sum = (uint8_t)(sum + p[i]);
            bad += sum != p[4 + len];
            message((MirrorMsg)p[1], p + 4, len);
            at += len + 5;
        }
        in.erase(in.begin(), in.begin() + (long)at);
    }
    void message(MirrorMsg t, const uint8_t* d, size_t n) {
        const std::string s((const char*)d, n);
        if (t == MirrorMsg::Hello) hellos++;
        if (t == MirrorMsg::Line) line[d[0]] = s;
        if (t == MirrorMsg::Block) block[d[0]] = std::string(s.c_str() + 1);
        if (t == MirrorMsg::Sound) sound[d[0]] = s.substr(2);
        if (t == MirrorMsg::Screen) memcpy(&screen, d, sizeof screen), screens++;
        if (t == MirrorMsg::Note) {
            Entry e;
            memcpy(&e, d + 1, sizeof e);
            notes.insert({d[0], (int64_t)e.block * kBlockSamples + e.offset, e.modVal[0]});
        }
        if (t == MirrorMsg::Cut) {
            uint32_t block;
            memcpy(&block, d + 2, 4);
            const int64_t from = (int64_t)block * kBlockSamples + d[1];
            for (auto i = notes.begin(); i != notes.end();)
                if (std::get<0>(*i) == d[0] && std::get<1>(*i) >= from) i = notes.erase(i);
                else ++i;
        }
    }
};

Program gFeedEdit, gFeedLive, gFeedMove;
Event gFeedBuf[1024];
Entry gFeedStorage[Scheduler::kStorageEntries];
Scheduler gFeed;

bool parsed(Program& p, const char* text) {
    Error e;
    p.clear();
    return parseFile(p, text, (int)strlen(text), e) && checkProgram(p, e);
}

void testNotes(int& pass, int& fail) {
    static const char* kCode[] = {"d1 $ s \"bd*4 [sn hh]*2\"\n", "d2 $ every 2 (fast 2) $ s \"hh*8\"\n", "d3 $ s \"~ cp\"\n",
                                  "d9 $ n \"0 .. 15\"\n",         "d1 $ s \"bd(5,8)\"\n",                   "d2 $ silence\n"};
    static uint8_t buf[8192], scratch[Mirror::kScratch];
    for (int seed = 1; seed <= 12; seed++) {
        srand((unsigned)seed);
        NumberMapper map;
        Recorder rec;
        Reader r;
        Mirror m;
        gFeedLive.clear();
        gFeed.init(&gFeedLive, gFeedBuf, 1024, &map, gFeedStorage);
        m.init(buf, sizeof buf, scratch);
        m.start(0, 44117.647f);
        gFeed.feedFrom();
        const int blocks = 344 * 12;
        int cuts = 0;
        for (int b = 0; b < blocks; b++) {
            gFeed.tick(rec);
            if (rand() % 4 == 0) gFeed.update();
            if (rand() % 60 == 0) {
                Error e;
                const int what = rand() % 10;
                if (what < 6) {
                    const char* c = kCode[rand() % 6];
                    if (parsed(gFeedEdit, c))
                        for (int s = 0; s < kSlots; s++)
                            if (gFeedEdit.block[s]) gFeed.evaluate(gFeedEdit, s, e);
                } else if (what < 9) {
                    const bool off = rand() % 3 == 0;
                    if (parsed(gFeedMove, "d1 $ ply 2 $ silence\n"))
                        for (int s = 0; s < 3; s++)
                            cuts += gFeed.punch(s, gFeedMove, off ? 0 : gFeedMove.at(gFeedMove.block[0]).first, 1764);
                    gFeed.update();
                } else {
                    gFeed.hush();
                }
            }
            if (rand() % 3 == 0) m.feed(gFeed);
            if (rand() % 3 == 0) r.read(m, 2000);
        }
        m.feed(gFeed);
        r.read(m, 1 << 20);
        // what is still to come hasn't played yet
        const int64_t now = (int64_t)gFeed.block() * kBlockSamples;
        std::multiset<Played> told;
        for (const auto& n : r.notes)
            if (std::get<1>(n) < now) told.insert(n);
        EXPECT(rec.on.size() > 20 && cuts > 0, "seed %d: a poor test: %zu notes, %d moves", seed, rec.on.size(), cuts);
        EXPECT(told == rec.on, "seed %d: %zu notes played, %zu told", seed, rec.on.size(), told.size());
        EXPECT(r.bad == 0, "seed %d: %d bad bytes", seed, r.bad);
    }
}

struct Quiet : EditorOutput {
    bool evaluate(const Program&, int, Label&) override { return true; }
    void silence(int) override {}
    void hush() override {}
    void mute(int, bool) override {}
    void unmuteAll() override {}
    void setCps(const Program&) override {}
    bool save(const Program&, Label&) override { return true; }
};

std::string shownLine(const CodeLine& l) {
    std::string t;
    for (int i = 0; i < l.n; i++) t += l.cell[i].ch;
    return t;
}

void testScreen(int& pass, int& fail) {
    static Program prog;
    static Checkpoint cp;
    static uint8_t undo[64 * 1024], buf[8192], scratch[Mirror::kScratch];
    static Quiet out;
    static CodeScreen scr;
    static LayoutScratch lay;
    const char* text = "setcps 0.5\n\nd1 $ every 2 (fast 2) $ s \"bd*2 sn\" # gain 0.8\n\n-- hats\nd2 $ s \"hh*8\"\n\nd9 $ n \"0 3 7\"\n";
    Editor ed(prog, cp, undo, (int)sizeof undo);
    ed.setOutput(&out);
    Label err;
    EXPECT(ed.loadText(text, (int)strlen(text), err), "load: %s", err.c_str());
    ed.setCursorMode(true);
    const CodeGeometry g{60, 18, 8, 398};
    auto name = [](int i, uint8_t& volume) -> const char* {
        volume = 50;
        return i == 0 ? "bd.wav" : "";
    };
    Mirror m;
    m.init(buf, sizeof buf, scratch);
    m.start(0, 44117.647f);
    Reader r;
    srand(5);
    const Control keys[] = {Control::Right, Control::Down, Control::Left, Control::Up, Control::Delete, Control::JogUp, Control::Screen7, Control::Fx1, Control::Right, Control::Right};
    auto layout = [&] {
        layoutCode(ed, 0, g, scr, lay);
        m.screenChanged();
    };
    auto same = [&](const char* when) {
        EXPECT(r.screen.lines == scr.n, "%s: %d lines, shown %d", when, r.screen.lines, scr.n);
        for (int i = 0; i < scr.n; i++) {
            const std::string& l = r.line[i];
            const std::string t = l.size() >= 8 ? l.substr(8, (uint8_t)l[6]) : "";
            int cells = 0;
            for (size_t k = 8 + t.size(); k + 4 <= l.size(); k += 4) {
                uint16_t look;
                memcpy(&look, l.data() + k + 2, 2);
                for (int c = 0; c < (uint8_t)l[k]; c++, cells++)
                    if (cells < scr.line[i].n && (look & 0xFFF) != scr.line[i].cell[cells].flags) cells = 1000;
            }
            EXPECT(t == shownLine(scr.line[i]) && cells == scr.line[i].n, "%s: line %d is '%s' (%d), shown '%s' (%d)", when, i, t.c_str(), cells,
                   shownLine(scr.line[i]).c_str(), scr.line[i].n);
        }
    };
    for (int k = 0; k < 400; k++) {
        press(ed, keys[rand() % 10], rand() % 8 == 0);
        if (ed.menuOpen() && rand() % 2) press(ed, Control::Screen7, false);
        layout();
        for (int s = rand() % 12; s > 0; s--) m.step(ed, scr, g, name);
        r.read(m, rand() % 200);  // much slower than the changes
    }
    m.recheck();
    for (int k = 0; k < 400; k++) {
        while (m.step(ed, scr, g, name)) {}
        r.read(m, 300);
    }
    EXPECT(r.bad == 0, "%d bad bytes", r.bad);
    same("after a slow reader");
    EXPECT(r.sound[0] == "bd.wav" && r.sound.size() == 48, "instruments: '%s', %zu", r.sound[0].c_str(), r.sound.size());
    char code[kLayoutText + 1];
    for (int s = 0; s < kSlots; s++) {
        code[0] = 0;
        if (const uint16_t b = ed.prog().block[s]) {
            Renderer x(code, sizeof code);
            x.setBreaks(true);
            x.blockNode(ed.prog(), b);
            code[x.length()] = 0;
        }
        EXPECT(r.block[s] == code, "block %d: '%s' is '%s'", s, code, r.block[s].c_str());
    }
    // nothing new: nothing sent
    layout();
    m.recheck();
    while (m.step(ed, scr, g, name)) {}
    EXPECT(m.waiting() == 0, "%d bytes for nothing new", m.waiting());
    // a new listener gets it all again
    m.start(0, 44117.647f);
    Reader again;
    for (int k = 0; k < 50; k++) {
        while (m.step(ed, scr, g, name)) {}
        again.read(m, 1 << 20);
    }
    r = again;
    same("a new listener");
    // nobody reads: notes and the clock still find room the screen left them
    m.start(0, 44117.647f);
    for (int k = 0; k < 2000; k++) {
        press(ed, keys[rand() % 4], false);
        layout();
        while (m.step(ed, scr, g, name)) {}
    }
    const int full = m.waiting();
    EXPECT(full <= (int)sizeof buf - Mirror::kSpare, "%d bytes of screen", full);
    m.note(0, Entry{});
    EXPECT(m.waiting() > full, "no room for a note");
}

}  // namespace

void testMirror(int& pass, int& fail) {
    testNotes(pass, fail);
    testScreen(pass, fail);
}
