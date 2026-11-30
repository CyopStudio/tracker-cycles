// Host tests: phase 7 storage format and preset-load timing (core/polix/store).
#include <cstring>
#include <string>
#include <vector>

#include "../engine/polix_pitch.h"
#include "../store/polix_store.h"
#include "test_util.h"

using namespace polix;

namespace
{

void testFormat()
{
    Preset p;
    p.panel.slider[3] = 777;
    p.track[1].stage[5].velocity = 33;
    p.lane[6].dest = Dest::Swing;
    p.ctrl[1].value = 12;
    p.loopy.pulses = 9;
    std::vector<uint8_t> buf(kPresetFileSize);
    CHECK(encodePreset(p, buf.data()) == kPresetFileSize, "preset file size");
    Preset q;
    CHECK(decodePreset(buf.data(), buf.size(), q), "preset round trip decodes");
    CHECK(std::memcmp(&p, &q, sizeof p) == 0, "preset round trip is exact");

    Preset untouched;
    untouched.root = 5;
    std::vector<uint8_t> bad = buf;
    bad[sizeof(FileHeader) + 40] ^= 0x55;
    CHECK(!decodePreset(bad.data(), bad.size(), untouched) && untouched.root == 5, "corrupt payload rejected");
    CHECK(!decodePreset(buf.data(), buf.size() - 1, untouched), "short file rejected");
    bad = buf;
    bad[5] = kFormatVersion + 1;
    CHECK(!decodePreset(bad.data(), bad.size(), untouched), "other format version rejected");

    LiveState live;
    live.preset = p;
    live.settings.queuePulses = 64;
    live.settings.userScale[3].mask = 0x0AB5;
    live.slot = 42;
    live.sequence = 7;
    std::vector<uint8_t> lb(kLiveFileSize);
    encodeLive(live, lb.data());
    LiveState back;
    CHECK(decodeLive(lb.data(), lb.size(), back) && back.slot == 42 && back.sequence == 7 &&
            back.settings.queuePulses == 64 && back.settings.userScale[3].mask == 0x0AB5 &&
            back.preset.panel.slider[3] == 777,
          "live state round trip");
    CHECK(!decodePreset(lb.data(), lb.size(), untouched), "a live file is not a preset");
}

void testSanitize()
{
    Preset p;
    std::memset(static_cast<void*>(&p), 0xEE, sizeof p); // garbage everywhere
    sanitize(p);
    bool ok = static_cast<int>(p.track[0].order) < static_cast<int>(Order::Count) && p.track[1].stages <= 8 &&
              p.track[0].stages >= 1 && static_cast<int>(p.lane[7].dest) < static_cast<int>(Dest::Count) &&
              static_cast<int>(p.panel.gateType[2]) < 4 && p.panel.pulseCount[0] <= 8 && p.panel.slider[1] <= kSliderMax &&
              static_cast<int>(p.ctrl[0].param) < static_cast<int>(CtrlParam::Count) &&
              static_cast<int>(p.out[1].type) < static_cast<int>(OutType::Count) && p.out[1].source < 8 &&
              p.track[0].stage[4].ratchets >= 1 && p.track[0].stage[4].ratchets <= 8 && p.track[1].clockDiv >= 1;
    CHECK(ok, "sanitize clamps every index and enum");
    GlobalSettings g;
    std::memset(static_cast<void*>(&g), 0xEE, sizeof g);
    sanitize(g);
    CHECK(g.loadDelay <= 2 && g.queuePulses <= 4096 && g.bottomPitch <= 11 && g.lockedUserScale <= 99 &&
            g.userScale[0].mask <= 0x0FFF && g.userScale[0].root <= 11,
          "sanitize global settings");
}

void testNamesAndTiming()
{
    char n[16];
    presetFileName(0, n, sizeof n);
    CHECK_EQ_STR(n, "P11.plx", "first slot name");
    presetFileName(63, n, sizeof n);
    CHECK_EQ_STR(n, "P88.plx", "last slot name");
    presetFileName(20, n, sizeof n);
    CHECK_EQ_STR(n, "P35.plx", "bank 3 slot 5");

    const LoadDelay I = LoadDelay::Instant, Q = LoadDelay::QueuePulses, T = LoadDelay::TotalPulses;
    CHECK(loadDue(I, 16, 0, 5, false, true), "instant loads on the next pulse");
    CHECK(loadDue(Q, 16, 0, 5, false, false), "stopped: queued loads happen at once");
    CHECK(!loadDue(Q, 32, 0, 31, false, true) && loadDue(Q, 32, 0, 32, false, true) && loadDue(Q, 32, 0, 96, false, true),
          "queue pulses: multiples of 32 since the reset (p.110)");
    CHECK(!loadDue(Q, 0, 0, 64, false, true) && loadDue(Q, 0, 0, 64, true, true), "queue '--': only on a manual reset");
    CHECK(!loadDue(T, 16, 48, 32, false, true) && loadDue(T, 16, 48, 48, false, true), "total pulses: at the resync");
    CHECK(loadDue(T, 16, 0, 32, false, true) && !loadDue(T, 16, 0, 33, false, true),
          "total pulses '--' falls back to queue pulses (p.111)");
}

void testChains()
{
    Chain c;
    int sel = 0;
    sel = chainTap(c, sel, 3, false);  // append 1-4
    sel = chainTap(c, sel, 3, true);   // same again: repeat
    sel = chainTap(c, sel, 3, true);
    sel = chainTap(c, sel, 10, false); // append 2-3
    CHECK(c.length == 2 && c.link[0].preset == 3 && c.link[0].repeats == 3 && c.link[1].preset == 10 && sel == 2,
          "quick chain: taps append, the same preset again adds repeats");
    chainTap(c, 0, 7, false);
    CHECK(c.link[0].preset == 7 && c.length == 2, "tap on a link sets its preset");
    c.link[1].mutes = 0x5;
    sel = chainTap(c, 2, 1, false);
    CHECK(c.link[2].mutes == 0x5, "new link inherits the mutes");
    ChainLink e;
    CHECK(chainInsert(c, 1, e) && c.length == 4 && c.link[1].preset == -1 && c.link[2].preset == 10, "insert");
    CHECK(chainNext(c, 0) == 2 && chainNext(c, 3) == 0 && chainNext(c, -1) == 0, "next skips empty links and wraps");
    chainDelete(c, 1);
    CHECK(c.length == 3 && c.link[1].preset == 10, "delete");
    for (int i = 0; i < 40; i++)
        chainInsert(c, 0, e);
    CHECK(c.length == kChainLinks, "chain is capped at 32 links");

    ChainLink l;
    l.repeats = 4;
    CHECK(chainLinkPulses(l, 32, 16) == 128 && chainLinkPulses(l, 0, 16) == 64 && chainLinkPulses(l, 0, 0) == 0,
          "link length: total pulses x repeats, queue pulses fallback, hold (p.172)");

    Chain d;
    std::vector<uint8_t> buf(kChainFileSize);
    encodeChain(c, buf.data());
    CHECK(decodeChain(buf.data(), buf.size(), d) && std::memcmp(&d, &c, sizeof c) == 0, "chain round trip");
    Chain empty;
    CHECK(chainNext(empty, -1) == -1, "empty chain has no next link");
    char n[12];
    chainFileName(7, n, sizeof n);
    CHECK_EQ_STR(n, "C8.plx", "chain file name");
}

} // namespace

void runStoreTests()
{
    testChains();
    testFormat();
    testSanitize();
    testNamesAndTiming();
}
