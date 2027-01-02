// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The talk with a TrackerHead box (docs/tidal_box.md).
#include <stdio.h>
#include <string.h>

#include <string>

#include "box_link.h"

using namespace tc;

#define EXPECT(cond)                                            \
    do {                                                        \
        if (cond) {                                             \
            pass++;                                             \
        } else {                                                \
            fail++;                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                       \
    } while (0)

static std::string sent(BoxLink& b, uint32_t ms) {
    uint8_t out[BoxLink::kMaxSend];
    return std::string((char*)out, (size_t)b.send(out, ms));
}

static void answer(BoxLink& b, const std::string& body, uint32_t ms) {
    const std::string m = "\xF0\x7DTH" + body + "\xF7";
    b.receive((const uint8_t*)m.data(), m.size(), ms);
}

void testBoxLink(int& pass, int& fail) {
    BoxLink b;
    const std::string ask = "\xF0\x7DTH\x01\xF7";
    const std::string status("\x41\x01" "0.4.0\0connected\0Home\0none\0", 28);
    EXPECT(sent(b, 1000).empty());  // never by itself
    b.command(kBoxPowerOff, 1);     // no box: not kept for one that comes later
    b.open(true);
    EXPECT(sent(b, 1000) == ask);
    EXPECT(sent(b, 1400).empty());
    EXPECT(sent(b, 1500) == ask);
    EXPECT(!b.update(1500) && !b.here());

    answer(b, status, 1501);
    EXPECT(b.update(1510) && b.here());
    EXPECT(b.status().flags == kBoxFlagWifi && !strcmp(b.status().version, "0.4.0"));
    EXPECT(!strcmp(b.status().keyboard, "connected") && !strcmp(b.status().network, "Home"));
    EXPECT(!strcmp(b.status().controllers, "none"));
    answer(b, status, 1600);
    EXPECT(!b.update(1610));  // the same again

    b.command(kBoxWifi, 0);
    EXPECT(sent(b, 1620) == std::string("\xF0\x7DTH\x02\x01\x00\xF7", 8));
    EXPECT(sent(b, 1621).empty());
    EXPECT(sent(b, 1670) == ask);  // soon after, what came of it

    // other messages, cut ones and long texts
    answer(b, "\x41", 1700);
    answer(b, "\x42\x00", 1700);
    b.receive((const uint8_t*)"\xF0\x7E\x00\x06\x01\xF7\x00", 6, 1700);
    EXPECT(!b.update(1700));
    answer(b, std::string("\x41\x00", 2) + std::string(60, 'x'), 1800);
    EXPECT(b.update(1800) && strlen(b.status().version) == BoxStatus::kText - 1);
    EXPECT(!b.status().keyboard[0] && !b.status().network[0]);

    EXPECT(!b.update(3700) && b.here());
    EXPECT(b.update(3800) && !b.here() && !b.status().version[0]);  // gone
    EXPECT(!b.update(3900));
    b.open(false);
    EXPECT(sent(b, 9000).empty());
}
