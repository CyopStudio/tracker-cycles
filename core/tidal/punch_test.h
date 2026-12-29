// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Test image for two 1.2 designs, the normal editor plus one screen mode
// (only with -DTIDAL_PUNCH_TEST, Original Tracker; core/tidal/README.md):
//  - punch-ins: how fast can a move (ply 4, rev ...) take hold while the
//    music plays, with the 250 ms queue thrown away and refilled;
//  - sample memory: can samples load from the card and move to another
//    place in memory in the background without disturbing the music.
#pragma once

class Platform;

#if defined(TIDAL_PUNCH_TEST) && !defined(PLATFORM_IMX) && defined(TIDAL_EDITOR)
#define TC_PUNCH_TEST 1
void punchTestUpdate(Platform* platform);  // main loop, after the editor's update
// The editor's view: Perform opens / closes the mode; while it is open the
// screen buttons are the test's (key 0..7), and the info box its two lines.
void punchTestToggle();
bool punchTestOpen();
void punchTestKey(int key, bool pressed);
const char* punchTestLabel(int key);
const char* punchTestLine(int line);  // 0, 1
#else
inline void punchTestUpdate(Platform*) {}
#endif
