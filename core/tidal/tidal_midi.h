// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// MIDI identities on the device (docs/tidal_midi_identities.md): the shared
// rig in /Tidal/Midi/*.txt and the project's own <project folder>/Midi/*.txt
// (a name in both: the project's), read when a project loads, kept in SDRAM.
#pragma once
#include <stdint.h>

class Platform;
namespace tc {
class IdentitySet;
}

#ifdef TIDAL_EDITOR
// The project's identities (empty until the first load).
const tc::IdentitySet& tidalIdentities();
// Read /Tidal/Midi/*.txt, then <projectDir>/Midi/*.txt (projectDir nullptr:
// only the shared ones, e.g. a new project); a project file replaces the
// shared identity of its name. Files with errors are skipped (a broken
// project file leaves the shared one); the first error goes to `msg`
// (empty when all loaded). Returns how many identities loaded.
int tidalIdentitiesLoad(Platform* platform, const char* projectDir, char* msg, int cap);
// Config > MIDI devices: device i's name (nullptr past the last one), the
// device on a channel (0-based; -1 none) and putting one there. The channels
// are written to /Tidal/Channels.txt by ...Update(), called when the main loop
// has time for the card. False: it couldn't be written.
const char* tidalDeviceName(int i);
int tidalDeviceOnChannel(int ch);
void tidalDeviceSetChannel(int ch, int i);
bool tidalDeviceChannelsUpdate(Platform* platform, char* msg, int cap);
// One line for the status screen: "MIDI identities: mb33 td3 ..." or why none.
int tidalIdentitiesStatus(char* buf, int cap);
#endif
