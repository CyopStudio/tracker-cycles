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
    if (t == "Pat Note") return kFNumber;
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

// ---- what to suggest ----
// By function (or control) and argument; the rest by type (kByKind). Choices
// are separated by ';', '=' starts what the list shows next to one. Only the
// ones that fit are shown, the function's own usual value is always there.
struct Choices {
    const char* names;  // " off echo "
    int8_t arg;
    const char* list;
};
// A cycle is a bar of 4/4. Straight notes as decimals, triplets as fractions.
#define NOTES_LONG "0.5=half;0.375=dotted quarter;0.25=quarter;0.1875=dotted 8th;0.125=8th;0.0625=16th;0.03125=32nd"
#define NOTES_TRIPLET "(1/3)=half triplet;(1/6)=quarter triplet;(1/12)=8th triplet;(1/24)=16th triplet"
#define PROBABILITY "0.1;0.25;0.5;0.75;0.9;\"<0 0.5>\""
#define FACTORS "0.5;0.75;1.5;2;3;4;8;\"<1 2>\";\"<1 2 4>\""
#define LEVELS "0.1;0.2;0.3;0.5;0.7;0.9;\"0 0.5\""
const Choices kChoices[] = {
    {" fast slow hurry fastGap inside outside ", 0, FACTORS},
    {" ply ", 0, "2;3;4;8;\"<1 2>\";\"1 2 1 4\""},
    {" chop striate ", 0, "2;4;8;16;32;\"<4 8>\""},
    {" every every' ", 0, "2;3;4;5;6;8;16;\"<3 4>\""},
    {" every' ", 1, "0;1;2;3"},
    {" whenmod ", 0, "4;8;16;32"},
    {" whenmod ", 1, "1;2;3;4;6;8;12"},
    {" iter iter' chunk chunk' shuffle scramble ", 0, "2;3;4;8;16;\"<4 8>\""},
    {" slice splice randslice bite chew ", 0, "2;4;8;16"},
    {" slice splice bite chew ", 1, "\"0 2\";\"0 1 [2 3]\";\"3 2 1 0\";\"<0 2> 1\";\"0 .. 3\";\"0 0 2 [1 3]\""},
    {" segment discretise swing ", 0, "2;4;8;16;32"},
    {" euclid euclidInv euclidFull euclidOff eoff ", 0, "2;3;5;7;9;\"<3 5>\""},
    {" euclid euclidInv euclidFull euclidOff eoff ", 1, "8;12;16;\"<8 16>\""},
    {" euclidOff eoff ", 2, "0;1;2;3;4;\"<0 2>\""},
    {" loopAt ", 0, "0.5;1;2;4;8"},
    {" repeatCycles ", 0, "2;4;8"},
    {" rot ", 0, "1;2;3;(-1);\"<0 1 2>\""},
    {" degradeBy unDegradeBy sometimesBy sometimesBy' someCyclesBy brandBy ", 0, PROBABILITY},
    {" juxBy ", 0, "0.25;0.5;0.75;1"},
    {" linger trunc ", 0, "0.75;0.5;0.25;0.125;\"<1 0.5 0.25>\""},
    {" wedge ", 0, "0.25;0.5;0.75;\"<0.25 0.5>\""},
    {" swingBy ", 0, "(1/3)=triplet;(1/6)=light;0.25;0.5"},
    {" swingBy ", 1, "2;4;8;16"},
    {" pressBy rolledBy ", 0, "0.5;0.25;0.125;(1/3);(1/6);\"<0 0.25>\""},
    {" echo stut echoWith stutWith plyWith stutter ", 0, "2;3;4;5;6;8"},
    {" echo ", 2, "0.3;0.5;0.6;0.7;0.8;0.9"},
    {" stut ", 1, "0.3;0.5;0.6;0.7;0.8;0.9"},
    {" struct ", 0, "\"t f t t\";\"t*4\";\"t*8\";\"t(3,8)\";\"t(5,8)\";\"t(<3 5>,8)\";\"t [t t] f t\""},
    {" scale ", 0, "\"major\";\"minor\";\"dorian\";\"phrygian\";\"lydian\";\"mixolydian\";\"majPent\";\"minPent\";\"harmonicMinor\";\"melodicMinor\";\"whole\""},
    {" arp ", 0, "\"up\";\"down\";\"updown\";\"downup\";\"converge\";\"diverge\";\"<up down>\""},
    // layers: what the copy does differently
    {" off superimpose echoWith stutWith plyWith jux juxBy ", -2, "(|+ n 12);(|* speed 2);(# cutoff 800);rev;(fast 2);(slow 2);(hurry 2);(ply 2);(chop 4);(iter 4);(0.25 ~>);(degradeBy 0.3)"},
    // controls
    {" gain amp velocity ", 0, "0.5;0.6;0.7;0.8;0.9;1;1.1;\"1 0.7\";(range 0.6 1 sine)"},
    {" cutoff lpf bandf bpf ", 0, "200;400;700;1000;1500;2500;4000;8000;\"<400 1200>\";(range 200 4000 sine)"},
    {" hcutoff hpf ", 0, "100;200;400;800;1600;3000;(range 100 2000 sine)"},
    {" resonance hresonance lpq hpq room size sz delay delayfeedback delayfb shape distort ", 0, LEVELS},
    {" delaytime delayt ", 0, NOTES_LONG ";" NOTES_TRIPLET},
    {" pan ", 0, "0;0.25;0.5;0.75;1;\"0 1\";sine;rand"},
    {" speed ", 0, "0.5;0.75;1;1.5;2;(-1);\"<1 2>\";\"1 -1\""},
    {" crush ", 0, "3;4;5;6;8;10;12"},
    {" legato sustain ", 0, "0.1;0.25;0.5;0.75;1;1.5;2"},
    {" attack release att rel ", 0, "0.01;0.05;0.1;0.2;0.5;1"},
    {" begin end ", 0, "0;0.25;0.5;0.75;1;\"<0 0.25 0.5>\""},
    {" n note up n1 n2 ", 0, "0;3;5;7;12;\"0 7\";\"0 3 5 7\";\"<0 3 5>\";\"0 .. 7\";(irand 8)"},
    {" voices ", 0, "1;2;3"},
};
const char* const kByKind[] = {
    "1=bar;" NOTES_LONG ";" NOTES_TRIPLET,  // time
    "1;2;3;4;8;16;0.25;0.5;0.75;\"<2 4>\"",
    "\"1 0\";\"1 0 1 1\";\"1 1 0 1\";\"1(3,8)\";\"<1 0>\";\"1 0 0 0\"",
    "",
    "rev;(fast 2);(slow 2);(hurry 2);(ply 2);(chop 4);(iter 4);(|+ n 12);(|* speed 2);(# cutoff 800);(0.25 ~>);(degradeBy 0.3);(linger 0.25);palindrome",
    "",
    "sine;cosine;saw;isaw;tri;square;rand;perlin",
    "",
    "(0, 0.5);(0.5, 1);(0, 0.25);(0.25, 0.75);(0.75, 1)",
};
// after `|+` and `|*`: how much
const char kAddNotes[] = "12;7;5;4;3;(-5);(-12);\"<0 7>\";\"<0 3 5 7>\";\"0 12\"";
const char kAdd[] = "0.1;0.2;0.25;0.5;1;(-0.1);(-0.2);\"<0 0.2>\"";
const char kTimes[] = "2;0.5;1.5;0.75;0.8;0.9;(-1);\"<1 2>\";\"1 0.8\"";
// the controls to choose from
const char kSetNames[] = "cutoff;hcutoff;resonance;room;delay;crush;shape;pan;gain;speed;legato;attack;release;n;note";
const char kOpNames[] = "n;note;speed;gain;pan;cutoff;legato;velocity";

// Entry i of a list: its code, and what is shown next to it.
bool entryOf(const char* list, int i, Text& code, Label& note) {
    for (; i > 0; i--) {
        list = strchr(list, ';');
        if (!list) return false;
        list++;
    }
    int n = 0;
    while (list[n] && list[n] != ';' && list[n] != '=') n++;
    if (!n) return false;
    code.assign(list, n);
    note.clear();
    if (list[n] != '=') return true;
    list += n + 1;
    n = 0;
    while (list[n] && list[n] != ';') n++;
    note.assign(list, n);
    return true;
}

// 0.125 and (1/8): its value, or -1
float numberOf(const Text& t) {
    const char* s = t.c_str();
    const bool in = *s == '(';
    s += in;
    auto read = [&] {  // (strtof would add 7 KB of flash)
        if (*s < '0' || *s > '9') return -1.f;
        float v = 0, unit = 0;
        for (; (*s >= '0' && *s <= '9') || (*s == '.' && unit == 0); s++) {
            if (*s == '.') unit = 1;
            else v = v * 10 + (float)(*s - '0'), unit *= 10;
        }
        return unit > 0 ? v / unit : v;
    };
    float v = read();
    if (in && *s == '/') s++, v /= read();
    return *s == (in ? ')' : 0) ? v : -1;
}

// (fast 2) and (fast 3), (# crush 4) and (# room 0.5): the same kind of change
bool sameHead(const Text& a, const Text& b) {
    if (a[0] != '(' || b[0] != '(') return false;
    int i = 1;
    while (a[i] && a[i] != ' ' && a[i] == b[i]) i++;
    return a[i] == ' ' && b[i] == ' ' && !(a[1] >= '0' && a[1] <= '9');
}

bool sameChoice(const Text& a, const Text& b, bool change) {
    if (a == b || (change && sameHead(a, b))) return true;
    const float x = numberOf(a);
    return x >= 0 && x == numberOf(b);
}
}  // namespace

int Editor::fnArgs(int id) {
    int n = 0, a, b;
    while (partOf(sigOf(id), n, true, a, b)) n++;
    return n - 1;
}

const char* Editor::fieldTypeName(int id, int arg) {
    if (arg == kArgName) return "control";
    static const char* const kNames[] = {"time", "number", "true/false", "name", "change", "pattern", "signal", "list", "pair"};
    return kNames[kindOf(id, arg)];
}

// The operator before `at`, past a control's name: the |+ of `|+ n 12`.
Text Editor::fieldOp(int at, bool name) const {
    int e = at;
    auto spaces = [&] { while (e > 0 && chSpace(text_[e - 1])) e--; };
    spaces();
    if (name) {
        while (e > 0 && chAlnum(text_[e - 1])) e--;
        spaces();
    }
    int s = e;
    while (s > 0 && strchr("|+-*/%<>#", text_[s - 1])) s--;
    return Text(text_ + s, e - s);
}

// Suggestion i for an argument, in the order the list shows them (i < 0: the
// function's own usual one, else the first); note: what the list shows next to
// it. False: no more. Whether it fits is up to the caller's trial.
bool Editor::fieldChoice(int id, int arg, int at, int i, Text& out, Label& note) const {
    out.clear();
    note.clear();
    const char* fn = lib(id).name;
    if (arg == kArgName) {  // a control with its usual value
        Text name, val;
        const Text op = fieldOp(at, false);
        const bool set = op == "#";
        if (!entryOf(set ? kSetNames : kOpNames, std::max(i, 0), name, note)) return false;
        const int c = libFind(name.c_str(), name.size());
        if (c < 0 || !controlUsual(c, op, val)) return out = "?", true;  // (doesn't fit)
        note = Label(name.c_str());
        out = name + " " + val;
        return true;
    }
    const FieldKind k = kindOf(id, arg);
    const bool control = lib(id).cat == Cat::Control;
    if (arg < 2 && !strncmp(fn, "range", 5)) {  // in the control's own units: `cutoff (range ..`
        int e = at;
        while (e > 0 && text_[e - 1] != '(' && text_[e - 1] != '$' && text_[e - 1] != '#') e--;
        if (e > 0 && text_[e - 1] != '#') e--;
        while (e > 0 && (chSpace(text_[e - 1]) || text_[e - 1] == '$')) e--;
        int s = e;
        while (s > 0 && chAlnum(text_[s - 1])) s--;
        for (const Limits& l : kLimits) {
            if ((int)strlen(l.ctl) != e - s || strncmp(l.ctl, text_ + s, (size_t)(e - s))) continue;
            const char* v = (i <= 0) == (arg == 0) ? l.lo : l.hi;
            out = !strcmp(fn, "rangex") && !strcmp(v, "0") ? "0.01" : v;  // (its curve can't start at 0)
            return i < 2;
        }
    }
    Text own;
    int a, b;
    const Text op = control ? fieldOp(at, true) : Text();
    if (control) {
        controlUsual(id, op, own);
    } else if (const char* d = libDefaults(id, midiSlot())) {
        if (partOf(d, arg, false, a, b)) own.assign(d + a, b - a);
    }
    if (i < 0 && !own.empty()) return out = own, true;
    i = std::max(i, 0);

    const char* list = kByKind[k];
    const Text key = Text(" ") + fn + " ";
    for (const Choices& c : kChoices)
        if ((c.arg == arg || (c.arg == -2 && k == kFChange)) && strstr(c.names, key.c_str())) list = c.list;
    if (control && !op.empty() && op.find("*") + op.find("/") > -2) list = kTimes;
    else if (control && op.find("+") + op.find("-") > -2) list = nameIn(fn, {"n", "note", "up", "n1", "n2"}) ? kAddNotes : kAdd;
    if (k == kFWord && control) {  // s: the instruments
        for (int s = 0; s < kInstrumentSlots; s++) {
            const char* name = midiSlot() ? midiNames_[s] : samples_[s];
            if (name[0] && i-- == 0) return out = Text("\"") + name + "\"", true;
        }
        return false;
    }
    if (*list) {  // the usual one in its place, or first
        Text c;
        bool there = own.empty();
        for (int j = 0; !there && entryOf(list, j, c, note); j++) there = sameChoice(c, own, k == kFChange);
        note.clear();
        if (!there && i-- == 0) return out = own, true;
        if (!entryOf(list, i, out, note)) return false;
        if (!own.empty() && sameChoice(out, own, k == kFChange)) out = own;
        return true;
    }
    if (!own.empty() && i-- == 0) return out = own, true;
    if (k != kFPattern && k != kFList) return false;
    // the instruments, the lets, values; a list: two of them
    static const char* const kPlain[] = {"\"0 3 5 7\"", "\"<0 2>\"", "\"1 0.8\""};
    static const char* const kNotes[] = {"(n \"0\")", "(n \"0 7\")", "(n \"<0 3 5>\")"};
    Text t;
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
    for (const char* p : kPlain)
        if (t.empty() && i-- == 0) t = p;
    if (t.empty() && i-- == 0) t = "silence";
    if (t.empty()) return false;
    out = k == kFList ? "[" + t + ", " + t + "]" : t;
    return true;
}

// One argument for a function without a usual one (overlay, sew ...), for the
// menus without placeholders.
bool Editor::fieldFirst(int id, int arg, Text& out) const {
    switch (kindOf(id, arg)) {
        case kFTime: return out = "0.25", true;
        case kFNumber: return out = "2", true;
        case kFBool: return out = "\"1 0\"", true;
        case kFChange: return out = "rev", true;
        case kFPattern:
            if (midiSlot()) return out = "(n \"0\")", true;
            for (int s = 0; s < kInstrumentSlots; s++)
                if (samples_[s][0]) return out = Text("(s \"") + samples_[s] + "\")", true;
            return false;
        default: return false;
    }
}

// A control's usual value behind an operator: # cutoff 800, |+ n 12, |* speed 2
bool Editor::controlUsual(int id, const Text& op, Text& out) const {
    const char* name = lib(id).name;
    if (!controlFits(id)) return false;
    if (op.find("*") >= 0 || op.find("/") >= 0) return out = nameIn(name, {"gain", "amp", "velocity"}) ? "0.8" : "2", true;
    if (op.find("+") >= 0 || op.find("-") >= 0) return out = nameIn(name, {"n", "note", "up", "n1", "n2"}) ? "12" : nameIn(name, {"cutoff", "lpf", "hcutoff", "hpf"}) ? "200" : "0.2", true;
    return controlArg(name, out);
}

// What a choice looks like in the list: a change by its shape (`fast  number`,
// `#  control, number`), as its parts are placeholders in turn.
Label Editor::fieldLabel(const Text& code, const Label& note) {
    if (code[0] == '(' && note.empty()) {
        const Text in(code.c_str() + 1, code.size() - 2);
        int a, b, c, d;
        if (partOf(in.c_str(), 0, false, a, b) && partOf(in.c_str(), 1, false, c, d)) {
            const Text head(in.c_str() + a, b - a), arg(in.c_str() + c, d - c);
            const int id = libFind(head.c_str(), head.size()), id2 = libFind(arg.c_str(), arg.size());
            if (id2 >= 0 && libIsOp(id2)) return Label(arg.c_str()) + "  " + fieldTypeName(id2, 0);  // 0.25 ~>
            if (id >= 0 && libIsOp(id) && id2 >= 0) return Label(head.c_str()) + "  control, " + fieldTypeName(id2, 0);
            if (id >= 0 && !libIsOp(id) && lib(id).cat != Cat::Control) {
                Label l = Label(head.c_str()) + "  ";
                for (int i = 0; partOf(in.c_str(), i + 1, false, a, b); i++) l = l + (i ? ", " : "") + fieldTypeName(id, i);
                return l;
            }
        }
    }
    return note.empty() ? Label(code.c_str()) : Label(code.c_str()) + "  " + note;
}

void Editor::fieldAdd(int id, int arg, int a, int b) {
    if (fieldN_ == kFields || b <= a) return;
    int i = fieldN_++;
    for (; i > 0 && fields_[i - 1].a > a; i--) fields_[i] = fields_[i - 1];
    fields_[i].a = (int16_t)a, fields_[i].b = (int16_t)b;
    fields_[i].id = (int16_t)id, fields_[i].arg = (int8_t)arg;
}

void Editor::fieldDrop(int i) {
    for (; i + 1 < fieldN_; i++) fields_[i] = fields_[i + 1];
    fieldN_--;
}

// A choice that is code itself, (fast 2), (# crush 4), (range 200 4000 sine):
// its parts are placeholders in turn.
void Editor::fieldNest(int a, int b) {
    if (b - a < 3 || text_[a] != '(' || text_[b - 1] != ')') return;
    const Text in(text_ + a + 1, b - a - 2);
    int x, y, c, d;
    if (!partOf(in.c_str(), 0, false, x, y) || !partOf(in.c_str(), 1, false, c, d)) return;
    const int id = libFind(in.c_str() + x, y - x), id2 = libFind(in.c_str() + c, d - c);
    a++;
    if (id2 >= 0 && libIsOp(id2)) return fieldAdd(id2, 0, a + x, a + y);  // 0.25 ~>
    if (id >= 0 && libIsOp(id)) {
        if (id2 < 0 || lib(id2).cat != Cat::Control) return;
        fieldAdd(id2, kArgName, a + c, a + d);
        if (partOf(in.c_str(), 2, false, x, y)) fieldAdd(id2, 0, a + x, a + y);
        return;
    }
    if (id < 0 || lib(id).cat == Cat::Control) return;
    for (int i = 0; i < fnArgs(id) && partOf(in.c_str(), i + 1, false, x, y); i++) fieldAdd(id, i, a + x, a + y);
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
    Text t;
    Label note;
    for (int arg = 0; a + 1 < b; a++) {
        if (text_[a] != '?' || text_[a + 1] != '?') continue;
        const int k = arg++;
        bool found = false;
        for (int i = -1; !found && fieldChoice(id, k, a, i, t, note); i++) found = fieldFits(a, a + 2, t);
        if (!found) t = "_";
        textCut(a, a + 2);
        if (!textPut(a, t.c_str())) return;
        b += t.size() - 2;
        fieldAdd(id, k, a, a + t.size());
        a += t.size() - 1;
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
    Label note;
    menuSel_ = 0;
    int b = f.b;
    if (f.arg == kArgName && i + 1 < fieldN_ && fields_[i + 1].id == f.id) b = fields_[i + 1].b;  // the value goes with it
    const Text now(text_ + f.a, f.b - f.a);
    bool here = false;
    for (int k = 0; menu_.size() < kOffers && fieldChoice(f.id, f.arg, f.a, k, t, note); k++) {
        if (f.arg == kArgName && note == now.c_str()) t.assign(text_ + f.a, b - f.a);  // the one that is there
        if (f.arg == kArgName && b == f.b) t = Text(note.c_str());
        if (!fieldFits(f.a, b, t) || !offer(f.a, b, t, false)) continue;
        menu_.back().label = f.arg == kArgName ? note : fieldLabel(t, note);
        if (!here && (f.arg == kArgName ? note == now.c_str() : sameChoice(t, now, false))) menuSel_ = menu_.size() - 1, here = true;
    }
    if (!here && !menu_.empty() && now != "_" && offer(f.a, b, Text(text_ + f.a, b - f.a), false)) {  // what is there, first
        for (int k = menu_.size() - 1; k > 0; k--) menuTmp_ = menu_[k], menu_[k] = menu_[k - 1], menu_[k - 1] = menuTmp_;
        menu_[0].label = f.arg == kArgName ? Label(now.c_str()) : fieldLabel(now, Label());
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
    if (at >= 0) return fieldTake(Text(text_ + a, b - a), a, b), true;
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
    if (cur_.arg == kArgName) {  // another control: with its own usual value, if that wasn't touched
        const int id = libFind(t.c_str(), t.size());
        for (int i = 0; id >= 0 && id != cur_.id && lib(id).cat == Cat::Control && i < fieldN_; i++) {
            const Field v = fields_[i];
            Text val;
            if (v.id != cur_.id || v.arg || v.a < b) continue;
            if (!controlUsual(id, fieldOp(cur_.a, false), val)) break;
            const Field was = cur_;
            textCut(v.a, v.b);
            if (!textPut(v.a, val.c_str())) return;
            cur_ = was, curOn_ = true;
            fieldAdd(id, 0, v.a, v.a + val.size());
            break;
        }
        return;
    }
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
// What goes in may have placeholders of its own; they are next.
void Editor::fieldTake(const Text& code, int a, int b) {
    int at = fieldAt(std::min(anchor_, caret_), std::max(anchor_, caret_));
    if (at < 0) at = fieldAt(a, b);
    if (at < 0) return;
    const Field f = fields_[at];
    const bool name = f.arg == kArgName, whole = b > f.b;
    if (code.size() == b - a && !strncmp(code.c_str(), text_ + a, (size_t)(b - a))) {
        fieldDrop(at);
    } else {
        textCut(a, b);
        if (!textPut(a, code.c_str())) return;
        const int sp = code.find(" ");
        if (name && whole && sp > 0) fieldAdd(libFind(code.c_str(), sp), 0, a + sp + 1, a + code.size());
    }
    curOn_ = false;
    const int e = a + code.size();
    const FieldKind k = name ? kFWord : kindOf(f.id, f.arg);
    if (k == kFChange || k == kFNumber) fieldNest(a, e);
    textStop();
    textChanged();
    for (int i = 0; i < fieldN_; i++)
        if (fields_[i].a >= a) return fieldGo(i);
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
