// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Block templates (1.1, docs/tidal_templates.md): ready-made blocks read from
// Templates.txt, the shared one in /Tidal/ and the project's own (a name in
// both: the project's). Shift+Instrument on an empty slot lists the ones of
// the slot's kind (sample or MIDI); {N} in a template is instrument slot N
// (on a MIDI slot: MIDI identity N), replaced by its name when it is used.
//
//   -- four on the floor
//   d1 $ s "{1}*4" # gain 0.9
//
//   -- drumbrute groove
//   m1 $ stack [drum "bd ~ bd ~",
//     drum "~ sn ~ sn"] # s "drumbrute"
//
// A block's name is the last `--` line above it (earlier ones are comments);
// a blank line or a `--` line ends it.
//
// Portable, no heap: one fixed TemplateSet (~17 KB; the device keeps it in
// SDRAM). No constructor, so it can live in SDRAM: call clear() first.
#pragma once
#include <stdint.h>

#include "fixed.h"

namespace tc {

constexpr int kMaxTemplates = 64;
constexpr int kTemplateNameLen = 31;
constexpr int kTemplateTextBytes = 16384;  // every template's code together

struct TemplateError {
    int line;  // 1-based; 0 = the file as a whole
    char msg[96];
};

class TemplateSet {
public:
    void clear();
    // Parses one Templates.txt and adds its templates. A template with an
    // error is skipped (the others still load); the first error goes to
    // `err` and the result is false. A project's template (`project`) whose
    // name and kind a shared one already has replaces it in its place.
    bool load(const char* text, int len, TemplateError& err, bool project = false);
    int count() const { return n_; }
    const char* name(int i) const { return t_[i].name; }
    bool midi(int i) const { return t_[i].midi; }
    bool fromProject(int i) const { return t_[i].project; }
    // the block's expression (after `dN $`), with its {N} references
    const char* code(int i) const { return text_ + t_[i].off; }

private:
    struct Tpl {
        char name[kTemplateNameLen + 1];
        bool midi, project;
        uint16_t off;  // into text_, 0-terminated
    };
    bool add(const char* name, const char* body, int len, int line, bool project, TemplateError& err);
    Tpl t_[kMaxTemplates];
    char text_[kTemplateTextBytes];
    int n_, used_;
};

// The code with each {N} (1..48) replaced by names[N-1]. False if a slot it
// names is empty or out of range (`missing`: that N) or the code doesn't fit.
bool expandTemplate(const char* code, const char (*names)[16], Text& out, int& missing);

}  // namespace tc
