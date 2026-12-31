// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// MIDI identity files (core/midi_ident.h): the rig in proto/Midi loads, and
// every malformed line is refused with its line number.
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "../core/midi_ident.h"

using namespace tc;

namespace {
int gPass = 0, gFail = 0;
#define IEXPECT(c, ...)                                   \
    do {                                                  \
        if (c) gPass++;                                   \
        else {                                            \
            gFail++;                                      \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);   \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

std::string readFile(const char* path) {
    std::string s;
    FILE* f = fopen(path, "rb");
    if (!f) return s;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
    fclose(f);
    return s;
}

bool load(IdentitySet& set, const char* text, IdentError& err, bool project = false, bool* replaced = nullptr) {
    return set.load(text, (int)strlen(text), err, project, replaced);
}

void testRig() {
    auto set = std::make_unique<IdentitySet>();
    set->clear();
    const char* files[] = {"mb33", "td3", "mono", "nts1", "nymphes", "drumbrute", "tanzbar"};
    for (const char* f : files) {
        const std::string path = std::string("proto/Midi/") + f + ".txt";
        const std::string text = readFile(path.c_str());
        IdentError err;
        IEXPECT(!text.empty(), "%s: missing", path.c_str());
        IEXPECT(set->load(text.data(), (int)text.size(), err), "%s:%d: %s", path.c_str(), err.line, err.msg);
        IEXPECT(set->find(f), "%s: no identity named %s", path.c_str(), f);
    }
    IEXPECT(set->count() == 7, "rig: %d identities", set->count());
    const Identity* mono = set->find("mono");
    IEXPECT(mono && mono->nchan == 2 && mono->chan[0] == 2 && mono->chan[1] == 3 && mono->type == IdentType::Mono,
            "mono: channels 3 4, mono");
    const IdentParam* cut = mono ? mono->param("cutoff") : nullptr;
    IEXPECT(cut && cut->cc == 16 && cut->chan == 0, "mono cutoff = CC 16 on channel A");
    const IdentParam* w2 = mono ? mono->param("wave2") : nullptr;
    IEXPECT(w2 && w2->cc == 81 && w2->chan == 1, "mono wave2 = CC 81 on channel B");
    const IdentParam* w1 = mono ? mono->param("wave1") : nullptr;
    IEXPECT(w1 && w1->cc == 80 && w1->chan == 0, "mono wave1 = CC 80 on channel A");
    const Identity* nts = set->find("nts1");
    IEXPECT(nts && nts->chan[0] == 4, "nts1 on channel 5");
    const Identity* tz = set->find("tanzbar");
    IEXPECT(tz && tz->param("bddecay") && tz->param("bddecay")->cc == 64, "tanzbar bddecay = CC 64");
    const Identity* tb = set->find("tanzbar");
    IEXPECT(tb && tb->type == IdentType::Drum && tb->chan[0] == 7 && tb->drum("bd") && tb->drum("bd")->note == 36,
            "tanzbar: drum, channel 8, bd = 36");
    const Identity* ny = set->find("nymphes");
    IEXPECT(ny && ny->type == IdentType::Poly && ny->param("cutoff") && ny->param("cutoff")->cc == 74,
            "nymphes: poly, cutoff 74");
}

void testPresetsAndScaling() {
    auto set = std::make_unique<IdentitySet>();
    set->clear();
    IdentError err;
    const char* text =
        "-- a synth\n"
        "name  syn   -- trailing comment\n"
        "type  poly\n"
        "channel 5\n"
        "cc cutoff 74\n"
        "cc env 22 0 1\n"
        "cc env2 23 chan a\n"
        "\n"
        "preset bass1\n"
        "  cutoff 40\n"
        "  env    0.5\n"
        "  cc 20  127\n"
        "  program 12\n"
        "end\n"
        "preset empty\n"
        "end\n";
    IEXPECT(load(*set, text, err), "preset file: line %d: %s", err.line, err.msg);
    const Identity* s = set->find("syn");
    const IdentPreset* p = s ? s->preset("bass1") : nullptr;
    IEXPECT(p && p->count == 4, "bass1: 4 values");
    if (p && p->count == 4) {
        const PresetValue& a = set->presetValue(p->first);
        const PresetValue& b = set->presetValue(p->first + 1);
        const PresetValue& c = set->presetValue(p->first + 2);
        const PresetValue& d = set->presetValue(p->first + 3);
        IEXPECT(!a.program && a.num == 74 && a.value == 40, "cutoff 40 -> CC 74 = 40");
        IEXPECT(!b.program && b.num == 22 && b.value == 64, "env 0.5 (0..1) -> CC 22 = 64 (got %d)", b.value);
        IEXPECT(!c.program && c.num == 20 && c.value == 127, "cc 20 127");
        IEXPECT(d.program && d.num == 11, "program 12 -> 11");
    }
    IEXPECT(s && s->preset("empty") && s->preset("empty")->count == 0, "an empty preset");
    IdentParam q = {"x", 0, 1, 1};
    IEXPECT(identCcValue(q, -1) == 0 && identCcValue(q, 2) == 127 && identCcValue(q, 1) == 127, "clamped");
    IdentParam inv = {"x", 127, 0, 1};
    IEXPECT(identCcValue(inv, 127) == 0 && identCcValue(inv, 0) == 127, "LO > HI inverts");
}

void testErrors() {
    const struct {
        const char* text;
        int line;
        const char* msg;
    } bad[] = {
        {"", 0, "empty file"},
        {"type poly\n", 1, "must start with: name"},
        {"name a b\n", 1, "name: one word"},
        {"name 9x\n", 1, "name: one word"},
        {"name abcdefghijklmnop\n", 1, "name: one word"},
        {"name x\n", 0, "no channel"},
        {"name x\nchannel 0\n", 2, "1..16"},
        {"name x\nchannel 17\n", 2, "1..16"},
        {"name x\nchannel 1 2 3\n", 2, "one or two"},
        {"name x\nchannel 1\nchannel 2\n", 3, "twice"},
        {"name x\nchannel 1\ntype weird\n", 3, "mono, poly or drum"},
        {"name x\nchannel 1\ncc cutoff\n", 3, "cc NAME NUMBER"},
        {"name x\nchannel 1\ncc cutoff 128\n", 3, "0..127"},
        {"name x\nchannel 1\ncc cutoff 7x\n", 3, "0..127"},
        {"name x\nchannel 1\ncc n 7\n", 3, "reserved"},
        {"name x\nchannel 1\ncc midichan 7\n", 3, "reserved"},
        {"name x\nchannel 1\ncc fast 7\n", 3, "reserved"},
        {"name x\nchannel 1\ncc a 7\ncc a 8\n", 4, "twice"},
        {"name x\nchannel 1\ncc a 7 1 1\n", 3, "two different numbers"},
        {"name x\nchannel 1\ndrum bd 36\n", 3, "type drum"},
        {"name x\ntype drum\nchannel 1\ndrum bd 128\n", 4, "0..127"},
        {"name x\nchannel 1\npreset p\ncc 1 2\n", 3, "has no end"},
        {"name x\nchannel 1\npreset p\nfoo 1\nend\n", 4, "unknown parameter 'foo'"},
        {"name x\nchannel 1\npreset p\nprogram 0\nend\n", 4, "1..128"},
        {"name x\nchannel 1\npreset p\nend\npreset p\nend\n", 5, "twice"},
        {"name x\nchannel 1\npreset p\npreset q\nend\n", 4, "has no end"},
        {"name x\nchannel 1\nend\n", 3, "end without a preset"},
        {"name x\nchanel 1\n", 2, "unknown keyword 'chanel'"},
        {"name x\nchannel 1.5\n", 2, "1..16"},
        {"name x\nchannel 1\ncc a 7 chan b\n", 3, "needs two channels"},
        {"name x\nchannel 1 2\ncc a 7 chan c\n", 3, "a or b"},
        {"name x\nchannel 1 2\ncc a 7\npreset p\na 5 chan b\nend\n", 5, "only goes on cc lines"},
        {"name x\nchannel 1 2\ndrum bd 36 chan b\n", 3, "only goes on cc lines"},
        {"name x\nchannel -\n", 2, "1..16"},
        {"name x\nchannel 1\ncc a 7 0 1.2.3\n", 3, "two different numbers"},
        {"name x\nchannel 1\ncc a 7 0 1x\n", 3, "two different numbers"},
    };
    for (auto& b : bad) {
        auto set = std::make_unique<IdentitySet>();
        set->clear();
        IdentError err;
        const bool ok = load(*set, b.text, err);
        IEXPECT(!ok && err.line == b.line && strstr(err.msg, b.msg) && set->count() == 0,
                "'%s': want line %d '%s', got %s line %d '%s'", b.text, b.line, b.msg, ok ? "ok" : "error", err.line,
                err.msg);
    }
    // a failed file leaves the set as it was (preset values too)
    auto set = std::make_unique<IdentitySet>();
    set->clear();
    IdentError err;
    load(*set, "name a\nchannel 1\ncc c 1\npreset p\nc 5\nend\n", err);
    const int values = set->presetValues();
    IEXPECT(!load(*set, "name b\nchannel 1\ncc c 1\npreset p\nc 5\nend\nfoo\n", err) && set->count() == 1 &&
                set->presetValues() == values,
            "rollback: %d identities, %d values", set->count(), set->presetValues());
    IEXPECT(!load(*set, "name a\nchannel 2\n", err) && strstr(err.msg, "already defines"), "duplicate name: %s", err.msg);
    // CRLF and tabs are fine
    IEXPECT(load(*set, "name c\r\n\tchannel\t3\r\n", err), "CRLF / tabs: %s", err.msg);
    IEXPECT(load(*set, "name d\nchannel 1\ncc w 9 -1 0.25\npreset p\nw -0.375\nend\n", err), "decimals: %s", err.msg);
    const IdentPreset* dp = set->find("d") ? set->find("d")->preset("p") : nullptr;
    IEXPECT(dp && set->presetValue(dp->first).value == 64, "-0.375 in -1..0.25 -> 64 (got %d)",
            dp ? set->presetValue(dp->first).value : -1);
}

// the shared rig (/Tidal/Midi) and a project's own files (<project>/Midi):
// a project file replaces the shared identity of its name in place
void testProjectOverride() {
    auto set = std::make_unique<IdentitySet>();
    set->clear();
    IdentError err;
    bool rep = true;
    IEXPECT(load(*set, "name a\nchannel 1\ncc c 1\npreset p\nc 5\nend\n", err, false, &rep) && !rep, "a: %s", err.msg);
    IEXPECT(load(*set, "name b\nchannel 2\ncc c 1\npreset q\nc 7\nc 9\nend\n", err), "b: %s", err.msg);
    IEXPECT(load(*set, "name c\nchannel 3\n", err), "c: %s", err.msg);
    IEXPECT(set->presetValues() == 3, "3 preset values (got %d)", set->presetValues());
    // the project's a: same place, its own channel and preset; a's old value leaves the pool
    const char* pa = "name a\nchannel 9\ncc c 2\npreset r\nc 11\nend\n";
    IEXPECT(load(*set, pa, err, true, &rep) && rep, "project a: %s", err.msg);
    IEXPECT(set->count() == 3 && strcmp(set->at(0).name, "a") == 0 && set->at(0).chan[0] == 8 && set->fromProject(0) &&
                !set->fromProject(1),
            "a replaced in place, channel 9");
    IEXPECT(set->presetValues() == 3, "pool compacted (got %d)", set->presetValues());
    const IdentPreset* q = set->find("b")->preset("q");
    IEXPECT(q && set->presetValue(q->first).value == 7 && set->presetValue(q->first + 1).value == 9, "b's preset moved");
    const IdentPreset* r = set->find("a")->preset("r");
    IEXPECT(r && !set->find("a")->preset("p") && set->presetValue(r->first).value == 11 && set->presetValue(r->first).num == 2,
            "a's new preset");
    // a second project file with that name is an error; so are two shared ones
    IEXPECT(!load(*set, "name a\nchannel 4\n", err, true) && strstr(err.msg, "already defines"), "two project a");
    IEXPECT(!load(*set, "name b\nchannel 4\n", err, false) && strstr(err.msg, "already defines"), "two shared b");
    // a project file with an error leaves the shared one
    IEXPECT(!load(*set, "name b\nchannel 99\n", err, true) && set->find("b")->chan[0] == 1 && !set->fromProject(1),
            "broken project b keeps the shared b");
    // a full set: a project file can still replace, a new name can't be added
    for (int i = set->count(); i < kMaxIdents; i++) {
        char t[32];
        snprintf(t, sizeof t, "name x%d\nchannel 1\n", i);
        IEXPECT(load(*set, t, err), "fill: %s", err.msg);
    }
    IEXPECT(load(*set, "name c\nchannel 5\n", err, true) && set->find("c")->chan[0] == 4 && set->count() == kMaxIdents,
            "replace in a full set");
    IEXPECT(!load(*set, "name y\nchannel 5\n", err, true) && strstr(err.msg, "too many"), "full: %s", err.msg);
}

// Config > MIDI devices: a device per channel (/Tidal/Channels.txt)
void testDeviceChannels() {
    static IdentitySet set;
    IdentError err;
    char text[400];
    auto files = [&] {
        set.clear();
        return load(set, "name td3\nchannel 2\n", err) && load(set, "name mono\nchannel 3 4\n", err) &&
               load(set, "name mb33\nchannel 2\n", err);
    };
    IEXPECT(files(), "three devices: %s", err.msg);
    set.readChannels("");
    IEXPECT(set.deviceOn(0) == -1 && set.deviceOn(1) == 0 && set.deviceOn(2) == 1 && set.deviceOn(3) == 1,
            "as the files say, a second channel too");
    IEXPECT(set.writeChannels(text, sizeof text) == 0, "nothing set: no lines (got %s)", text);
    // the other device of a shared channel; then it moves on
    set.setDevice(1, 2);
    IEXPECT(set.deviceOn(1) == 2, "mb33 on 2");
    set.setDevice(6, 2);
    IEXPECT(set.deviceOn(6) == 2 && set.at(2).chan[0] == 6 && set.deviceOn(1) == 0, "mb33 on 7, td3 is 2's again");
    // two channels: both move, 16 -> 1
    set.setDevice(15, 1);
    IEXPECT(set.at(1).chan[0] == 15 && set.at(1).chan[1] == 0 && set.deviceOn(0) == 1 && set.deviceOn(2) == -1, "mono on 16, 1");
    set.writeChannels(text, sizeof text);
    IEXPECT(strcmp(text, "07 mb33\n16 mono\n") == 0, "the list: %s", text);
    // replaced: back to its file's channel; none: the same
    set.setDevice(6, 0);
    IEXPECT(set.deviceOn(6) == 0 && set.at(2).chan[0] == 1 && set.deviceOn(1) == 2, "td3 on 7, mb33 back on 2");
    set.setDevice(6, -1);
    IEXPECT(set.deviceOn(6) == -1 && set.at(0).chan[0] == 1, "none on 7: td3 back on 2");
    // the next load, a CRLF file, junk, a device this project doesn't have
    IEXPECT(files(), "again: %s", err.msg);
    set.readChannels("junk\r\n05 td3\r\n99 mono\n08 other\n\n");
    IEXPECT(set.at(0).chan[0] == 4 && set.at(1).chan[0] == 2 && set.deviceOn(7) == -1, "read back");
    set.writeChannels(text, sizeof text);
    IEXPECT(strcmp(text, "05 td3\n08 other\n") == 0, "the missing device keeps its line: %s", text);
    files();
    set.applyChannels();
    IEXPECT(set.at(0).chan[0] == 4, "they outlive clear()");
}

}  // namespace

void testIdentities(int& pass, int& fail) {
    testRig();
    testPresetsAndScaling();
    testErrors();
    testProjectOverride();
    testDeviceChannels();
    pass += gPass;
    fail += gFail;
}
