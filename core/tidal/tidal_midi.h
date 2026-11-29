// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// MIDI identities on the device (docs/tidal_midi_identities.md): the files
// in <project folder>/Midi/*.txt, read when a project loads, kept in SDRAM.
#pragma once

class Platform;
namespace tc {
class IdentitySet;
}

#ifdef TIDAL_EDITOR
// The project's identities (empty until the first load).
const tc::IdentitySet& tidalIdentities();
// Read <projectDir>/Midi/*.txt again (projectDir nullptr: none, e.g. a new
// project). Files with errors are skipped; the first error goes to `msg`
// (empty when all loaded). Returns how many identities loaded.
int tidalIdentitiesLoad(Platform* platform, const char* projectDir, char* msg, int cap);
// One line for the status screen: "MIDI identities: mb33 td3 ..." or why none.
int tidalIdentitiesStatus(char* buf, int cap);
#endif
