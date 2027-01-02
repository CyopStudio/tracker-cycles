// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// A MIDI cable takes 320 us a byte: when do the notes of blocks with device
// parameters reach the other end (core/param_ccs.h)? The scheduler plays
// into a made-up cable, the real mapper and identities in front of it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "../core/check.h"
#include "../core/engine.h"
#include "../core/library.h"
#include "../core/mapping.h"
#include "../core/midi_ident.h"
#include "../core/param_ccs.h"
#include "../core/parse.h"
#include "../core/scheduler.h"

using namespace tc;

namespace {
int gPass = 0, gFail = 0;
#define CEXPECT(c, ...)                                 \
    do {                                                \
        if (c) gPass++;                                 \
        else {                                          \
            gFail++;                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

struct Cable : Voice {
    struct Msg {
        char kind;  // 'n'ote on, 'o'ff, 'c'c, 'p'rogram
        uint8_t chan, a, b;
    };
    bool early = true;  // false: every CC with its note, as up to 1.2.0
    uint8_t mem[ParamCcs::kBytes];
    ParamCcs ccs;
    double now = 0, free = 0;  // ms
    std::vector<double> late;  // per note-on: from its block to its last byte
    std::vector<Msg> log;
    uint8_t device[16][128] = {};  // the values at the other end
    int wrong = 0;                 // note-ons that met another value there
    Cable() { ccs.init(mem); }
    void put(Msg m, int bytes) {
        free = std::max(free, now) + bytes * 0.32;
        log.push_back(m);
        if (m.kind == 'c') device[m.chan][m.a] = m.b;
    }
    void cc(uint8_t ch, uint16_t v) { put({'c', ch, (uint8_t)(v >> 8), (uint8_t)(v & 0x7F)}, 3); }
    void ahead(int, const Entry& e) override {
        if (early) ccs.ahead(e, [this](uint8_t ch, uint16_t v) { cc(ch, v); });
    }
    uint16_t noteOn(int, const Entry& e, uint32_t) override {
        for (int i = 0; i < e.nmods; i++)
            if (e.modId[i] == (uint8_t)TMod::Program) ccs.forget(e.chan), put({'p', e.chan, (uint8_t)e.modVal[i], 0}, 2);
        if (!early) ccs.forget();
        ccs.now(e, [this](uint8_t ch, uint16_t v) { cc(ch, v); });
        if (e.kind == EntryKind::Control) return 0;
        for (int i = 0; i < e.nmods; i++)
            if (e.modId[i] == (uint8_t)TMod::ParamCc) wrong += device[e.chan][e.modVal[i] >> 8] != (e.modVal[i] & 0x7F);
        put({'n', e.chan, e.note, e.vel}, 3);
        late.push_back(free - now);
        return 0;
    }
    void noteOff(int, uint8_t ch, uint8_t note, uint8_t, uint16_t) override { put({'o', ch, note, 0}, 3); }
    void allOff() override { ccs.forget(); }
    int count(char kind) const {
        return (int)std::count_if(log.begin(), log.end(), [kind](const Msg& m) { return m.kind == kind; });
    }
    double worst() const { return late.empty() ? 0 : *std::max_element(late.begin(), late.end()); }
    double mean() const {
        double s = 0;
        for (double l : late) s += l;
        return late.empty() ? 0 : s / (double)late.size();
    }
};

struct NoHost : TrackerHost {
    int instrumentCount() const override { return 0; }
    InstrumentInfo instrument(int) const override { return InstrumentInfo{}; }
    uint8_t volumeStep(int, float) const override { return 0; }
} gHost;

Program gEdit, gLive;
Event gBuf[1024];
Entry gStorage[Scheduler::kStorageEntries];
Scheduler gS;
TrackerMapper gMap;
IdentitySet gIds;

bool rig(const char* path) {
    std::string s;
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    char b[4096];
    for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) s.append(b, n);
    fclose(f);
    IdentError err;
    return gIds.load(s.data(), (int)s.size(), err);
}

std::unique_ptr<Cable> play(const char* code, bool early, int seconds, void (*hook)(Cable&, uint32_t) = nullptr) {
    auto c = std::make_unique<Cable>();
    c->early = early;
    Error pe, ce;
    gEdit.clear();
    gLive.clear();
    const bool ok = parseFile(gEdit, code, (int)strlen(code), pe) && checkProgram(gEdit, ce);
    CEXPECT(ok, "parse: %s%s", pe.msg, ce.msg);
    if (!ok) return c;
    gS.init(&gLive, gBuf, 1024, &gMap, gStorage);
    gS.setCps(Q{2, 3});  // Am-En: 160 BPM
    for (int i = 0; i < kSlots; i++)
        if (gEdit.block[i]) CEXPECT(gS.evaluate(gEdit, i, pe), "evaluate %d: %s", i + 1, pe.msg);
    const uint32_t end = (uint32_t)(seconds * 44117.647 / kBlockSamples);
    while (gS.block() < end) {
        gS.update();
        c->now = gS.block() * kBlockSamples / 44.117647;
        if (hook) hook(*c, gS.block());
        gS.tick(*c);
    }
    return c;
}

// Am-En's two MIDI blocks
const char* kAmEn =
    "m4 $ n \"{0 0 5 ~ 0 12 7 0 ~ 0 7}%16\" |+ n (-24)\n"
    "    # s \"cp303\"\n"
    "    # wave 1 # legato 0.3\n"
    "    # cutoff (slow 16 $ range 36 91 saw)\n"
    "    # res (slow 3.9 $ range 0.1 0.9 sine)\n"
    "    # env (slow 5 $ range 0.1 0.9 sine)\n"
    "    # dec (slow 2.2 $ range 0.1 0.9 sine)\n"
    "    # delay 76 # room 25 # drive 1.5 # gain 0.8\n"
    "\n"
    "m7 $ slow 8 $ note (\"[7, 11, 12, 16]!4\" +| \"<0 -12 0 [12 7]> 3 <5 [5 3]> <-3 9 -3 -7>\")\n"
    "    # s \"cx7\" # gain 0.6 # room 38 # delay 38\n";

}  // namespace

void testParamCcs(int& pass, int& fail) {
    gPass = gFail = 0;
    gIds.clear();
    CEXPECT(rig("../apps/convert/midi/cp303.txt") && rig("../apps/convert/midi/cx7.txt"), "the rig loads");
    for (const char* p : {"wave", "cutoff", "res", "env", "dec", "delay", "room", "drive", "level"}) libAddDeviceParam(p);
    gMap.init(&gHost, 44117.647f);
    gMap.setIdentities(&gIds);

    {
        auto was = play(kAmEn, false, 48), is = play(kAmEn, true, 48);
        if (getenv("TC_SHOW_MIDI"))
            for (const Cable* c : {was.get(), is.get()})
                printf("Am-En MIDI: %zu notes, %.1f ms on average, %.1f at worst, %d CCs\n", c->late.size(), c->mean(),
                       c->worst(), c->count('c'));
        CEXPECT(was->late.size() == is->late.size() && is->late.size() > 300, "the same notes: %zu, %zu",
                was->late.size(), is->late.size());
        CEXPECT(was->mean() > 8, "the cable is slow: %.1f ms", was->mean());
        CEXPECT(is->mean() < 2.5, "notes go out on time: %.1f ms", is->mean());
        // all at once: the chord's four note-offs, its four notes and m4's
        CEXPECT(is->worst() < 10, "at worst: %.1f ms", is->worst());
        CEXPECT(!was->wrong && !is->wrong, "every note has its values: %d, %d", was->wrong, is->wrong);
    }
    {  // a knob turned on the device comes back to the code's value
        auto c = play("m4 $ n \"0*8\" # s \"cp303\" # cutoff 40 # res 0.5 # wave 1\n", true, 6, [](Cable& c, uint32_t b) {
            if (b == 1000) c.device[7][74] = 99;
        });
        CEXPECT(c->device[7][74] == 40, "the knob is at %d", c->device[7][74]);
        CEXPECT(c->count('c') <= c->count('n') + 4, "one CC a note when nothing changes: %d for %d", c->count('c'),
                c->count('n'));
    }
    {  // a program change first, then every parameter again
        auto c = play("m4 $ n \"0*4\" # s \"cp303\" # progNum 3 # cutoff 40\n", true, 4);
        bool ok = c->count('n') > 4;
        for (size_t i = 0; i < c->log.size(); i++)
            if (c->log[i].kind == 'n') ok = ok && i >= 2 && c->log[i - 1].kind == 'c' && c->log[i - 2].kind == 'p';
        std::string seen;
        for (size_t i = 0; i < c->log.size() && i < 12; i++) seen += c->log[i].kind;
        CEXPECT(ok, "program, CC, note: %s", seen.c_str());
    }
    {  // a muted track sends nothing
        auto c = play("m4 $ n \"0*4\" # s \"cp303\" # cutoff (slow 2 $ range 10 90 saw)\n", true, 4, [](Cable& c, uint32_t b) {
            if (b == 900) gS.setMuted(11, true);
            if (b == 910) c.log.clear();
        });
        CEXPECT(c->count('c') == 0 && c->count('n') == 0, "muted: %d CCs", c->count('c'));
    }
    gMap.setIdentities(nullptr);
    libClearDeviceParams();
    pass += gPass;
    fail += gFail;
    printf("param ccs: %s\n", gFail ? "FAILED" : "ok");
}
