// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Encoders in code (docs/tidal_encoders.md): what a position means in each
// function, the knob, the file's line, a turn while patterns play, and the
// control messages a turn sends at once on a MIDI block.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "check.h"
#include "editor.h"
#include "encoders.h"
#include "engine.h"
#include "library.h"
#include "mapping.h"
#include "midi_ident.h"
#include "parse.h"
#include "render.h"
#include "scheduler.h"
#include "typing.h"

using namespace tc;

#define EXPECT(cond, ...)                          \
    do {                                           \
        if (cond) {                                \
            pass++;                                \
        } else {                                   \
            fail++;                                \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                   \
            printf("\n");                          \
        }                                          \
    } while (0)

namespace {

Program gEdit, gLive;
Event gEv[512];
Entry gStorage[Scheduler::kStorageEntries];
Scheduler gS;
TrackerMapper gMap;
constexpr float kFs = 750000.0f / 17.0f;

struct Host : TrackerHost {
    int instrumentCount() const override { return 1; }
    InstrumentInfo instrument(int) const override { return InstrumentInfo{true, InstrKind::OneShot, 0, "bd.wav"}; }
    uint8_t volumeStep(int, float) const override { return 50; }
} gHost;

struct Played {
    int slot;
    uint32_t block;
    Entry e;
    uint32_t at;
};
struct Voices : Voice {
    std::vector<Played> on;
    uint16_t noteOn(int slot, const Entry& e, uint32_t) override { return on.push_back(Played{slot, e.block, e, gS.block()}), 0; }
    void noteOff(int, uint8_t, uint8_t, uint8_t, uint16_t) override {}
    void allOff() override {}
} gV;

void knobs() {
    memset(gEncoders, 0, sizeof gEncoders);
}
bool parse(const std::string& code) {
    Error e, ce;
    return parseFile(gEdit, code.c_str(), (int)code.size(), e) && checkProgram(gEdit, ce);
}
void start() {
    gMap.init(&gHost, kFs);
    gS.init(&gLive, gEv, 512, &gMap, gStorage);
    gLive.clear();
    gS.setCps(Q{1, 2});
    gV.on.clear();
}
bool play(int slot, const std::string& code) {
    Error e;
    return parse(code) && gS.evaluate(gEdit, slot, e);
}
void run(int blocks) {
    for (int i = 0; i < blocks; i++) gS.update(), gS.tick(gV);
}
// the value of a control / pattern in cycle 0, as the live copy gives it
float valueOf(const std::string& code, int slot = 0) {
    start();
    Error e;
    if (!play(slot, code)) return -9999;
    uint16_t now, next;
    gS.playingRoots(slot, now, next);
    const int n = queryPattern(gLive, next, Arc{Q{0, 1}, Q{1, 1}}, gEv, 512, e);
    if (n < 1) return -9998;
    return gEv[0].isMap ? gEv[0].ctl[gEv[0].nctl - 1].f : num(gEv[0].v);
}
int countOf(const std::string& code) {
    start();
    Error e;
    if (!play(0, code)) return -1;
    uint16_t now, next;
    gS.playingRoots(0, now, next);
    return queryPattern(gLive, next, Arc{Q{0, 1}, Q{1, 1}}, gEv, 512, e);
}
bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }
bool near(float a, float b) { return fabsf(a - b) < 0.001f; }

void testScales(int& pass, int& fail) {
    knobs();
    struct { const char* code; float start, lo, hi; } kCases[] = {
        {"d1 $ s \"bd\" # gain E1\n", 1, 0, 1.5f},
        {"d1 $ s \"bd\" # pan (E1)\n", 0.5f, 0, 1},
        {"d1 $ s \"bd\" # room E1\n", 0, 0, 1},
        {"d1 $ s \"bd\" # cutoff E1\n", 17222, 20, 17222},
        {"d1 $ s \"bd\" # hpf E1\n", 20, 20, 17222},
        {"d1 $ s \"bd\" # note E1\n", 0, -12, 12},
        {"d1 $ s \"bd\" # n E1\n", 0, 0, 15},
        {"d1 $ s \"bd\" # n (range 0 7 E1)\n", 4, 0, 7},
        {"d1 $ s \"bd\" # speed (E1 * 4)\n", 2, 0, 4},
        {"d1 $ s \"bd\" # cutoff (range 200 4000 E1)\n", 2100, 200, 4000},
        {"let k = E1\n\nd1 $ s \"bd\" # cutoff k\n", 17222, 20, 17222},
    };
    for (const auto& c : kCases) {
        knobs();
        const float a = valueOf(c.code);
        gEncoders[0].turned = true, gEncoders[0].pos = 0;
        const float lo = valueOf(c.code);
        gEncoders[0].pos = 1;
        const float hi = valueOf(c.code);
        EXPECT(near(a, c.start) && near(lo, c.lo) && near(hi, c.hi), "%s: %g, %g .. %g", c.code, a, lo, hi);
    }
    knobs();
    EXPECT(near(valueOf("m1 $ n 0 # ccv E1 # ccn 74\n", 8), 74), "ccn last");
    const char* ply = "d1 $ ply E1 $ s \"bd\"\n";
    EXPECT(countOf(ply) == 1, "ply starts at 1: %d", countOf(ply));
    gEncoders[0].turned = true, gEncoders[0].pos = 3.0f / 7;
    EXPECT(countOf(ply) == 4, "ply at 3/7 is 4: %d", countOf(ply));
    gEncoders[0].pos = 0.45f;  // 1 + 7 * 0.45 = 4.15
    EXPECT(countOf("d1 $ ply (range 1 8 E1) $ s \"bd\"\n") == 4, "rounded inside range");
    EXPECT(countOf("d1 $ ply (1 + E1 * 7) $ s \"bd\"\n") == 4, "rounded in a sum");
    gEncoders[0].pos = 1;
    EXPECT(countOf("d1 $ fast E1 $ s \"bd\"\n") == 4, "fast: up to 4");
    EXPECT(countOf("d1 $ euclid E1 8 $ s \"bd\"\n") == 8, "euclid: up to 8");
    EXPECT(countOf("d1 $ s \"bd*E1\"\n") == -1, "not inside quotes");
    // without an encoder nothing is rounded
    knobs();
    EXPECT(!encodersIn(gEdit, gEdit.block[0]), "no encoder");
    EXPECT(parse("d1 $ ply E3 $ s \"bd\" # gain E8\n") && encodersIn(gEdit, gEdit.at(gEdit.block[0]).first) == 0x84, "which ones");
}

void testKnob(int& pass, int& fail) {
    knobs();
    parse("d1 $ ply E1 $ s \"bd\" # cutoff E2 # room E3\n");
    const uint16_t root = gEdit.at(gEdit.block[0]).first;
    const EncoderUse a = findEncoder(gEdit, root, 0, false), b = findEncoder(gEdit, root, 1, false),
                     c = findEncoder(gEdit, root, 2, false);
    EXPECT(a.node && a.steps == 7 && a.whole && !strcmp(a.owner, "ply"), "ply's use: %d %s", a.steps, a.owner);
    EXPECT(b.steps == 117 && !b.whole && !findEncoder(gEdit, root, 4, false).node, "cutoff's use: %d", b.steps);
    encoderTurn(0, a, 1, false, 1000);
    EXPECT(near(num(encoderValue(0, a.scale)), 2), "one click of ply: %g", num(encoderValue(0, a.scale)));
    encoderTurn(0, a, 3, false, 1010);
    EXPECT(near(num(encoderValue(0, a.scale)), 5), "three more, never in bigger steps: %g", num(encoderValue(0, a.scale)));
    encoderTurn(0, a, -99, false, 1020);
    EXPECT(near(num(encoderValue(0, a.scale)), 1), "stops at the end");
    EXPECT(!encoderTurn(0, a, -1, false, 2020), "no change there");
    encoderTurn(1, b, -12, true, 1000);
    encoderTurn(1, b, -12, false, 5000);  // (slow: 333 ms a click)
    EXPECT(fabsf(num(encoderValue(1, b.scale)) - 7501) < 15, "cutoff: 12 fine and 12 whole semitones down: %g", num(encoderValue(1, b.scale)));
    const float before = encoderPos(1, b.scale);
    encoderTurn(1, b, -2, false, 5040);
    EXPECT(near((before - encoderPos(1, b.scale)) * 117, 8), "fast: 4 semitones a click: %g", (before - encoderPos(1, b.scale)) * 117);
    encoderTurn(2, c, 3, false, 1000);
    EXPECT(near(num(encoderValue(2, c.scale)), 0.15f), "room 0.15");
    encoderTurn(2, c, -2, true, 1000);
    EXPECT(near(num(encoderValue(2, c.scale)), 0.13f), "room 0.13: %g", num(encoderValue(2, c.scale)));
    encoderPush(2);
    EXPECT(near(num(encoderValue(2, c.scale)), 0), "pushed: the start value");
    encoderPush(2);
    EXPECT(near(num(encoderValue(2, c.scale)), 0.13f), "and back");
    encoderLearn(1, b, 20), encoderLearn(0, a, 8);
    EXPECT(near(gEncoders[1].start, 0) && near(gEncoders[0].start, 1), "positions of values");
    gEncoders[0] = EncoderState{0, 0, true, false, false}, gEncoders[1] = EncoderState{0.5f, 0, true, false, false};

    // the file's line
    char buf[160];
    gEncoders[4].start = 0.25f, gEncoders[4].ownStart = true;
    gEncoders[2].atStart = true;
    memcpy(gEdit.encoders, gEncoders, sizeof gEncoders);
    encodersWrite(gEncoders, buf, sizeof buf);
    EXPECT(!strncmp(buf, "-- encoders: 1=0.0000 2=0.", 26) && strstr(buf, " 3=~0.1300 5=/0.2500"), "the line: %s", buf);
    static char file[4096];
    Renderer r(file, sizeof file);
    const int n = r.file(gEdit);
    Error e;
    EXPECT(parseFile(gLive, file, n, e) && near(gLive.encoders[2].pos, 0.13f) && gLive.encoders[2].atStart &&
               !gLive.encoders[4].turned && gLive.encoders[4].ownStart && near(gLive.encoders[4].start, 0.25f) && !gLive.encoders[7].turned,
           "read back from\n%s", file);
    static char again[4096];
    Renderer r2(again, sizeof again);
    r2.file(gLive);
    EXPECT(!strcmp(file, again), "the same again:\n%s", again);
    knobs();
    EXPECT(!encodersWrite(gEncoders, buf, sizeof buf), "nothing touched: no line");
}

void testTurning(int& pass, int& fail) {
    knobs();
    start();
    EXPECT(play(0, "d1 $ ply E1 $ s \"bd*8\"\n"), "plays");
    run(1000);
    EXPECT(gS.encoderSlots(1) == 1 && gS.encoderSlots(2) == 0, "who uses E1");
    gV.on.clear();
    gEncoders[0].turned = true, gEncoders[0].pos = 1.0f / 7;  // ply 2
    const int64_t from = (int64_t)gS.block() * kBlockSamples;
    EXPECT(gS.requery(0, 1764), "queued again");
    run(690 * 2);  // 2 cycles = 1378 blocks
    bool even = true;
    int early = 0;
    for (size_t i = 1; i < gV.on.size(); i++) {
        const int64_t a = (int64_t)gV.on[i - 1].e.block * kBlockSamples + gV.on[i - 1].e.offset,
                      b = (int64_t)gV.on[i].e.block * kBlockSamples + gV.on[i].e.offset;
        const float gap = (float)(b - a) / kFs;
        if (a < from + 1764 + 11100) early++;
        even = even && (fabsf(gap - 0.125f) < 0.002f || (i <= 2 && fabsf(gap - 0.25f) < 0.002f));
    }
    EXPECT(even && gV.on.size() >= 30 && early <= 4, "no note lost or doubled: %d, %d", (int)gV.on.size(), early);
    EXPECT(!gS.requery(1, 1764), "a silent track");
    // turned before the evaluated code is heard: it doesn't start early
    start();
    play(0, "d1 $ s \"bd*4\" # room E1\n");
    run(200);
    EXPECT(play(0, "d1 $ s \"bd*4\" # gain E1\n"), "plays");
    run(400);  // the switch (cycle 1, block 683) is queued at ~600
    run(30);
    gV.on.clear();
    gS.requery(0, 1764);
    run(250);
    for (const Played& p : gV.on)
        if ((int64_t)p.e.block < gS.sampleAt(Q{1, 1}) / kBlockSamples) early = -1;
    EXPECT(early >= 0 && gV.on.size() == 2, "nothing before the switch, nothing twice: %d, %d", (int)gV.on.size(), gV.on.size() ? (int)gV.on[0].e.block : 0);
}

// the messages now: "chan:mod=value ..."
std::string sent() {
    std::string s;
    for (const Played& p : gV.on) {
        if (p.e.kind != EntryKind::Control) continue;
        for (int i = 0; i < p.e.nmods; i++) {
            char b[40];
            const bool cc = p.e.modId[i] == (int)TMod::Cc || p.e.modId[i] == (int)TMod::ParamCc || p.e.modId[i] == (int)TMod::ParamCcB;
            if (cc) snprintf(b, sizeof b, "%d:cc%d=%d ", p.e.chan, p.e.modVal[i] >> 8, p.e.modVal[i] & 127);
            else snprintf(b, sizeof b, "%d:%s=%d ", p.e.chan, p.e.modId[i] == (int)TMod::Bend ? "bend" : p.e.modId[i] == (int)TMod::ChanB ? "b" : "?", p.e.modVal[i]);
            s += b;
        }
    }
    return s;
}
std::string turned(const char* code, float from, float to, int blocks = 800) {
    knobs();
    start();
    gEncoders[0].turned = true, gEncoders[0].pos = from;
    if (!play(8, code)) return "doesn't parse";
    run(blocks);
    gV.on.clear();
    EncoderState was[kEncoders];
    memcpy(was, gEncoders, sizeof was);
    gEncoders[0].pos = to;
    gS.sendControls(8, was);
    gS.tick(gV);
    return sent();
}

void testControls(int& pass, int& fail) {
    std::string s = turned("m1 $ n \"0 3\" # ccv E1 # ccn 74\n", 0, 1);
    EXPECT(s == "0:cc74=127 ", "a CC at once: %s", s.c_str());
    EXPECT(gV.on.size() && gV.on[0].at == gV.on[0].block, "in the next block");
    s = turned("m1 $ n \"0 3\" # ccv E1 # ccn 74\n", 0.5f, 0.5f);
    EXPECT(s == "", "no change, no message: %s", s.c_str());
    s = turned("m1 $ ccv E1 # ccn 74\n", 0, 1);
    EXPECT(s == "0:cc74=127 ", "without any notes: %s", s.c_str());
    s = turned("m1 $ n \"0 ~ ~ ~\" # ccv (range 10 20 E1) # ccn 7\n", 0, 1, 1200);
    EXPECT(s == "0:cc7=20 ", "in a gap: the last note's: %s", s.c_str());
    s = turned("m1 $ n 0 # midibend E1\n", 0.5f, 1);
    EXPECT(s == "0:bend=16383 ", "pitch bend: %s", s.c_str());
    s = turned("m1 $ n \"0 3\" # ccv 5 # ccn 74 # legato E1\n", 0.1f, 1);
    EXPECT(s == "", "the encoder sets no control: %s", s.c_str());

    static IdentitySet ids;
    IdentError ie;
    ids.clear();
    const char* ms = "name mst\ntype mono\nchannel 3 4\ncc wave2 81 chan b\ncc cutoff 16\ncc reso 71 0 1\n";
    EXPECT(ids.load(ms, (int)strlen(ms), ie), "identity: %s", ie.msg);
    ids.registerParams();
    gMap.setIdentities(&ids);
    s = turned("m1 $ n 0 # s \"mst\" # cutoff E1 # reso 0.5\n", 0, 1);
    EXPECT(s == "2:cc16=127 ", "a device's parameter, not the others: %s", s.c_str());
    s = turned("m1 $ n 0 # s \"mst\" # reso E1\n", 0, 0.5f);
    EXPECT(s == "2:cc71=64 ", "its own range 0..1: %s", s.c_str());
    s = turned("m1 $ n 0 # s \"mst\" # wave2 E1\n", 0, 1);
    EXPECT(s == "2:b=3 2:cc81=127 ", "on its second channel: %s", s.c_str());
    knobs();
    gS.setMuted(8, true);
    gV.on.clear();
    EncoderState was[kEncoders];
    memcpy(was, gEncoders, sizeof was);
    gEncoders[0].turned = true, gEncoders[0].pos = 1;
    gS.sendControls(8, was);
    gS.tick(gV);
    EXPECT(sent() == "", "muted: nothing");
    gS.setMuted(8, false);
    libClearDeviceParams();
    gMap.setIdentities(nullptr);
    knobs();
}

// ---- the editor ----

struct EncOutput : EditorOutput {
    std::string calls, lets, code;
    bool evaluate(const Program&, int, Label&) override { return true; }
    void silence(int) override {}
    void hush() override {}
    void mute(int, bool) override {}
    void unmuteAll() override {}
    void setCps(const Program&) override {}
    bool save(const Program&, Label&) override { return true; }
    void encodersTurned(uint32_t e) override { calls += "turned " + std::to_string(e) + ";"; }
    void encoderControls(uint32_t e, const EncoderState* was) override {
        calls += "cc " + std::to_string(e) + " " + std::to_string((int)(was[0].pos * 100 + 0.5f)) + ">" +
                 std::to_string((int)(gEncoders[0].pos * 100 + 0.5f)) + ";";
    }
    std::string take() {
        std::string c;
        c.swap(calls);
        return c;
    }
} gOut;
Checkpoint gCp;
uint8_t gUndo[64 * 1024];

std::string fileOf(const Editor& ed) {
    static char buf[8192];
    ed.fileText(buf, sizeof buf);
    return buf;
}
void toNumber(Editor& ed, const char* text) {  // the cursor onto that number / string / name
    for (int i = 0; i < 60; i++) ed.act(Action::Left);
    for (int i = 0; i < 60; i++) {
        ed.act(Action::Right);
        char buf[1024] = "";
        Renderer r(buf, sizeof buf);
        if (ed.cursor() && ed.prog().at(ed.cursor()).kind != Kind::Block) r.expr(ed.prog(), ed.cursor());
        if (!strcmp(buf, text)) return;
    }
}

void testEditor(int& pass, int& fail) {
    knobs();
    Editor ed(gEdit, gCp, gUndo, (int)sizeof gUndo);
    ed.setOutput(&gOut);
    ed.setCursorMode(true);
    Label err;
    auto load = [&](const char* t) { return ed.loadText(t, (int)strlen(t), err); };
    const char* kCode = "d1 $ ply 2 $ s \"bd*4\" # cutoff 1200 # room \"0.3\" # note (-3)\n";
    EXPECT(load(kCode), "loads: %s", err.c_str());
    ed.turnEncoder(0, 3, false, 1000);
    EXPECT(strstr(ed.message().c_str(), "isn't in the code") && !gEncoders[0].turned, "not in the code: %s", ed.message().c_str());
    ed.pushEncoder(0, false, 1000);
    EXPECT(has(fileOf(ed), "ply 2 $") && has(ed.message().c_str(), "isn't in the code"), "not on a number: %s", ed.message().c_str());
    toNumber(ed, "2");
    ed.pushEncoder(0, false, 1000);
    EXPECT(has(fileOf(ed), "ply E1(2) $") && near(gEncoders[0].start, 1.0f / 7), "ply 2 -> E1(2): %s", fileOf(ed).c_str());
    EXPECT(ed.message() == "E1 ply 2 (Play to hear it)", "says so: %s", ed.message().c_str());
    toNumber(ed, "1200");
    ed.pushEncoder(1, false, 1000);
    EXPECT(has(fileOf(ed), "cutoff E2(1200)") && !strncmp(ed.message().c_str(), "E2 cutoff 1200", 14), "cutoff: %s", ed.message().c_str());
    toNumber(ed, "\"0.3\"");
    ed.pushEncoder(2, false, 1000);
    EXPECT(has(fileOf(ed), "room E3(0.3)"), "a string of one number: %s", fileOf(ed).c_str());
    toNumber(ed, "(-3)");
    ed.pushEncoder(3, false, 1000);
    EXPECT(has(fileOf(ed), "note E4(-3)") && has(ed.message().c_str(), "note -3"), "-3: %s", ed.message().c_str());
    ed.pushEncoder(3, true, 1000);
    EXPECT(has(fileOf(ed), "note (-3)"), "and back: %s", fileOf(ed).c_str());
    for (int k = 0; k < 2; k++) ed.act(Action::Left);

    // turned: control messages at once, the notes after that, then once more
    gOut.take();
    ed.pollEncoders(2000);
    gOut.take();
    ed.turnEncoder(0, 1, false, 3000);
    ed.pollEncoders(3000);
    EXPECT(gOut.take() == "cc 1 0>29;turned 1;", "one click");
    ed.turnEncoder(0, 1, false, 3010);
    ed.pollEncoders(3010);
    EXPECT(gOut.take() == "", "too soon");
    ed.turnEncoder(0, 1, false, 3020);
    ed.pollEncoders(3030);
    EXPECT(gOut.take() == "cc 1 29>57;", "both clicks in one message");
    ed.pollEncoders(3050);
    EXPECT(gOut.take() == "turned 1;", "the notes, 20 times a second");
    ed.pollEncoders(3090);
    EXPECT(gOut.take() == "cc 1 29>57;", "once more after the notes on their way");
    const uint32_t c = ed.changes();
    ed.pollEncoders(3500);
    EXPECT(gOut.take() == "" && ed.changes() == c, "then nothing");
    ed.pollEncoders(4100);
    EXPECT(ed.changes() != c, "saved a second later");
    ed.pushEncoder(0, false, 5000);
    EXPECT(has(ed.message().c_str(), "E1 ply 2 (its start"), "a push: %s", ed.message().c_str());
    ed.pushEncoder(0, false, 5100);
    EXPECT(ed.message() == "E1 ply 5", "again: %s", ed.message().c_str());

    // kept in the file, read back; another file starts afresh
    const std::string file = fileOf(ed);
    EXPECT(has(file, "-- encoders: 1=0.5714/0.1429 2=/"), "in the file: %s", file.c_str());
    EXPECT(load("d1 $ s \"bd\" # gain E1\n") && !gEncoders[0].turned && !gEncoders[0].ownStart, "a new file");
    EXPECT(load(file.c_str()) && gEncoders[0].turned && fileOf(ed) == file, "read back: %s", fileOf(ed).c_str());
    toNumber(ed, "E1(5)");
    EXPECT(ed.cursorInfo() == "E1 ply 5", "the cursor on it: %s", ed.cursorInfo().c_str());
    ed.pushEncoder(0, true, 6000);
    EXPECT(has(fileOf(ed), "ply 5 $"), "its value as a number: %s", fileOf(ed).c_str());

    // learn: the old place keeps the last value as a number, in every block
    EXPECT(load("d1 $ ply E1(2) $ s \"bd*4\" # speed 3\n\nd2 $ s \"hh*8\" # room E1\n"), "two blocks");
    EXPECT(has(fileOf(ed), "ply E1(2)") && has(fileOf(ed), "room E1(0.1429)"), "the value in the code: %s", fileOf(ed).c_str());
    ed.turnEncoder(0, 3, false, 7000);
    EXPECT(has(fileOf(ed), "ply E1(5)"), "it follows the knob: %s", fileOf(ed).c_str());
    const std::string before = fileOf(ed);
    toNumber(ed, "3");
    ed.pushEncoder(0, false, 8000);
    EXPECT(has(fileOf(ed), "ply 5 $") && has(fileOf(ed), "speed E1(3)") && has(fileOf(ed), "room 0.57"), "moved: %s", fileOf(ed).c_str());
    EXPECT(gEncoders[0].hi == 5 && !gEncoders[0].lo, "3 is outside 0..1: 0..5");
    const std::string moved = fileOf(ed);
    EXPECT(load(moved.c_str()) && fileOf(ed) == moved, "its range is kept: %s", fileOf(ed).c_str());
    EXPECT(load(before.c_str()), "again");
    toNumber(ed, "3");
    ed.pushEncoder(0, false, 8000);
    ed.act(Action::Undo);
    EXPECT(fileOf(ed) == before, "one undo: %s", fileOf(ed).c_str());
    for (const char* c : {"d1 $ s \"bd\" # legato 1.7\n", "d1 $ ply 12 $ s \"bd\"\n", "d1 $ fast 1.7 $ s \"bd\"\n", "d1 $ s \"bd\" # note 24\n",
                          "d1 $ s \"bd\" # speed (-2)\n", "d1 $ s \"bd\" # cutoff 437\n", "d1 $ s \"bd\" # cutoff (range 200 2000 sine)\n",
                          "d1 $ s \"bd\" # note 0.5\n", "d1 $ s \"bd\" # gain 0.93\n", "m1 $ n \"0\" # ccv 64 # ccn 74\n", "let k = 4\n\nd1 $ ply k $ s \"bd\"\n"}) {
        EXPECT(load(c), "%s", c);
        const bool let = *c == 'l';
        if (let) ed.act(Action::LetsPage);
        for (int k = 0; k < 60; k++) {
            ed.act(Action::Right);
            if (ed.cursor() && gEdit.at(ed.cursor()).kind == Kind::Num) break;
        }
        ed.pushEncoder(4, false, 9000);
        std::string f = fileOf(ed), v = strstr(c, "1.7") ? "E5(1.7)" : has(c, "12") ? "E5(12)" : has(c, "24") ? "E5(24)" : has(c, "-2") ? "E5(-2)" :
            has(c, "437") ? "E5(437)" : has(c, "2000") ? "range E5(200) 2000" : has(c, "0.5") ? "E5(0.5)" : has(c, "93") ? "E5(0.93)" : let ? "k = E5(4)" : "E5(64)";
        EXPECT(has(f, v.c_str()), "any number keeps its value: %s%s", f.c_str(), ed.message().c_str());
        if (let) ed.act(Action::LetsPage);
    }

    // free typing: the value typed sets the encoder; a turn changes the text
    {
        ed.setTextMode(true);
        EXPECT(load("d1 $ s \"bd\" # cutoff E1(1200) # room E2(0.3)\n"), "text");
        ed.textSync();
        auto at = [&](const char* s) { return (int)(strstr(ed.text(), s) - ed.text()); };
        ed.textJump(Editor::TextJump::Home, false);
        for (int k = 0; k < 40; k++) ed.textJump(Editor::TextJump::NextItem, false);  // the last item
        ed.turnEncoder(0, -12, true, 20000);
        EXPECT(has(ed.text(), "cutoff E1(1040)") && ed.textCaret() == ed.textSize(), "turned while it shows: %s, at %d", ed.text(), ed.textCaret());
        ed.textJump(Editor::TextJump::End, false);
        for (int k = 0; k < 3; k++) ed.act(Action::Left);  // on the 0.3
        for (const char* c = "0.35"; *c; c++) ed.typeText(*c);
        ed.turnEncoder(0, 12, true, 30000);  // while the text is open
        ed.act(Action::Evaluate);
        EXPECT(has(fileOf(ed), "cutoff E1(1194) # room E2(0.35)"), "typed 0.35, turned back: %s", fileOf(ed).c_str());
        ed.textJump(Editor::TextJump::End, false);
        for (const char* c = " # gain E3(0.8"; *c; c++) ed.typeText(*c);
        ed.act(Action::Evaluate);
        EXPECT(has(fileOf(ed), "# gain E3(0.8)"), "typed: %s %s", ed.text(), ed.message().c_str());
        ed.setTextMode(false);
    }

    // the menus have them
    load("d1 $ ply 5 $ s \"bd\"\n");
    toNumber(ed, "5");
    ed.act(Action::Replace);
    bool found = false;
    for (const auto& it : ed.menu()) found = found || it.label == "E8";
    EXPECT(ed.menuOpen() && found, "in the menu of what fits");
    ed.act(Action::Cancel);
    knobs();
}

// the box's messages
void testInput(int& pass, int& fail) {
    EncoderInput in;
    EncoderInput::Moved m;
    EXPECT(!in.take(0, m), "nothing yet");
    EXPECT(in.receive(16, 102, 65) && in.receive(16, 102, 67) && in.receive(16, 109, 62) && !in.receive(1, 102, 65) &&
               !in.receive(16, 118, 65) && !in.receive(16, 101, 65) && !in.receive(16, 20, 65), "which are theirs");
    EXPECT(in.take(0, m) && m.clicks == 4 && !m.fine && !m.pushes, "4 clicks: %d", m.clicks);
    EXPECT(in.take(7, m) && m.clicks == -2 && !in.take(0, m), "-2 on the last one: %d", m.clicks);
    in.receive(16, 111, 127), in.receive(16, 111, 0);
    EXPECT(in.take(1, m) && m.pushes == 1, "a push");
    in.receive(16, 111, 127), in.receive(16, 103, 66), in.receive(16, 111, 0), in.receive(16, 103, 65);
    EXPECT(in.take(1, m) && !m.pushes && m.fine == 2 && m.clicks == 1, "turned while pushed: %d %d %d", m.clicks, m.fine, m.pushes);
    for (int i = 0; i < 1000; i++) in.receive(16, 102, 127);  // 63000 clicks: the total goes round
    in.take(0, m);
    in.receive(16, 102, 65);
    EXPECT(in.take(0, m) && m.clicks == 1, "after that: %d", m.clicks);
    TypingQueue q;
    EXPECT(!q.receive(16, 102, 65) && q.receive(16, 22, 8) && q.mods() == 8, "typing leaves them");
}

}  // namespace

void testEncoders(int& pass, int& fail) {
    testScales(pass, fail);
    testKnob(pass, fail);
    testTurning(pass, fail);
    testControls(pass, fail);
    testEditor(pass, fail);
    testInput(pass, fail);
}
