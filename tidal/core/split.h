// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Two-channel MIDI devices (docs/tidal_midi_identities.md section 4, the
// Mono Station): `n1 "..."` plays on the identity's first channel, `n2
// "..."` on its second, each with its own rhythm. At evaluate the live copy
// of such a block becomes
//     stack [<block without its n2 parts>, <block without its n1 parts>]
// so each half keeps its own structure (`n1 "0 3" # n2 "7"` would otherwise
// give n2 n1's rhythm); the mapper sends events with n2 to the second
// channel. Portable, no heap.
#pragma once
#include <stdint.h>

#include "tree.h"

namespace tc {

// Does the tree at `root` use n2 (so evaluate splits it)?
bool usesN2(const Program& p, uint16_t root);

// Why the tree at `root` can't be split (nullptr: it can, or it has no n2):
// every n1 / n2 must be an operand of an operator (`#`, `|<` ...) or a list
// element (stack voices), and not the whole block.
const char* splitIssue(const Program& p, uint16_t root);

// Split the live copy at `root` (in `live`) as above. Returns the new root
// (the stack), `root` itself if there is nothing to split, or 0 when the
// live program is full (the caller frees `root`). `why` (optional) gets a
// reason when n2 is joined in a way that can't be taken apart (only `#`-
// style operators and list elements can be; the block then plays unsplit:
// one note per event, n1's, on the first channel).
uint16_t splitTwoChannel(Program& live, uint16_t root, const char** why = nullptr);

// The editor-side steps in the order the split live copy lists them
// (atomOrder of the stack): `root`'s steps without those under n2, then
// without those under n1. Returns how many (at most cap).
int splitAtomOrder(const Program& p, uint16_t root, uint16_t* out, int cap);

// The editor block's steps in the order its live copy's atomOrder lists
// them, split or not: splitAtomOrder when splitTwoChannel splits it, else
// atomOrder. (The live copy itself can't tell: its second half still has n2.)
int liveAtomOrder(const Program& p, uint16_t root, uint16_t* out, int cap);

}  // namespace tc
