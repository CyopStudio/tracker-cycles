// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Control mapping tests (docs/tidal_control_mapping.md): events from real
// patterns through TrackerMapper against a fake project; every conversion
// checked against values computed here by hand from the documented
// semantics.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "check.h"
#include "engine.h"
#include "library.h"
#include "mapping.h"
#include "midi_ident.h"
#include "parse.h"
#include "render.h"
#include "split.h"
#include "scheduler.h"

using namespace tc;

namespace {

int* gPassP;
int* gFailP;

#define MEXPECT(cond, ...)                              \
    do {                                                \
        if (cond) {                                     \
            (*gPassP)++;                                \
        } else {                                        \
            (*gFailP)++;                                \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

constexpr float kFs = 44100.0f;
constexpr float kSpc = 44100.0f;  // samples per cycle (cps 1)

struct FakeHost : TrackerHost {
    struct I {
        bool active;
        InstrKind kind;
        uint8_t slices;
        std::string name;
    };
    std::vector<I> ins = {
        {true, InstrKind::OneShot, 0, "BD.wav"},     // 0
        {true, InstrKind::OneShot, 0, "sd.WAV"},     // 1
        {true, InstrKind::Slice, 8, "breaks.wav"},   // 2
        {true, InstrKind::Loop, 0, "pad.wav"},       // 3
        {false, InstrKind::OneShot, 0, "hh.wav"},    // 4 (inactive)
        {true, InstrKind::OneShot, 0, "arpy.1.wav"}, // 5 (dot in the name)
        {true, InstrKind::OneShot, 0, "606-Kick (2).wav"},          // 6 -> 606-kick__2_
        {true, InstrKind::OneShot, 0, "a very long sample name.wav"}, // 7 -> a_very_long_sam
    };
    int fallback = -1;
    int instrumentCount() const override { return (int)ins.size(); }
    InstrumentInfo instrument(int i) const override {
        return InstrumentInfo{ins[i].active, ins[i].kind, ins[i].slices, ins[i].name.c_str()};
    }
    // fake curve: linear, instrument volume 50
    uint8_t volumeStep(int, float ratio) const override {
        float v = 50.0f * ratio;
        return (uint8_t)(v > 100 ? 100 : v < 0 ? 0 : lroundf(v));
    }
    int fallbackInstrument(const char*) const override { return fallback; }
} gHost;

Program gProg;
Event gEv[256];
TrackerMapper gMap;

struct Out {
    bool ok;
    Entry e;
    int mod(TMod m) const {  // value, or -1 if absent
        for (int i = 0; i < e.nmods; i++)
            if (e.modId[i] == (uint8_t)m) return e.modVal[i];
        return -1;
    }
};

// Map the onsets of `slot` (0-based) running `code` over cycle 0.
std::vector<Out> mapCode(int slot, const char* code) {
    std::vector<Out> r;
    std::string text = "d" + std::to_string(slot + 1) + " $ " + code + "\n";
    Error e, ce;
    gProg.clear();
    if (!parseFile(gProg, text.c_str(), (int)text.size(), e) || !checkProgram(gProg, ce)) {
        MEXPECT(false, "%s: %s%s", code, e.msg, ce.msg);
        return r;
    }
    Error qe;
    int n = queryPattern(gProg, gProg.at(gProg.block[slot]).first, Arc{Q{0, 1}, Q{1, 1}}, gEv, 256, qe);
    MEXPECT(n >= 0, "%s: %s", code, qe.msg);
    for (int i = 0; i < n; i++) {
        const Event& ev = gEv[i];
        if (!ev.hasWhole || !(ev.whole.s == ev.part.s)) continue;
        Q len = ev.whole.e - ev.whole.s;
        Out o;
        memset(&o.e, 0, sizeof o.e);
        o.ok = gMap.map(gProg, slot, ev, kSpc, (float)len.n / (float)len.d * kSpc, o.e);
        r.push_back(o);
    }
    return r;
}
Out one(int slot, const char* code) {
    std::vector<Out> v = mapCode(slot, code);
    MEXPECT(v.size() == 1, "%s: %zu onsets, want 1", code, v.size());
    return v.empty() ? Out{false, {}} : v[0];
}

uint16_t u16(float v) { return (uint16_t)lroundf(v * 65535.0f); }
uint16_t cutoffRef(float hz) {
    // the Tracker filter's table: entry i = 20 Hz x 2^(i/50), cutoff = i / 477
    float i = 50.0f * log2f(hz / 20.0f);
    float c = i / 477.0f;
    return u16(c < 0 ? 0 : c > 1 ? 1 : c);
}

void testInstruments() {
    gHost.fallback = -1;
    gMap.init(&gHost, kFs);
    Out o = one(0, "s \"bd\"");
    MEXPECT(o.ok && o.e.chan == 0 && o.e.note == 60 && o.e.vel == 255 && o.e.nmods == 0 && o.e.dur == 0,
            "bd: ok %d chan %d note %d vel %d mods %d dur %u", o.ok, o.e.chan, o.e.note, o.e.vel, o.e.nmods,
            o.e.dur);
    o = one(0, "s \"sd\"");
    MEXPECT(o.ok && o.e.chan == 1, "sd -> sd.WAV (case): chan %d", o.e.chan);
    {
        char t[16];
        sampleToken("606-Kick (2).wav", t, sizeof t);
        MEXPECT(!strcmp(t, "606-kick__2_"), "token %s", t);
        sampleToken("noext", t, sizeof t);
        MEXPECT(!strcmp(t, "noext"), "token %s", t);
    }
    o = one(0, "s \"606-kick__2_\"");
    MEXPECT(o.ok && o.e.chan == 6, "606-kick__2_ -> 606-Kick (2).wav: chan %d", o.e.chan);
    o = one(0, "s \"a_very_long_sam\"");
    MEXPECT(o.ok && o.e.chan == 7, "15-char token of a long name: chan %d", o.e.chan);
    o = one(0, "s \"arpy.1\"");
    MEXPECT(o.ok && o.e.chan == 5, "arpy.1 -> arpy.1.wav: chan %d", o.e.chan);
    o = one(0, "s \"arpy\"");
    MEXPECT(!o.ok, "arpy must not match arpy.1.wav");
    o = one(0, "s \"hh\"");
    MEXPECT(!o.ok, "inactive instrument matched");
    MEXPECT(gMap.warnings(0).unknownName == 2 && !strcmp(gMap.warnings(0).lastUnknown, "hh"),
            "unknown names: %u, last '%s'", gMap.warnings(0).unknownName, gMap.warnings(0).lastUnknown);
    o = one(0, "n 3");
    MEXPECT(!o.ok && gMap.warnings(0).noSound == 1, "event without s on a sample slot");
    // `n` on a plain sample = pitch; on a sliced one = slice (mod count)
    o = one(0, "s \"bd:3\"");
    MEXPECT(o.ok && o.e.note == 63 && o.mod(TMod::Slice) < 0, "bd:3: note %d", o.e.note);
    o = one(0, "s \"breaks:10\"");
    MEXPECT(o.ok && o.e.chan == 2 && o.e.note == 60 && o.mod(TMod::Slice) == 2, "breaks:10: note %d slice %d",
            o.e.note, o.mod(TMod::Slice));
    o = one(0, "s \"breaks\" # n (-1)");
    MEXPECT(o.mod(TMod::Slice) == 7, "slice -1 -> %d, want 7", o.mod(TMod::Slice));
    // cache follows the project
    gHost.ins[0].name = "kick.wav";
    o = one(0, "s \"bd\"");
    MEXPECT(o.ok && o.e.chan == 0, "cached until instrumentsChanged()");
    gMap.instrumentsChanged();
    o = one(0, "s \"bd\"");
    MEXPECT(!o.ok, "rename not seen after instrumentsChanged()");
    gHost.fallback = 3;
    gMap.instrumentsChanged();
    o = one(0, "s \"bd\"");
    MEXPECT(o.ok && o.e.chan == 3, "fallback instrument: chan %d", o.e.chan);
    gHost.ins[0].name = "BD.wav";
    gHost.fallback = -1;
    gMap.instrumentsChanged();
}

void testPitchAndVolume() {
    gMap.init(&gHost, kFs);
    Out o = one(0, "s \"bd\" # note 7 # n 2");
    MEXPECT(o.e.note == 69 && o.mod(TMod::FineTune) < 0, "note 7 + n 2: %d", o.e.note);
    o = one(0, "s \"bd\" # speed 2");
    MEXPECT(o.e.note == 72 && o.mod(TMod::FineTune) < 0 && o.mod(TMod::Reverse) < 0, "speed 2: %d", o.e.note);
    o = one(0, "s \"bd\" # speed 1.5");  // 7.02 semitones
    MEXPECT(o.e.note == 67 && o.mod(TMod::FineTune) == 2, "speed 1.5: note %d cents %d", o.e.note,
            o.mod(TMod::FineTune));
    o = one(0, "s \"bd\" # speed (-1)");
    MEXPECT(o.e.note == 60 && o.mod(TMod::Reverse) == 1, "speed -1: note %d reverse %d", o.e.note,
            o.mod(TMod::Reverse));
    o = one(0, "s \"bd\" # speed 0");
    MEXPECT(!o.ok, "speed 0 played");
    o = one(0, "s \"bd\" # note 0.5");
    MEXPECT(o.e.note == 61 && (int16_t)o.mod(TMod::FineTune) == -50, "note 0.5: note %d cents %d", o.e.note,
            (int16_t)o.mod(TMod::FineTune));
    o = one(0, "s \"bd\" # note 100");
    MEXPECT(o.e.note == 120, "note clamp: %d", o.e.note);
    // amplitude = amp / 0.4 x min(gain, 2)^4 x velocity, relative to the instrument (fake: 50 x ratio)
    struct V {
        const char* code;
        int want;
    } vols[] = {{"s \"bd\" # gain 1", 50},   {"s \"bd\" # gain 0.5", 3},   {"s \"bd\" # gain 1.1", 73},
                {"s \"bd\" # gain 3", 100},  {"s \"bd\" # amp 0.2", 25},   {"s \"bd\" # velocity 0.5", 25},
                {"s \"bd\" # amp 0.8 # gain 0.9", 66}};
    for (const V& v : vols) {
        o = one(0, v.code);
        MEXPECT(o.e.vel == v.want, "%s: vol %d, want %d", v.code, o.e.vel, v.want);
    }
}

void testEffects() {
    gMap.init(&gHost, kFs);
    Out o = one(0, "s \"bd\" # cutoff 1000");
    MEXPECT(o.mod(TMod::CutoffLP) == cutoffRef(1000) && o.mod(TMod::Resonance) < 0, "cutoff 1000: %d want %d",
            o.mod(TMod::CutoffLP), cutoffRef(1000));
    MEXPECT(TrackerMapper::cutoffValue(20) == 0 && TrackerMapper::cutoffValue(5) == 0 &&
                TrackerMapper::cutoffValue(30000) == 65535 && TrackerMapper::cutoffValue(4000) == cutoffRef(4000),
            "cutoff ends");
    o = one(0, "s \"bd\" # lpf 500 # lpq 0.5");
    MEXPECT(o.mod(TMod::CutoffLP) == cutoffRef(500) && o.mod(TMod::Resonance) == u16(0.5f), "lpf + lpq");
    o = one(0, "s \"bd\" # hpf 200 # hresonance 0.25 # resonance 0.9");
    MEXPECT(o.mod(TMod::CutoffHP) == cutoffRef(200) && o.mod(TMod::Resonance) == u16(0.25f), "hpf + hresonance");
    o = one(0, "s \"bd\" # lpf 500 # hpq 0.5");
    MEXPECT(o.mod(TMod::Resonance) < 0, "hpq applied to a low-pass");
    o = one(0, "s \"bd\" # bpf 800 # resonance 0.2");
    MEXPECT(o.mod(TMod::CutoffBP) == cutoffRef(800) && o.mod(TMod::Resonance) == u16(0.2f), "bandf");
    uint32_t clash = gMap.warnings(0).filterClash;
    o = one(0, "s \"bd\" # cutoff 300 # hpf 900");
    MEXPECT(o.mod(TMod::CutoffHP) == cutoffRef(900) && o.mod(TMod::CutoffLP) < 0 &&
                gMap.warnings(0).filterClash == clash + 1,
            "two filters: last wins + warning");
    o = one(0, "s \"bd\" # resonance 0.5");
    MEXPECT(o.e.nmods == 0, "resonance without a filter");

    o = one(0, "s \"bd\" # pan 0.25 # shape 0.5 # crush 8 # room 0.3 # delay 1.2");
    MEXPECT(o.mod(TMod::Pan) == 25 && o.mod(TMod::Overdrive) == 50 && o.mod(TMod::BitDepth) == 8 &&
                o.mod(TMod::Reverb) == 30 && o.mod(TMod::Delay) == 100,
            "pan %d drive %d bits %d room %d delay %d", o.mod(TMod::Pan), o.mod(TMod::Overdrive),
            o.mod(TMod::BitDepth), o.mod(TMod::Reverb), o.mod(TMod::Delay));
    // batch 3: global reverb size / delay time / feedback, the DJ filter
    o = one(0, "s \"bd\" # size 0.5 # delaytime 0.25 # delayfeedback 0.6");
    MEXPECT(o.mod(TMod::RevSize) == 32768 && o.mod(TMod::DelayTime) == 250 && o.mod(TMod::DelayFb) == 60,
            "size %d delaytime %d delayfeedback %d", o.mod(TMod::RevSize), o.mod(TMod::DelayTime),
            o.mod(TMod::DelayFb));
    o = one(0, "s \"bd\" # sz 2 # delayt 9 # delayfb 2");  // aliases, clamped
    MEXPECT(o.mod(TMod::RevSize) == 65535 && o.mod(TMod::DelayTime) == 3500 && o.mod(TMod::DelayFb) == 99,
            "clamps: %d %d %d", o.mod(TMod::RevSize), o.mod(TMod::DelayTime), o.mod(TMod::DelayFb));
    o = one(0, "s \"bd\" # djf 0.25");
    MEXPECT(o.mod(TMod::CutoffLP) == 32768 && o.mod(TMod::CutoffHP) < 0, "djf 0.25: low-pass half open");
    o = one(0, "s \"bd\" # djf 0.75");
    MEXPECT(o.mod(TMod::CutoffHP) == 32768 && o.mod(TMod::CutoffLP) < 0, "djf 0.75: high-pass");
    o = one(0, "s \"bd\" # djf 0.5");
    MEXPECT(o.e.nmods == 0, "djf 0.5: no filter");
    o = one(0, "s \"bd\" # cutoff 300 # djf 0.2");
    MEXPECT(o.mod(TMod::CutoffLP) == cutoffRef(300), "an explicit filter wins over djf");
    o = one(0, "s \"bd\" # crush 2 # distort 0.7 # shape 0.2");
    MEXPECT(o.mod(TMod::BitDepth) == 4 && o.mod(TMod::Overdrive) == 70, "crush 2 -> %d, drive %d",
            o.mod(TMod::BitDepth), o.mod(TMod::Overdrive));
    o = one(0, "s \"bd\" # begin 0.25 # end 0.75");
    MEXPECT(o.mod(TMod::Begin) == u16(0.25f) && o.mod(TMod::End) == u16(0.75f), "begin / end");
    o = one(0, "s \"breaks\" # begin 0.25");
    MEXPECT(o.mod(TMod::Begin) < 0, "begin on a sliced instrument");
    o = one(0, "s \"bd\" # attack 0.01 # release 20");
    MEXPECT(o.mod(TMod::Attack) == 10 && o.mod(TMod::Release) == 10000, "attack %d release %d",
            o.mod(TMod::Attack), o.mod(TMod::Release));
}

void testLengths() {
    gMap.init(&gHost, kFs);
    Out o = one(0, "s \"bd\"");
    MEXPECT(o.e.dur == 0, "one-shot plays out: dur %u", o.e.dur);
    o = one(0, "s \"breaks\"");
    MEXPECT(o.e.dur == 0, "slice plays out: dur %u", o.e.dur);
    o = one(0, "s \"pad\"");
    MEXPECT(o.e.dur == (uint32_t)kSpc, "loop releases at the event's end: dur %u", o.e.dur);
    std::vector<Out> v = mapCode(0, "s \"bd*4\" # legato 0.5");
    MEXPECT(v.size() == 4 && v[0].e.dur == (uint32_t)(kSpc / 8), "legato 0.5 of a quarter: %u",
            v.empty() ? 0 : v[0].e.dur);
    o = one(0, "s \"pad\" # sustain 0.1");
    MEXPECT(o.e.dur == (uint32_t)(kFs * 0.1f), "sustain 0.1 s: %u", o.e.dur);
}

// `voices` (Tracker Cycles' own control): default 1, clamped to 1-3
void testVoices() {
    gMap.init(&gHost, kFs);
    Out o = one(0, "s \"bd\"");
    MEXPECT(o.ok && o.e.voices == 1, "default voices %u, want 1", o.e.voices);
    o = one(0, "s \"bd\" # voices 3");
    MEXPECT(o.e.voices == 3, "voices 3: %u", o.e.voices);
    o = one(0, "s \"bd\" # voices 7");
    MEXPECT(o.e.voices == 3, "voices 7 clamps to 3: %u", o.e.voices);
    o = one(0, "s \"bd\" # voices 0");
    MEXPECT(o.e.voices == 1, "voices 0 clamps to 1: %u", o.e.voices);
    std::vector<Out> v = mapCode(0, "n \"0 1\" # s \"arpy\" # voices \"2 3\"");
    MEXPECT(v.size() == 2 && v[0].e.voices == 2 && v[1].e.voices == 3, "patterned voices");
}

void testOverflow() {
    gMap.init(&gHost, kFs);
    Out o = one(0, "s \"bd\" # note 0.3 # cutoff 500 # resonance 0.2 # pan 0.1 # begin 0.1 # end 0.9 "
                   "# speed (-1) # attack 0.1 # release 0.2 # shape 0.3 # crush 6 # room 0.5 # delay 0.2");
    MEXPECT(o.ok && o.e.nmods == kMaxMods && gMap.warnings(0).droppedMods == 1, "nmods %d, dropped %u",
            o.e.nmods, gMap.warnings(0).droppedMods);
    bool ordered = true;
    for (int i = 1; i < o.e.nmods; i++) ordered &= o.e.modId[i - 1] < o.e.modId[i];
    MEXPECT(ordered, "mods not in priority order");
    // priority: fine tune, filter, pan, begin, end, reverse, resonance, release, attack, overdrive kept;
    // bit depth, reverb, delay dropped
    MEXPECT(o.mod(TMod::FineTune) >= 0 && o.mod(TMod::Overdrive) >= 0 && o.mod(TMod::BitDepth) < 0 &&
                o.mod(TMod::Delay) < 0,
            "kept the wrong overrides");
}

void testMidi() {
    gMap.init(&gHost, kFs);
    std::vector<Out> v = mapCode(8, "n \"0 7\" # s \"midi\"");
    MEXPECT(v.size() == 2 && v[0].ok && v[0].e.chan == 0 && v[0].e.note == 60 && v[1].e.note == 67 &&
                v[0].e.vel == 127 && v[0].e.dur == (uint32_t)(kSpc / 2),
            "d9 basic (velocity 1 = 127)");
    Out o = one(11, "note 3 # midichan 9 # velocity 0.5 # legato 0.5");
    MEXPECT(o.ok && o.e.chan == 9 && o.e.note == 63 && o.e.vel == 64 && o.e.dur == (uint32_t)(kSpc / 2),
            "d12: chan %d note %d vel %d dur %u", o.e.chan, o.e.note, o.e.vel, o.e.dur);
    o = one(9, "n 0 # ccn 7 # ccv 64 # midibend 100");
    MEXPECT(o.e.chan == 1 && o.mod(TMod::Cc) == (7 << 8 | 64) && o.mod(TMod::Bend) == 8292, "cc / bend");
    o = one(8, "n 0 # progNum 5 # miditouch 90");
    MEXPECT(o.mod(TMod::Program) == 5 && o.mod(TMod::Touch) == 90, "program / aftertouch");
    // no n / note but MIDI controls: those messages only (no note, no noteOff)
    o = one(8, "ccv \"64\" # ccn 74");
    MEXPECT(o.ok && o.e.kind == EntryKind::Control && o.e.dur == 0 && o.mod(TMod::Cc) == (74 << 8 | 64),
            "CC only: kind %d dur %u", (int)o.e.kind, o.e.dur);
    o = one(8, "midibend 100");
    MEXPECT(o.ok && o.e.kind == EntryKind::Control && o.mod(TMod::Bend) == 8292, "bend only");
    o = one(8, "s \"midi\"");
    MEXPECT(o.ok && o.e.kind == EntryKind::Note && o.e.note == 60, "no n and no controls: note 60 (n 0)");
    o = one(8, "n 0 # ccn 7 # ccv 64");
    MEXPECT(o.ok && o.e.kind == EntryKind::Note && o.mod(TMod::Cc) == (7 << 8 | 64), "a note with a CC: both");
    o = one(8, "n 0 # ccn 7");
    MEXPECT(o.mod(TMod::Cc) < 0, "ccn without ccv");
    o = one(8, "n 0 # gain 2");
    MEXPECT(o.e.vel == 127, "midi vel clamp: %d", o.e.vel);

    // MIDI identities: `s` names a device and sets its channel; midichan wins
    static IdentitySet ids;
    ids.clear();
    IdentError ie;
    const char* td3 = "name td3\nchannel 2\n";
    const char* mono = "name mono\ntype mono\nchannel 3 4\n";
    MEXPECT(ids.load(td3, (int)strlen(td3), ie) && ids.load(mono, (int)strlen(mono), ie), "identities: %s", ie.msg);
    o = one(8, "n 0 # s \"td3\"");
    MEXPECT(!o.ok, "no identities set: an s on MIDI skips the event");
    MEXPECT(gMap.warnings(8).unknownName == 1 && !strcmp(gMap.warnings(8).lastUnknown, "td3"), "warned: %s",
            gMap.warnings(8).lastUnknown);
    gMap.setIdentities(&ids);
    o = one(8, "n 0 # s \"td3\"");
    MEXPECT(o.ok && o.e.chan == 1 && o.e.note == 60, "m1 s td3: channel 2 (got %d)", o.e.chan);
    o = one(12, "n 0 # s \"mono\"");
    MEXPECT(o.ok && o.e.chan == 2, "m5 s mono: channel 3, its first (got %d)", o.e.chan);
    o = one(8, "n 0 # s \"td3\" # midichan 9");
    MEXPECT(o.ok && o.e.chan == 9, "midichan wins over the identity (got %d)", o.e.chan);
    o = one(8, "n 0 # midichan 9 # s \"td3\"");
    MEXPECT(o.ok && o.e.chan == 9, "midichan wins in either order (got %d)", o.e.chan);
    o = one(10, "n 0 # s \"midi\"");
    MEXPECT(o.ok && o.e.chan == 2, "s midi: the slot's channel (got %d)", o.e.chan);
    std::vector<Out> v2 = mapCode(8, "n \"0 0\" # s \"<td3 mono>\"");
    MEXPECT(v2.size() == 2 && v2[0].ok && v2[0].e.chan == 1 && v2[1].ok && v2[1].e.chan == 1, "<td3 mono> cycle 0: td3");
    gMap.resetWarnings();
    o = one(8, "n 0 # s \"tb303\"");
    MEXPECT(!o.ok && gMap.warnings(8).unknownName == 1 && !strcmp(gMap.warnings(8).lastUnknown, "tb303"),
            "unknown identity: skipped, warned");
    o = one(8, "ccv 64 # ccn 74 # s \"td3\"");
    MEXPECT(o.ok && o.e.kind == EntryKind::Control && o.e.chan == 1, "CC only, to the identity's channel");

    // named parameters: each identity's names are controls (library.h) that
    // send its CCs; `chan b` ones on its second channel
    const char* tz = "name tanzbar\ntype drum\nchannel 8\ncc bddecay 64\ncc cutoff 20 0 1\n";
    const char* ms = "name mst\ntype mono\nchannel 3 4\ncc wave2 81 chan b\ncc cutoff 16\n";
    MEXPECT(ids.load(tz, (int)strlen(tz), ie) && ids.load(ms, (int)strlen(ms), ie), "param identities: %s", ie.msg);
    MEXPECT(ids.registerParams() == 0, "registered");
    MEXPECT(controlStaticCount() + kMaxUserControls < 255, "every control key fits the engine's uint8 keys");
    const int bd = libFind("bddecay", 7);
    MEXPECT(bd >= libStaticCount() && libIsDeviceParam(bd) && lib(bd).cat == Cat::Control, "bddecay: an extra control");
    const int cut = libFind("cutoff", 6);
    MEXPECT(cut >= 0 && cut < libStaticCount() && libIsDeviceParam(cut), "cutoff: a table control marked as a param");
    MEXPECT(controlKey("bddecay") >= controlStaticCount() && !strcmp(controlDef(controlKey("bddecay")).name, "bddecay"),
            "bddecay has an output key");
    o = one(8, "n 0 # s \"tanzbar\" # bddecay 40");
    MEXPECT(o.ok && o.e.chan == 7 && o.mod(TMod::ParamCc) == (64 << 8 | 40), "bddecay 40 -> CC 64 = 40 on ch 8 (%d)",
            o.mod(TMod::ParamCc));
    o = one(8, "n 0 # s \"tanzbar\" # cutoff 0.5");
    MEXPECT(o.ok && o.mod(TMod::ParamCc) == (20 << 8 | 64), "cutoff 0.5 (0..1) -> CC 20 = 64 (%d)", o.mod(TMod::ParamCc));
    std::vector<Out> pv = mapCode(12, "n 0 # s \"mst\" # wave2 2 # cutoff 100");
    MEXPECT(pv.size() == 1 && pv[0].ok, "mst: one note");
    if (pv.size() == 1) {
        const Entry& x = pv[0].e;
        int chanB = -1, a = -1, b = -1, ib = -1, ic = -1;
        for (int i = 0; i < x.nmods; i++) {
            if (x.modId[i] == (uint8_t)TMod::ChanB) chanB = x.modVal[i], ic = i;
            if (x.modId[i] == (uint8_t)TMod::ParamCc) a = x.modVal[i];
            if (x.modId[i] == (uint8_t)TMod::ParamCcB) b = x.modVal[i], ib = i;
        }
        MEXPECT(x.chan == 2 && chanB == 3 && b == (81 << 8 | 2) && a == (16 << 8 | 100) && ic < ib,
                "mst: cutoff on ch 3, wave2 on ch 4 (chanB %d a %d b %d)", chanB, a, b);
    }
    o = one(8, "n 0 # s \"td3\" # cutoff 0.5");
    MEXPECT(o.ok && o.mod(TMod::ParamCc) < 0, "td3 has no cutoff: nothing sent");
    std::vector<Out> cv = mapCode(8, "bddecay \"10 20\" # s \"tanzbar\"");
    MEXPECT(cv.size() == 2 && cv[0].e.kind == EntryKind::Control && cv[1].mod(TMod::ParamCc) == (64 << 8 | 20),
            "parameters alone: CC messages, no notes");
    // Tracker mode: device parameters on MIDI blocks only; a table control a
    // device names (cutoff) is fine on MIDI blocks now, still sample on d1
    for (const char* code : {"n 0 # bddecay 40", "n 0 # cutoff 0.5"}) {
        std::string text = std::string("m1 $ ") + code + "\nd1 $ s \"bd\" # " + (code + 6) + "\n";
        Error pe, ce, te;
        MEXPECT(parseFile(gProg, text.c_str(), (int)text.size(), pe) && checkProgram(gProg, ce), "%s: %s%s", code, pe.msg,
                ce.msg);
        MEXPECT(trackerCheck(gProg, 8, te), "m1 %s: %s", code, te.msg);
        const bool d1ok = trackerCheck(gProg, 0, te);
        MEXPECT(code[6] == 'c' ? d1ok : (!d1ok && strstr(te.msg, "only works on MIDI blocks")), "d1 %s: %s", code,
                d1ok ? "ok" : te.msg);
    }
    // drum: a drum machine's sound names -> its note numbers
    const char* db = "name dbi\ntype drum\nchannel 10\ndrum bd 36\ndrum sn 38\n";
    MEXPECT(ids.load(db, (int)strlen(db), ie), "drum identity: %s", ie.msg);
    std::vector<Out> dv = mapCode(9, "drum \"bd sn bd:2\" # s \"dbi\"");
    MEXPECT(dv.size() == 3 && dv[0].ok && dv[0].e.chan == 9 && dv[0].e.note == 36 && dv[1].e.note == 38 &&
                dv[2].e.note == 38,
            "drum bd sn bd:2 -> 36 38 38 on ch 10");
    o = one(9, "drum \"bd\" # s \"dbi\" # velocity 0.5 # n 1");
    MEXPECT(o.ok && o.e.note == 37 && o.e.vel == 64, "drum + n offset, velocity (%d %d)", o.e.note, o.e.vel);
    gMap.resetWarnings();
    o = one(9, "drum \"cp\" # s \"dbi\"");
    MEXPECT(!o.ok && gMap.warnings(9).unknownDrum == 1 && !strcmp(gMap.warnings(9).lastUnknown, "cp"), "unknown drum");
    o = one(9, "drum \"bd\" # s \"td3\"");
    MEXPECT(!o.ok && gMap.warnings(9).unknownDrum == 2, "drum on a device that isn't a drum machine: skipped");
    o = one(9, "drum \"bd\"");
    MEXPECT(!o.ok && gMap.warnings(9).unknownDrum == 3, "drum without a device: skipped");
    o = one(9, "n 0 # s \"dbi\"");
    MEXPECT(o.ok && o.e.note == 60, "n on a drum machine: the raw note");
    // a stack of drum voices sharing one device (drum sequencing)
    std::vector<Out> sv = mapCode(9, "stack [drum \"bd*2\", drum \"~ sn\" # velocity 0.5] # s \"dbi\"");
    int bds = 0, sns = 0;
    for (const Out& x : sv) {
        if (x.ok && x.e.chan == 9 && x.e.note == 36 && x.e.vel == 127) bds++;
        if (x.ok && x.e.chan == 9 && x.e.note == 38 && x.e.vel == 64) sns++;
    }
    MEXPECT(sv.size() == 3 && bds == 2 && sns == 1, "stack of drum voices: %zu notes, %d bd, %d sn", sv.size(), bds, sns);
    {
        const char* text = "m2 $ drum \"bd\" # s \"dbi\"\nd1 $ s \"bd\" # drum \"bd\"\n";
        Error pe, ce, te;
        MEXPECT(parseFile(gProg, text, (int)strlen(text), pe) && checkProgram(gProg, ce), "drum parses: %s%s", pe.msg,
                ce.msg);
        MEXPECT(trackerCheck(gProg, 9, te), "drum on m2: %s", te.msg);
        MEXPECT(!trackerCheck(gProg, 0, te) && strstr(te.msg, "only works on MIDI"), "drum on d1: %s", te.msg);
    }
    // two-channel devices (split.h): n1 / n2 halves with their own rhythm;
    // the second half on the second channel, notes only
    {
        const char* code = "m5 $ n1 \"0 3 5\" # n2 \"0 7\" # s \"mst\" # cutoff 10\n";
        Error pe, ce;
        MEXPECT(parseFile(gProg, code, (int)strlen(code), pe) && checkProgram(gProg, ce), "n1 / n2 parse: %s%s", pe.msg,
                ce.msg);
        const uint16_t blk = gProg.block[12];
        const uint16_t root = gProg.at(blk).first;
        Error te;
        MEXPECT(trackerCheck(gProg, 12, te), "n1 / n2 pass Tracker mode: %s", te.msg);
        // highlights: the edit block's steps line up with the live copy's
        // (the device maps live step k to edit step k)
        static uint16_t editSteps[64], liveSteps[64];
        const int nEdit = liveAtomOrder(gProg, root, editSteps, 64);
        const uint16_t live = gProg.copyTree(gProg, root);
        const uint16_t liveSplit = splitTwoChannel(gProg, live);
        const int nLive = atomOrder(gProg, liveSplit, liveSteps, 64);
        bool same = nEdit == nLive && nEdit > 6;
        for (int k = 0; same && k < nEdit; k++)
            same = gProg.at(editSteps[k]).kind == gProg.at(liveSteps[k]).kind &&
                   gProg.at(editSteps[k]).a == gProg.at(liveSteps[k]).a;
        MEXPECT(same, "split steps line up: edit %d, live %d", nEdit, nLive);
        gProg.freeTree(liveSplit);
        gProg.at(blk).first = 0;
        const uint16_t split = splitTwoChannel(gProg, root);
        MEXPECT(split && split != root, "split");
        gProg.appendChild(blk, split);
        char buf[256];
        Renderer r(buf, sizeof buf);
        r.expr(gProg, split);
        MEXPECT(!strcmp(buf, "stack [n1 \"0 3 5\" # s \"mst\" # cutoff 10, n2 \"0 7\" # s \"mst\" # cutoff 10]"),
                "split tree: %s", buf);
        Error qe;
        const int ne = queryPattern(gProg, split, Arc{Q{0, 1}, Q{1, 1}}, gEv, 256, qe);
        int a = 0, b = 0, aCc = 0, bCc = 0;
        for (int i = 0; i < ne; i++) {
            Entry x;
            memset(&x, 0, sizeof x);
            const Q len = gEv[i].whole.e - gEv[i].whole.s;
            if (!gMap.map(gProg, 12, gEv[i], kSpc, (float)len.n / (float)len.d * kSpc, x)) continue;
            bool cc = false;
            for (int k = 0; k < x.nmods; k++) cc = cc || x.modId[k] == (uint8_t)TMod::ParamCc;
            if (x.chan == 2 && (x.note == 60 || x.note == 63 || x.note == 65)) a++, aCc += cc;
            if (x.chan == 3 && (x.note == 60 || x.note == 67)) b++, bCc += cc;
        }
        MEXPECT(ne == 5 && a == 3 && b == 2 && aCc == 3 && bCc == 0,
                "n1: 3 notes on ch 3 with the CC, n2: 2 notes on ch 4 without (%d events, a %d b %d, CCs %d %d)", ne, a, b,
                aCc, bCc);
        gMap.resetWarnings();
        o = one(8, "n2 \"0\" # s \"td3\"");
        MEXPECT(!o.ok && gMap.warnings(8).noSecondChannel == 1, "n2 on a one-channel device: skipped, warned");
        o = one(12, "n1 \"2\" # s \"mst\"");
        MEXPECT(o.ok && o.e.chan == 2 && o.e.note == 62, "n1 alone: the first half (n)");
        // what can't be split is refused by Tracker mode
        for (const char* bad : {"m5 $ n2 \"0\"\n", "m5 $ n \"0\" # s \"mst\" # (fast 2 $ n2 \"1\")\n"}) {
            Error be, bc, bt;
            MEXPECT(parseFile(gProg, bad, (int)strlen(bad), be) && checkProgram(gProg, bc), "%s: %s%s", bad, be.msg, bc.msg);
            MEXPECT(!trackerCheck(gProg, 12, bt) && strstr(bt.msg, "n1 / n2"), "%s refused: %s", bad, bt.msg);
        }
        // stack voices split too
        const char* sv = "m5 $ stack [n1 \"0\", n2 \"7*2\"] # s \"mst\"\n";
        Error se, sc, st;
        MEXPECT(parseFile(gProg, sv, (int)strlen(sv), se) && checkProgram(gProg, sc) && trackerCheck(gProg, 12, st),
                "stack voices: %s%s%s", se.msg, sc.msg, st.msg);
        uint16_t sb = gProg.block[12], sr = gProg.at(sb).first;
        gProg.at(sb).first = 0;
        const uint16_t ss = splitTwoChannel(gProg, sr);
        gProg.appendChild(sb, ss);
        Renderer r2(buf, sizeof buf);
        r2.expr(gProg, ss);
        MEXPECT(!strcmp(buf, "stack [stack [n1 \"0\"] # s \"mst\", stack [n2 \"7*2\"] # s \"mst\"]"), "stack split: %s",
                buf);
    }
    libClearDeviceParams();
    MEXPECT(libFind("bddecay", 7) < 0 && libCount() == libStaticCount(), "cleared");
    gMap.setIdentities(nullptr);
}

// Acid lines (docs/tidal_acid.md): oct, acc, slid, time on MIDI slots.
void testAcid() {
    gMap.init(&gHost, kFs);
    std::vector<Out> v = mapCode(8, "note \"0 0 0\" # oct \"0 1 2\"");
    MEXPECT(v.size() == 3 && v[0].e.note == 48 && v[1].e.note == 60 && v[2].e.note == 72, "oct 0 / 1 / 2 = -12 / 0 / +12");
    Out o = one(8, "n 0 # oct 3");
    MEXPECT(o.e.note == 84, "oct 3 = +24: %d", o.e.note);
    o = one(8, "n 0 # oct 1");
    MEXPECT(o.e.vel == kAcidVelocity && o.e.voices == 0, "acid line, no velocity: %d (flags %d)", o.e.vel, o.e.voices);
    o = one(8, "n 0 # acc \"1\"");
    MEXPECT(o.e.vel == kAccentVelocity, "accent: %d", o.e.vel);
    o = one(8, "n 0 # velocity 0.3 # acc \"t\"");
    MEXPECT(o.e.vel == kAccentVelocity, "accent overrides velocity: %d", o.e.vel);
    o = one(8, "n 0 # velocity 0.5 # acc \"0\"");
    MEXPECT(o.e.vel == 64, "no accent keeps the velocity: %d", o.e.vel);
    o = one(8, "n 0");
    MEXPECT(o.e.vel == 127 && o.e.voices == 0, "plain MIDI line unchanged: vel %d flags %d", o.e.vel, o.e.voices);
    o = one(8, "n 0 # slid \"1\"");
    MEXPECT(o.e.voices == kEntrySlide && o.e.kind == EntryKind::Note, "slide flag: %d", o.e.voices);
    o = one(8, "n 0 # legato 0.5 # slid \"1\"");
    MEXPECT(o.e.dur == (uint32_t)kSpc, "a slide holds its whole step: %u", (unsigned)o.e.dur);
    o = one(8, "n 0 # legato 0.5 # slid \"0\"");
    MEXPECT(o.e.dur == (uint32_t)(kSpc / 2), "without a slide, legato counts: %u", (unsigned)o.e.dur);
    o = one(8, "n 0 # legato 1.5 # slid \"1\"");
    MEXPECT(o.e.dur == (uint32_t)(kSpc * 1.5f), "a longer legato stays: %u", (unsigned)o.e.dur);
    o = one(8, "n 0 # time \"0\" # slid \"t\"");
    MEXPECT(o.e.voices == (kEntrySlide | kEntryTie), "tie + slide flags: %d", o.e.voices);
    o = one(8, "n 0 # time \"1\"");
    MEXPECT(o.e.voices == 0 && o.e.vel == kAcidVelocity, "time 1 = a note: flags %d", o.e.voices);
    v = mapCode(8, "time \"1 0 ~ 1\" # note \"{0 3 7}%4\"");
    MEXPECT(v.size() == 3 && v[0].e.note == 60 && v[1].e.voices == kEntryTie && v[1].e.note == 63 &&
                v[2].e.note == 60 && v[0].e.dur == (uint32_t)(kSpc / 4),
            "time first: %zu events", v.size());
}

// The scheduler carries the 48-byte entries through unchanged.
struct RecVoice : Voice {
    std::vector<Entry> on;
    std::vector<std::pair<int, int>> off;  // chan, note
    uint16_t noteOn(int, const Entry& e, uint32_t) override {
        on.push_back(e);
        return 0;
    }
    void noteOff(int, uint8_t chan, uint8_t note, uint8_t, uint16_t) override { off.push_back({chan, note}); }
    void allOff() override {}
};
Entry gStorage[Scheduler::kStorageEntries];
Event gBuf[256];
Program gLive;
Scheduler gS;

void testThroughScheduler() {
    gMap.init(&gHost, kFs);
    gLive.clear();
    gS.init(&gLive, gBuf, 256, &gMap, gStorage);
    const char* text = "d1 $ s \"bd sd\" # cutoff 1000 # pan \"0 1\" # crush 6\n";
    Error e, ce;
    gProg.clear();
    if (!parseFile(gProg, text, (int)strlen(text), e) || !checkProgram(gProg, ce)) {
        MEXPECT(false, "parse");
        return;
    }
    Error err;
    gS.evaluate(gProg, 0, err);
    RecVoice voice;
    for (int b = 0; b < 2000; b++) {  // ~5.8 s at the default cps 0.575
        if (b % 8 == 0) gS.update();
        gS.tick(voice);
    }
    bool ok = voice.on.size() >= 4;
    for (size_t i = 0; i < voice.on.size() && ok; i++) {
        const Entry& x = voice.on[i];
        Out o{true, x};
        ok = x.chan == (i % 2 ? 1 : 0) && o.mod(TMod::CutoffLP) == cutoffRef(1000) &&
             o.mod(TMod::Pan) == (i % 2 ? 100 : 0) && o.mod(TMod::BitDepth) == 6;
    }
    MEXPECT(ok, "entries through the scheduler: %zu notes", voice.on.size());

    // MIDI noteOffs go to the channel their noteOn used (midichan varies)
    gLive.clear();
    gS.init(&gLive, gBuf, 256, &gMap, gStorage);
    const char* midi = "d9 $ n \"0 1\" # midichan \"1 5\" # legato 0.5\n";
    gProg.clear();
    if (!parseFile(gProg, midi, (int)strlen(midi), e) || !checkProgram(gProg, ce)) {
        MEXPECT(false, "parse midi");
        return;
    }
    gS.evaluate(gProg, 8, err);
    RecVoice mv;
    for (int b = 0; b < 2000; b++) {
        if (b % 8 == 0) gS.update();
        gS.tick(mv);
    }
    bool chans = mv.off.size() >= 4;
    for (const auto& o : mv.off) chans &= (o.second == 60 && o.first == 1) || (o.second == 61 && o.first == 5);
    MEXPECT(chans, "MIDI noteOff channels: %zu offs", mv.off.size());
}

// Tracker mode: which functions / controls the device takes, per slot kind.
void testTrackerCheck() {
    // every library control has an explicit rule (a new control must decide)
    for (int id = 0; id < libCount(); id++) {
        if (lib(id).cat != Cat::Control) continue;
        const char* a = trackerLibIssue(id, 0);
        const char* b = trackerLibIssue(id, 8);
        bool unmapped = (a && !strcmp(a, "isn't mapped on the Tracker")) || (b && !strcmp(b, "isn't mapped on the Tracker"));
        MEXPECT(!unmapped, "control '%s' has no Tracker rule", lib(id).name);
        MEXPECT(!a || !b || strstr(a, "isn't available"), "control '%s' works on no slot kind", lib(id).name);
    }
    struct C {
        int slot;
        const char* code;
        const char* err;  // nullptr = fine
    } cases[] = {
        {0, "s \"bd*2\" # cutoff 300 # pan sine # speed 2 # legato 0.5", nullptr},
        {0, "every 2 (# crush 4) $ n \"0 3\" # s \"arpy\" # lpf 800 # lpq 0.2", nullptr},
        {8, "n \"0 7\" # velocity 0.8 # midichan 3 # ccn 74 # ccv sine # legato 0.9", nullptr},
        {8, "n \"0\" # cutoff 300", "tracker mode: 'cutoff' has no effect on MIDI slots (m1-m8)"},
        {8, "n \"0\" |* speed 2", "tracker mode: 'speed' has no effect on MIDI slots (m1-m8)"},
        {9, "n \"0\" # s \"td3\"", nullptr},  // s on MIDI: an identity (mapping skips unknown ones)
        {0, "s \"bd\" # midichan 2", "tracker mode: 'midichan' only works on MIDI slots (m1-m8)"},
        {2, "n \"c'maj\" # s \"arpy\" # voices 3", nullptr},
        {8, "n \"0\" # voices 3", "tracker mode: 'voices' has no effect on MIDI slots (m1-m8)"},
        {8, "time \"1 0 ~ 1\" # note \"c2 ef2\" # oct 2 # acc \"t f\" # slid \"0 1\"", nullptr},
        {0, "s \"bd\" # acc \"1\"", "tracker mode: 'acc' only works on MIDI slots (m1-m8)"},
        {1, "s \"bd\" # slid \"1\"", "tracker mode: 'slid' only works on MIDI slots (m1-m8)"},
        {2, "s \"bd\" # oct 2", "tracker mode: 'oct' only works on MIDI slots (m1-m8)"},
        {3, "s \"bd\" # time \"1 0\"", "tracker mode: 'time' only works on MIDI slots (m1-m8)"},
        {0, "s \"bd\" # orbit 1", "tracker mode: 'orbit' isn't available on the Tracker (one effects bus)"},
        {3, "s \"bd\" # unit \"c\"", "tracker mode: 'unit' isn't available on the Tracker (no cycle-relative speed)"},
        {0, "chop 4 $ s \"break\"", "tracker mode: 'chop' isn't available on the Tracker"},
    };
    for (const C& c : cases) {
        std::string text = "d" + std::to_string(c.slot + 1) + " $ " + c.code + "\n";
        Error e, ce;
        gProg.clear();
        if (!parseFile(gProg, text.c_str(), (int)text.size(), e) || !checkProgram(gProg, ce)) {
            MEXPECT(false, "%s: %s%s", c.code, e.msg, ce.msg);
            continue;
        }
        Error te;
        bool ok = trackerCheck(gProg, c.slot, te);
        if (!c.err) {
            MEXPECT(ok, "%s: %s", c.code, te.msg);
        } else {
            MEXPECT(!ok && !strcmp(te.msg, c.err), "%s: got '%s'", c.code, ok ? "(ok)" : te.msg);
            MEXPECT(ok || (te.node && gProg.at(te.node).kind == Kind::Fn), "%s: error node not the function",
                    c.code);
        }
    }
    // a wide block (long sequence) is no problem
    std::string wide = "d1 $ s \"";  // kMaxSeqSteps steps: more children than any fixed stack would hold
    for (int i = 0; i < kMaxSeqSteps; i++) wide += "bd ";
    wide += "\" # pan 0.5\n";
    Error e, ce, te;
    gProg.clear();
    bool parsed = parseFile(gProg, wide.c_str(), (int)wide.size(), e) && checkProgram(gProg, ce);
    MEXPECT(parsed && trackerCheck(gProg, 0, te), "wide block: %s%s%s", e.msg, ce.msg, te.msg);
}

}  // namespace

void testMapping(int& pass, int& fail) {
    gPassP = &pass;
    gFailP = &fail;
    int f0 = fail;
    testInstruments();
    testPitchAndVolume();
    testEffects();
    testLengths();
    testVoices();
    testOverflow();
    testMidi();
    testAcid();
    testThroughScheduler();
    testTrackerCheck();
    printf("mapping: %s\n", fail == f0 ? "ok" : "FAILED");
}
