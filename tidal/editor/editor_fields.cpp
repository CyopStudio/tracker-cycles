// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Placeholders (1.2, free typing): a function goes in with its arguments as
// typed fields, `every 4 rev $`: each holds a suggestion that fits (so the
// code is valid at once, shown dim until it is taken) and opens the choices
// for its type. Tab takes one and goes to the next; typing replaces it; Play
// takes the ones left. An argument nothing fits stays `_`, and Play goes there.
//   A menu asks only whether the function itself fits: it is tried with ??
//   for the arguments (editor_text.cpp's forms), never left in the code.
#include "editor_impl.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {

namespace {
enum FieldKind : uint8_t { kFTime, kFNumber, kFBool, kFWord, kFChange, kFPattern, kFSignal, kFList, kFPair };

// The k-th part of `s` between top-level separators ("->" or a space):
// brackets and strings stay whole. False: there is none.
bool partOf(const char* s, int k, bool arrows, int& a, int& b) {
    int depth = 0, i = 0;
    bool str = false;
    while (s[i] == ' ') i++;
    a = i;
    for (;; i++) {
        const char c = s[i];
        const bool sep = !depth && !str && (arrows ? c == '-' && s[i + 1] == '>' : c == ' ');
        if (!c || sep) {
            b = i;
            while (b > a && s[b - 1] == ' ') b--;
            if (k-- == 0) return b > a;
            if (!c) return false;
            i += arrows ? 2 : 1;
            while (s[i] == ' ') i++;
            a = i--;
            continue;
        }
        if (c == '"') str = !str;
        else if (!str && (c == '(' || c == '[')) depth++;
        else if (!str && (c == ')' || c == ']')) depth--;
    }
}

const char* sigOf(int id) {  // without its constraint ("Num a => ")
    const char* s = lib(id).sig;
    const char* c = strstr(s, "=> ");
    return c ? c + 3 : s;
}

FieldKind kindOf(int id, int arg) {
    int a, b;
    const char* s = sigOf(id);
    if (!partOf(s, arg, true, a, b)) return kFPattern;
    const Label t(s + a, b - a);
    const bool change = t.find("->") >= 0;
    if (t[0] == '[') return kFList;
    if (change) return kFChange;
    if (t[0] == '(') return kFPair;
    if (t == "Pat Time") {  // fast 2, whenmod 4 2: a count, off 0.25: a time
        const char* d = libDefaults(id, false);
        int x, y;
        if (!d || !partOf(d, arg, false, x, y)) return kFTime;
        for (int i = x; i < y; i++)
            if (d[i] < '0' || d[i] > '9') return kFTime;
        return kFNumber;
    }
    if (t == "Pat Int" || t == "Pat Double") return kFNumber;
    if (t == "Pat Bool") return kFBool;
    if (t == "Pat String") return kFWord;
    if (s != lib(id).sig && t == "Pat a")  // numbers; the last of range / rangex is what it scales
        return !strncmp(lib(id).name, "range", 5) && arg == 2 ? kFSignal : kFNumber;
    return kFPattern;
}
// Limits that suit what `range` drives.
struct Limits { const char *ctl, *lo, *hi; };
const Limits kLimits[] = {
    {"cutoff", "200", "4000"}, {"lpf", "200", "4000"},   {"hcutoff", "100", "2000"}, {"hpf", "100", "2000"},  {"bandf", "200", "4000"},
    {"bpf", "200", "4000"},    {"pan", "0", "1"},        {"gain", "0.6", "1"},       {"amp", "0.2", "0.6"},   {"velocity", "0.4", "1"},
    {"speed", "0.5", "2"},     {"room", "0", "0.6"},     {"delay", "0", "0.6"},      {"resonance", "0", "0.5"}, {"lpq", "0", "0.5"},
    {"shape", "0", "0.6"},     {"distort", "0", "0.6"},  {"crush", "4", "12"},       {"legato", "0.2", "1"},  {"begin", "0", "0.5"},
    {"attack", "0.01", "0.3"}, {"release", "0.05", "0.5"}, {"n", "0", "12"},         {"note", "0", "12"},
};
}  // namespace

int Editor::fnArgs(int id) {
    int n = 0, a, b;
    while (partOf(sigOf(id), n, true, a, b)) n++;
    return n - 1;
}

const char* Editor::fieldTypeName(int id, int arg) {
    static const char* const kNames[] = {"time", "number", "true/false", "name", "change", "pattern", "signal", "list", "pair"};
    return kNames[kindOf(id, arg)];
}

// Suggestion i for an argument, best first; false: no more. Whether it fits
// is up to the caller's trial.
bool Editor::fieldChoice(int id, int arg, int at, int i, Text& out) const {
    static const char* const kTime[] = {"0.25", "0.125", "0.5", "(1/3)", "1", "2", "4", "8", "\"<0.25 0.5>\"", nullptr};
    static const char* const kNumber[] = {"2", "3", "4", "8", "16", "0.25", "0.5", "0.75", "\"<2 4>\"", nullptr};
    static const char* const kBool[] = {"\"1 0\"", "\"1 0 1 1\"", "\"1 1 0 1\"", "\"1(3,8)\"", "\"<1 0>\"", "\"1 0 0 0\"", nullptr};
    static const char* const kChange[] = {"rev", "(fast 2)", "(slow 2)", "(hurry 2)", "(|+ n 12)", "(|+ note 7)", "(|* speed 2)", "(|* gain 0.8)",
                                          "(# crush 4)", "(# cutoff 800)", "(# room 0.5)", "(0.25 ~>)", "(ply 2)", "(chop 2)", "degrade", nullptr};
    static const char* const kSignal[] = {"sine", "cosine", "saw", "isaw", "tri", "square", "rand", "perlin", nullptr};
    static const char* const kScale[] = {"\"major\"", "\"minor\"", "\"dorian\"", "\"phrygian\"", "\"lydian\"", "\"mixolydian\"",
                                         "\"majPent\"", "\"minPent\"", "\"harmonicMinor\"", "\"whole\"", nullptr};
    static const char* const kArp[] = {"\"up\"", "\"down\"", "\"updown\"", "\"downup\"", "\"converge\"", "\"diverge\"", "\"<up down>\"", nullptr};
    static const char* const kNone[] = {nullptr};
    static const char* const kPlain[] = {"\"0 3 5 7\"", "\"<0 2>\"", "\"1 0.8\"", nullptr};  // a pattern of values
    static const char* const kPair[] = {"(0, 0.5)", "(0.25, 0.75)", "(0.5, 1)", nullptr};
    const char* own = libDefaults(id, midiSlot());
    int a, b;
    out.clear();
    if (arg < 2 && !strncmp(lib(id).name, "range", 5)) {  // in the control's own units: `cutoff (range ..`
        int e = at;
        while (e > 0 && text_[e - 1] != '(' && text_[e - 1] != '$' && text_[e - 1] != '#') e--;
        if (e > 0 && text_[e - 1] != '#') e--;
        while (e > 0 && (chSpace(text_[e - 1]) || text_[e - 1] == '$')) e--;
        int s = e;
        while (s > 0 && chAlnum(text_[s - 1])) s--;
        for (const Limits& l : kLimits) {
            if ((int)strlen(l.ctl) != e - s || strncmp(l.ctl, text_ + s, (size_t)(e - s))) continue;
            const char* v = (i == 0) == (arg == 0) ? l.lo : l.hi;
            out = !strcmp(lib(id).name, "rangex") && !strcmp(v, "0") ? "0.01" : v;  // (its curve can't start at 0)
            return i < 2;
        }
    }
    if (own && partOf(own, arg, false, a, b) && i-- == 0) return out.assign(own + a, b - a), true;  // the function's usual one
    const FieldKind k = kindOf(id, arg);
    const char* const* list = kNone;
    bool wrap = false;  // a list of two of them
    switch (k) {
        case kFTime: list = kTime; break;
        case kFNumber: list = kNumber; break;
        case kFBool: list = kBool; break;
        case kFWord: list = !strcmp(lib(id).name, "scale") ? kScale : !strcmp(lib(id).name, "arp") ? kArp : kNone; break;
        case kFChange: list = kChange; break;
        case kFSignal: list = kSignal; break;
        case kFPair: list = kPair; break;
        case kFList: wrap = true; break;
        case kFPattern: break;
    }
    if (k == kFPattern || wrap) {  // the instruments, the lets, values
        Text t;
        static const char* const kNotes[] = {"(n \"0\")", "(n \"0 7\")", "(n \"<0 3 5>\")"};
        for (int s = 0; s < 3 && midiSlot() && t.empty(); s++)
            if (i-- == 0) t = kNotes[s];
        for (int s = 0; s < 16 && !midiSlot() && t.empty(); s++) {  // the ones the block doesn't play yet first
            const char* name = samples_[s % 8];
            if (!name[0]) continue;
            const char* seen = strstr(text_, name);
            if (seen == text_ + at + 4) seen = strstr(seen + 1, name);  // (itself: `(s "`)
            if ((seen != nullptr) == (s >= 8) && i-- == 0) t = Text("(s \"") + name + "\")";
        }
        for (int l = 0; l < prog_->allBlockCount() && t.empty(); l++) {
            const uint16_t x = prog_->allBlockAt(l);
            if (prog_->isLet(x) && prog_->at(x).first && i-- == 0) t = prog_->letName(x);
        }
        for (const char* const* p = kPlain; *p && t.empty(); p++)
            if (i-- == 0) t = *p;
        if (t.empty() && i-- == 0) t = "silence";
        if (t.empty()) return false;
        out = wrap ? "[" + t + ", " + t + "]" : t;
        return true;
    }
    for (; *list; list++) {
        if (own && partOf(own, arg, false, a, b) && (int)strlen(*list) == b - a && !strncmp(*list, own + a, (size_t)(b - a))) continue;  // told already
        if (i-- == 0) return out = *list, true;
    }
    return false;
}

// Is the text valid with `code` in place of [a, b)? (?? may be left in it)
bool Editor::fieldFits(int a, int b, const Text& code) {
    const int k = code.size(), n = textN_ - (b - a) + k;
    if (n > kTextMax || code.overflowed()) return false;
    memcpy(textAlt_, text_, (size_t)a);
    memcpy(textAlt_ + a, code.c_str(), (size_t)k);
    memcpy(textAlt_ + a + k, text_ + b, (size_t)(textN_ - b));
    holesOk_ = true;
    const bool ok = textTry(textAlt_, n, false);
    holesOk_ = false;
    return ok;
}

// The ?? of function `id` in [a, b) become fields with their suggestions.
void Editor::fieldsFill(int a, int b, int id) {
    fieldN_ = 0;
    Text t;
    for (int arg = 0; a + 1 < b && fieldN_ < kFields; a++) {
        if (text_[a] != '?' || text_[a + 1] != '?') continue;
        const int k = arg++;
        bool found = false;
        for (int i = 0; !found && fieldChoice(id, k, a, i, t); i++) found = fieldFits(a, a + 2, t);
        if (!found) t = "_";
        textCut(a, a + 2);
        if (!textPut(a, t.c_str())) return;
        b += t.size() - 2;
        Field& f = fields_[fieldN_++];
        f.a = (int16_t)a, f.b = (int16_t)(a + t.size());
        f.id = (int16_t)id, f.arg = (int8_t)k;
        a = f.b - 1;
    }
}

// n characters went in at `at` (n < 0: that many out of it): the fields after
// it move, one that is changed is taken.
void Editor::fieldsShift(int at, int n) {
    int w = 0;
    const int end = n < 0 ? at - n : at;
    if (curOn_) {
        if (n > 0) {
            if (at < cur_.a) cur_.a = (int16_t)(cur_.a + n);
            if (at <= cur_.b) cur_.b = (int16_t)(cur_.b + n);
        } else {
            auto cut = [&](int x) { return (int16_t)(x <= at ? x : x >= end ? x + n : at); };
            cur_.a = cut(cur_.a), cur_.b = cut(cur_.b);
        }
    }
    for (int i = 0; i < fieldN_; i++) {
        Field f = fields_[i];
        if (n < 0 ? f.a < end && f.b > at : f.a < at && f.b > at) {
            if (n < 0 && at <= f.a && end >= f.b) cur_ = f, cur_.a = cur_.b = (int16_t)at, curOn_ = true;  // typed over
            continue;
        }
        if (f.a >= end) f.a = (int16_t)(f.a + n), f.b = (int16_t)(f.b + n);
        fields_[w++] = f;
    }
    fieldN_ = w;
}

int Editor::fieldAt(int a, int b) const {
    for (int i = 0; i < fieldN_; i++)
        if (fields_[i].a == a && fields_[i].b == b) return i;
    return -1;
}

// Onto field i: selected, with the choices for its type under it.
void Editor::fieldGo(int i) {
    textStop();
    curOn_ = false;
    const Field f = fields_[i];
    anchor_ = f.a, caret_ = f.b;
    selNew_ = true;
    const Label was = textErr_;
    Text t;
    menuSel_ = 0;
    for (int k = 0; menu_.size() < kOffers && fieldChoice(f.id, f.arg, f.a, k, t); k++) {
        if (!fieldFits(f.a, f.b, t)) continue;
        offer(f.a, f.b, t, false);
        if (t.size() == f.b - f.a && !strncmp(t.c_str(), text_ + f.a, (size_t)t.size())) menuSel_ = menu_.size() - 1;
    }
    textErr_ = was;
    offers_ = fieldPop_ = menu_.size() > 1;
    if (!offers_) menu_.clear();
    Label m = lib(f.id).name;
    m += ", ";
    m += fieldTypeName(f.id, f.arg);
    info(m + (text_[f.a] == '_' ? ": type it" : fieldN_ > 1 ? ": Tab takes it and goes on, or type over it" : ": Tab takes it, or type over it"));
}

// Tab: what is selected is taken, on to the next one; after the last behind
// the arguments. False: no placeholders left.
bool Editor::fieldNext() {
    if (curOn_) {  // it was typed over
        fieldClose();
        const int e = cur_.b;
        curOn_ = false;
        textStop();
        textChanged();
        for (int i = 0; i < fieldN_; i++)
            if (fields_[i].a >= e) return fieldGo(i), true;
        if (fieldN_) return fieldGo(0), true;
        if (textOk_) fieldDone(e);
        return true;
    }
    if (!fieldN_) return false;
    const int a = std::min(anchor_, caret_), b = std::max(anchor_, caret_), at = fieldAt(a, b);
    if (at >= 0 && text_[a] == '_') return error("nothing to suggest here: type it"), true;
    if (at >= 0) {
        for (int i = at; i + 1 < fieldN_; i++) fields_[i] = fields_[i + 1];
        fieldN_--;
    }
    for (int i = 0; i < fieldN_; i++)
        if (fields_[i].a >= b) return fieldGo(i), true;
    if (fieldN_) return fieldGo(0), true;
    fieldDone(b);
    return true;
}

// Typing over a change or a pattern: a word that wants more (`fast` 2), so a
// space doesn't end it.
bool Editor::fieldNeedsMore() const {
    if (!curOn_ || caret_ < cur_.a || caret_ > cur_.b) return false;
    const FieldKind k = kindOf(cur_.id, cur_.arg);
    return !textOk_ && (k == kFChange || k == kFPattern || k == kFSignal);
}

// What was typed over a placeholder, in brackets if it only fits so:
// `fast 2` for a change.
void Editor::fieldClose() {
    if (!curOn_ || cur_.b <= cur_.a) return;
    int b = cur_.b;
    while (b > cur_.a && chSpace(text_[b - 1])) b--;
    const Text t(text_ + cur_.a, b - cur_.a);
    if (t.find(" ") < 0 || t[0] == '(' || textTry(text_, textN_, false) || !fieldFits(cur_.a, b, "(" + t + ")")) return;
    if (!textPut(b, ")") || !textPut(cur_.a, "(")) return;
    if (text_[cur_.a] != '(') cur_.a--;
}

// Behind the arguments that end at b: past a `$` or a closing bracket.
void Editor::fieldDone(int b) {
    textStop();
    while (text_[b] == ')') b++;
    if (!strncmp(text_ + b, " $ ", 3)) b += 2;
    caret_ = anchor_ = slotAfter(b);
    textChanged();
}

// A choice (Up / Down + Tab) for the field it is on.
void Editor::fieldTake(const Text& code, int a, int b) {
    const int at = fieldAt(a, b);
    const Field f = fields_[at < 0 ? 0 : at];
    if ((int)code.size() != b - a || strncmp(code.c_str(), text_ + a, (size_t)(b - a))) {
        textCut(a, b);
        if (!textPut(a, code.c_str())) return;
    } else if (at >= 0) {
        for (int i = at; i + 1 < fieldN_; i++) fields_[i] = fields_[i + 1];
        fieldN_--;
    }
    (void)f;
    const int e = a + code.size();
    textStop();
    textChanged();
    for (int i = 0; i < fieldN_; i++)
        if (fields_[i].a >= e) return fieldGo(i);
    if (fieldN_) return fieldGo(0);
    fieldDone(e);
}

// The fields where they are after the text was written again: fromEnd: only
// something before them changed (the jog wheel on another), else the same
// code with other spaces. One that isn't there as it was is taken.
void Editor::fieldsMap(const char* old, int oldN, bool fromEnd) {
    int w = 0;
    for (int i = 0; i < fieldN_; i++) {
        Field f = fields_[i];
        const int len = f.b - f.a;
        int a = -1;
        if (fromEnd) {
            int k = 0;
            for (int j = f.a; j < oldN; j++) k += old[j] != ' ' && old[j] != '\n';
            for (int j = textN_; j > 0 && a < 0; j--) {
                k -= text_[j - 1] != ' ' && text_[j - 1] != '\n';
                if (k <= 0) a = j - 1;
            }
        } else {
            a = slotAfter(textMap(old, f.a));
        }
        if (a < 0 || a + len > textN_ || strncmp(old + f.a, text_ + a, (size_t)len)) continue;
        f.a = (int16_t)a, f.b = (int16_t)(a + len);
        fields_[w++] = f;
    }
    fieldN_ = w;
}

}  // namespace tc
TC_COLD_END
