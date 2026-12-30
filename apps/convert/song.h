// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The text side of the converter: a .tidal file written for GHCi, cut into
// statements the way an editor would send them, and the bits of Haskell the
// engine doesn't read put in words it does.
#pragma once
#include <string>
#include <vector>

namespace conv {

struct Statement {
    enum Kind { Block, Cps, Let, Command, Unknown } kind = Unknown;
    int line = 0;          // in the file, from 1
    int slot = 0;          // Block: 1..16
    std::string launch;    // Block: "jumpMod 3 16" -> "jumpMod" with cycles, "" = at once
    int cycles = 0;
    std::string body;      // Block: the pattern; Cps: the expression; Let: all of it
    std::string comment;   // the comment lines right above
    std::string text;      // as written
    int scene = 0;         // 0: on its own; 1..: the `do` block it is in
    std::string why;       // Unknown: what's wrong with it
};

std::vector<Statement> splitSong(const std::string& text);

// Rewrites in a block's pattern, each noted in `notes`:
//   every N (const X) Y, every' N O (const X) Y -> sew "<...>" X Y
//   pF / pI / pS "name" -> name
//   off "q" ... (Tidal's time letters) -> 0.25
//   'i, 'o, 'd chord modifiers -> the chord's notes
std::string rewriteText(const std::string& body, std::vector<std::string>& notes);

// Names in the code outside of strings, in order
std::vector<std::string> namesIn(const std::string& body);

}  // namespace conv
