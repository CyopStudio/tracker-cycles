// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// MIDI identity files (midi_ident.h, docs/tidal_midi_identities.md).
#include "midi_ident.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "library.h"

// once per project load: size over speed on the device (as the editor's
// cold files, tidal/editor/cold.h)
#if defined(__arm__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif

namespace tc {

namespace {

// the controls a MIDI block already uses, and the identity's own keywords
const char* const kReservedNames[] = {
    "s",         "sound",    "n",      "note",    "n1",   "n2",       "drum",     "preset", "velocity",
    "amp",       "gain",     "legato", "sustain", "midichan", "ccn",  "ccv",      "midibend", "miditouch",
    "progNum",   "oct",      "acc",    "slid",    "time",  "voices",  "orbit",    "unit",   "nudge",
    "cps",       "silence",  "hush",   "end",     "cc",    "program", "channel",  "type",   "name",
    "midi",  // `s "midi"`: no identity (the slot's channel), as SuperDirt's MIDI target
};

bool isName(const char* s, int n) {
    if (n < 1 || n > kIdentNameLen || !isalpha((unsigned char)s[0])) return false;
    for (int i = 1; i < n; i++)
        if (!isalnum((unsigned char)s[i]) && s[i] != '_') return false;
    return true;
}

// whole-token number parsers (no trailing junk): [-]digits[.digits]
// (newlib's strtod / strtol would add several KB of flash for this)
bool parseNum(const char* s, float& out) {
    const bool neg = *s == '-';
    if (neg) s++;
    float v = 0, scale = 0;
    int digits = 0;
    for (; *s; s++) {
        if (*s == '.' && scale == 0) scale = 1;
        else if (*s >= '0' && *s <= '9' && digits < 9) {
            v = v * 10 + (float)(*s - '0');
            if (scale) scale *= 10;
            digits++;
        } else return false;
    }
    if (!digits) return false;
    out = (neg ? -v : v) / (scale ? scale : 1);
    return true;
}
bool parseInt(const char* s, int& out) {
    float v;
    if (strchr(s, '.') || !parseNum(s, v)) return false;
    out = (int)v;
    return true;
}

struct Parser {
    IdentError& err;
    explicit Parser(IdentError& e) : err(e) {}
    bool fail(int line, const char* fmt, ...) {
        err.line = line;
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(err.msg, sizeof err.msg, fmt, ap);
        va_end(ap);
        return false;
    }
};

constexpr int kMaxTokens = 8;
constexpr int kMaxLine = 160;

}  // namespace

bool identNameReserved(const char* name) {
    for (const char* r : kReservedNames)
        if (strcmp(r, name) == 0) return true;
    // a Tidal function can't be a parameter; a control can (`cutoff`
    // means the identity's CC on MIDI blocks)
    const int f = libFind(name, (int)strlen(name));
    return f >= 0 && lib(f).cat != Cat::Control;
}

uint8_t identCcValue(const IdentParam& p, float v) {
    float t = p.hi != p.lo ? (v - p.lo) / (p.hi - p.lo) * 127.0f : 0.0f;
    if (!(t >= 0.0f)) t = 0.0f;  // also NaN
    if (t > 127.0f) t = 127.0f;
    return (uint8_t)(t + 0.5f);
}

const IdentParam* Identity::param(const char* n) const {
    for (int i = 0; i < nparams; i++)
        if (strcmp(params[i].name, n) == 0) return &params[i];
    return nullptr;
}
const IdentDrum* Identity::drum(const char* n) const {
    for (int i = 0; i < ndrums; i++)
        if (strcmp(drums[i].name, n) == 0) return &drums[i];
    return nullptr;
}
const IdentPreset* Identity::preset(const char* n) const {
    for (int i = 0; i < npresets; i++)
        if (strcmp(presets[i].name, n) == 0) return &presets[i];
    return nullptr;
}

int IdentitySet::registerParams() const {
    libClearDeviceParams();
    int dropped = 0;
    for (int i = 0; i < n_; i++)
        for (int k = 0; k < id_[i].nparams; k++)
            if (!libAddDeviceParam(id_[i].params[k].name)) dropped++;
    return dropped;
}

const IdentParam* IdentitySet::param(const char* ident, const char* name) const {
    const Identity* id = find(ident);
    return id ? id->param(name) : nullptr;
}

void IdentitySet::clear() {
    n_ = 0;
    nvalues_ = 0;
}

const Identity* IdentitySet::find(const char* name) const {
    for (int i = 0; i < n_; i++)
        if (strcmp(id_[i].name, name) == 0) return &id_[i];
    return nullptr;
}

int IdentitySet::deviceOn(int ch) const {
    int first = -1, second = -1;
    for (int i = n_ - 1; i >= 0; i--) {
        const Identity& id = id_[i];
        if (id.chan[0] == ch) {
            if (strcmp(id.name, onChan_[ch]) == 0) return i;
            first = i;
        } else if (id.nchan == 2 && id.chan[1] == ch) {
            second = i;
        }
    }
    return first >= 0 ? first : second;
}

void IdentitySet::setDevice(int ch, int i) {
    const char* name = i >= 0 ? id_[i].name : "";
    for (auto& c : onChan_)  // it was on another channel: it moves
        if (strcmp(c, name) == 0) c[0] = 0;
    strcpy(onChan_[ch], name);
    applyChannels();
}

void IdentitySet::applyChannels() {
    for (int i = 0; i < n_; i++) {
        Identity& id = id_[i];
        id.chan[0] = id.fileChan[0];
        for (int c = 0; c < 16; c++)
            if (strcmp(onChan_[c], id.name) == 0) id.chan[0] = (uint8_t)c;
        id.chan[1] = (uint8_t)((id.fileChan[1] - id.fileChan[0] + id.chan[0]) & 15);
    }
}

void IdentitySet::readChannels(const char* p) {
    memset(onChan_, 0, sizeof onChan_);
    while (*p) {
        int c = -1;
        if (isdigit((unsigned char)p[0]) && isdigit((unsigned char)p[1]) && p[2] == ' ') {
            c = (p[0] - '0') * 10 + p[1] - '1';
            p += 3;
        }
        int n = 0;
        while (isalnum((unsigned char)p[n]) || p[n] == '_') n++;
        if (c >= 0 && c < 16 && n <= kIdentNameLen) memcpy(onChan_[c], p, (size_t)n);
        while (*p && *p++ != '\n') {}
    }
    applyChannels();
}

int IdentitySet::writeChannels(char* text, int cap) const {
    int n = 0;
    text[0] = 0;
    for (int c = 0; c < 16; c++)
        if (onChan_[c][0] && n < cap) n += snprintf(text + n, (size_t)(cap - n), "%02d %s\n", c + 1, onChan_[c]);
    return n < cap ? n : cap - 1;
}

bool IdentitySet::load(const char* text, int len, IdentError& err, bool project, bool* replaced) {
    err = IdentError{};
    if (replaced) *replaced = false;
    Parser P(err);
    Identity& id = id_[n_];  // n_ <= kMaxIdents: the spare slot when full
    int replace = -1;        // the shared identity a project file replaces
    memset(&id, 0, sizeof id);
    int values = nvalues_;  // committed only on success
    bool haveName = false, haveChan = false;
    int presetLine = 0;      // the open preset's line, 0 = none
    IdentPreset* open = nullptr;
    int drumLine = 0;
    int bLine = 0;  // the first `chan b`

    int line = 0;
    for (int a = 0; a < len;) {
        int b = a;
        while (b < len && text[b] != '\n') b++;
        line++;
        // the line without its comment, split into tokens
        char buf[kMaxLine + 1];
        int n = 0;
        for (int i = a; i < b; i++) {
            if (text[i] == '-' && i + 1 < b && text[i + 1] == '-') break;
            if (n >= kMaxLine) return P.fail(line, "line too long (max %d characters)", kMaxLine);
            const char c = text[i];
            buf[n++] = (c == '\t' || c == '\r') ? ' ' : c;
        }
        buf[n] = 0;
        a = b + 1;
        char* tok[kMaxTokens];
        int nt = 0;
        for (char* s = buf; *s;) {
            while (*s == ' ') *s++ = 0;
            if (!*s) break;
            if (nt >= kMaxTokens) return P.fail(line, "too many words on one line");
            tok[nt++] = s;
            while (*s && *s != ' ') s++;
        }
        if (nt == 0) continue;
        const char* kw = tok[0];
        // a trailing `chan a` / `chan b` (cc lines, also a preset's raw cc):
        // which of the identity's two channels gets the CC
        int chanAB = 0;
        if (nt >= 3 && strcmp(tok[nt - 2], "chan") == 0) {
            if (strcmp(kw, "cc") != 0)
                return P.fail(line, "chan a / chan b only goes on cc lines (a named parameter keeps its cc line's)");
            if (strcmp(tok[nt - 1], "a") == 0) chanAB = 0;
            else if (strcmp(tok[nt - 1], "b") == 0) chanAB = 1;
            else return P.fail(line, "chan: a or b (the first or second of the identity's channels)");
            if (chanAB && !bLine) bLine = line;
            nt -= 2;
        }

        if (!haveName && strcmp(kw, "name") != 0) return P.fail(line, "the file must start with: name NAME");

        // ---- inside a preset: PARAM VALUE, cc NUMBER VALUE, program NUMBER, end
        if (open) {
            if (strcmp(kw, "end") == 0) {
                if (nt != 1) return P.fail(line, "end takes nothing after it");
                open->count = (uint16_t)(values - open->first);
                open = nullptr;
                continue;
            }
            if (strcmp(kw, "preset") == 0)
                return P.fail(line, "preset '%s' (line %d) has no end", open->name, presetLine);
            if (values >= kMaxPresetValues)
                return P.fail(line, "too many preset values in this project (max %d)", kMaxPresetValues);
            PresetValue& v = values_[values];
            if (strcmp(kw, "program") == 0) {
                int p;
                if (nt != 2 || !parseInt(tok[1], p) || p < 1 || p > 128)
                    return P.fail(line, "program: a number 1..128, e.g. program 12");
                v = {1, (uint8_t)(p - 1), 0, 0};
            } else if (strcmp(kw, "cc") == 0) {
                int c, x;
                if (nt != 3 || !parseInt(tok[1], c) || !parseInt(tok[2], x) || c < 0 || c > 127 || x < 0 || x > 127)
                    return P.fail(line, "cc in a preset: cc NUMBER VALUE, both 0..127");
                v = {0, (uint8_t)c, (uint8_t)x, (uint8_t)chanAB};
            } else {
                const IdentParam* p = id.param(kw);
                if (!p) return P.fail(line, "unknown parameter '%s' (define it with cc above the preset)", kw);
                float x;
                if (nt != 2 || !parseNum(tok[1], x)) return P.fail(line, "%s: expected one number", kw);
                v = {0, p->cc, identCcValue(*p, x), p->chan};
            }
            values++;
            continue;
        }

        if (strcmp(kw, "name") == 0) {
            if (haveName) return P.fail(line, "name appears twice");
            if (nt != 2 || !isName(tok[1], (int)strlen(tok[1])))
                return P.fail(line, "name: one word, letters / digits / _, at most %d characters", kIdentNameLen);
            if (const Identity* old = find(tok[1])) {
                replace = (int)(old - id_);
                if (!project || project_[replace])
                    return P.fail(line, "another file already defines '%s'", tok[1]);
            } else if (n_ >= kMaxIdents) {
                return P.fail(0, "too many MIDI identities (max %d)", kMaxIdents);
            }
            strcpy(id.name, tok[1]);
            haveName = true;
        } else if (strcmp(kw, "type") == 0) {
            if (nt != 2) return P.fail(line, "type: mono, poly or drum");
            if (strcmp(tok[1], "poly") == 0) id.type = IdentType::Poly;
            else if (strcmp(tok[1], "mono") == 0) id.type = IdentType::Mono;
            else if (strcmp(tok[1], "drum") == 0) id.type = IdentType::Drum;
            else return P.fail(line, "type: mono, poly or drum (not '%s')", tok[1]);
        } else if (strcmp(kw, "channel") == 0) {
            if (haveChan) return P.fail(line, "channel appears twice");
            if (nt < 2 || nt > 3) return P.fail(line, "channel: one or two MIDI channels 1..16, e.g. channel 3 4");
            for (int k = 1; k < nt; k++) {
                int c;
                if (!parseInt(tok[k], c) || c < 1 || c > 16)
                    return P.fail(line, "channel: MIDI channels are 1..16 (not '%s')", tok[k]);
                id.chan[k - 1] = (uint8_t)(c - 1);
            }
            id.nchan = (uint8_t)(nt - 1);
            haveChan = true;
        } else if (strcmp(kw, "cc") == 0) {
            if (nt != 3 && nt != 5) return P.fail(line, "cc: cc NAME NUMBER [LO HI] [chan b], e.g. cc cutoff 74");
            if (!isName(tok[1], (int)strlen(tok[1])))
                return P.fail(line, "cc: '%s' isn't a name (letters / digits / _, at most %d)", tok[1], kIdentNameLen);
            if (identNameReserved(tok[1])) return P.fail(line, "cc: '%s' is reserved, pick another name", tok[1]);
            if (id.param(tok[1])) return P.fail(line, "cc: '%s' is defined twice", tok[1]);
            if (id.nparams >= kMaxIdentParams) return P.fail(line, "too many parameters (max %d)", kMaxIdentParams);
            int c;
            if (!parseInt(tok[2], c) || c < 0 || c > 127) return P.fail(line, "cc %s: the CC number is 0..127", tok[1]);
            IdentParam& p = id.params[id.nparams];
            p.lo = 0;
            p.chan = (uint8_t)chanAB;
            p.hi = 127;
            if (nt == 5 && (!parseNum(tok[3], p.lo) || !parseNum(tok[4], p.hi) || p.lo == p.hi))
                return P.fail(line, "cc %s: LO HI are two different numbers, e.g. 0 1", tok[1]);
            strcpy(p.name, tok[1]);
            p.cc = (uint8_t)c;
            id.nparams++;
        } else if (strcmp(kw, "drum") == 0) {
            if (nt != 3) return P.fail(line, "drum: drum SOUND NOTE, e.g. drum bd 36");
            if (!isName(tok[1], (int)strlen(tok[1])))
                return P.fail(line, "drum: '%s' isn't a name (letters / digits / _, at most %d)", tok[1], kIdentNameLen);
            if (id.drum(tok[1])) return P.fail(line, "drum: '%s' is defined twice", tok[1]);
            if (id.ndrums >= kMaxIdentDrums) return P.fail(line, "too many drum sounds (max %d)", kMaxIdentDrums);
            int note;
            if (!parseInt(tok[2], note) || note < 0 || note > 127)
                return P.fail(line, "drum %s: the note number is 0..127", tok[1]);
            strcpy(id.drums[id.ndrums].name, tok[1]);
            id.drums[id.ndrums].note = (uint8_t)note;
            id.ndrums++;
            if (!drumLine) drumLine = line;
        } else if (strcmp(kw, "preset") == 0) {
            if (nt != 2 || !isName(tok[1], (int)strlen(tok[1])))
                return P.fail(line, "preset: preset NAME (letters / digits / _, at most %d)", kIdentNameLen);
            if (id.preset(tok[1])) return P.fail(line, "preset '%s' is defined twice", tok[1]);
            if (id.npresets >= kMaxIdentPresets) return P.fail(line, "too many presets (max %d)", kMaxIdentPresets);
            open = &id.presets[id.npresets++];
            strcpy(open->name, tok[1]);
            open->first = (uint16_t)values;
            presetLine = line;
        } else if (strcmp(kw, "end") == 0) {
            return P.fail(line, "end without a preset");
        } else {
            return P.fail(line, "unknown keyword '%s' (name, type, channel, cc, drum, preset)", kw);
        }
    }
    if (!haveName) return P.fail(0, "empty file (it must start with: name NAME)");
    if (open) return P.fail(presetLine, "preset '%s' has no end", open->name);
    if (!haveChan) return P.fail(0, "no channel line (e.g. channel 1)");
    if (drumLine && id.type != IdentType::Drum) return P.fail(drumLine, "drum sounds need: type drum");
    if (bLine && id.nchan < 2) return P.fail(bLine, "chan b needs two channels (e.g. channel 3 4)");
    memcpy(id.fileChan, id.chan, sizeof id.chan);
    nvalues_ = values;
    if (replace < 0) {
        project_[n_++] = project;
        return true;
    }
    // replace the shared identity in place; its preset values (one run, as
    // one file's presets are appended in order) leave the pool
    Identity& old = id_[replace];
    int first = nvalues_, last = 0;
    for (int i = 0; i < old.npresets; i++) {
        if (old.presets[i].first < first) first = old.presets[i].first;
        if (old.presets[i].first + old.presets[i].count > last) last = old.presets[i].first + old.presets[i].count;
    }
    if (last > first) {
        memmove(&values_[first], &values_[last], (size_t)(nvalues_ - last) * sizeof values_[0]);
        nvalues_ -= last - first;
        for (int k = 0; k <= n_; k++)  // n_: the new identity, not yet moved
            for (int i = 0; i < id_[k].npresets; i++)
                if (id_[k].presets[i].first >= last) id_[k].presets[i].first = (uint16_t)(id_[k].presets[i].first - (last - first));
    }
    memcpy(&old, &id, sizeof id);
    project_[replace] = true;
    if (replaced) *replaced = true;
    return true;
}

}  // namespace tc

#if defined(__arm__)
#pragma GCC pop_options
#endif
