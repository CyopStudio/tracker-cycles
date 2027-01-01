// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See encoders.h.
#include "encoders.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "library.h"
#include "midi_ident.h"

#if defined(__arm__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif

namespace tc {

EncoderState gEncoders[kEncoders];

namespace {

// (in files, see encodersWrite: the numbers stay; new ones go before Param)
enum Scale : uint8_t { Raw, Unit, Zero, Gain, Count, Every, Segment, EuclidK, EuclidN, Semis, N, Ladder, Low, High, Band,
                       Crush, Cc, Bend, Param };
// lo..hi in `steps` clicks, starting at step `start`; values are multiples of
// (hi - lo) / steps when whole, else there are five fine steps in each.
struct ScaleDef {
    int32_t lo, hi;
    int16_t steps, start;
    bool whole;
};
const ScaleDef kScales[] = {
    {0, 1, 20, 10, false},  // Raw: as it stands, in range / a sum
    {0, 1, 20, 10, false},  // Unit
    {0, 1, 20, 0, false},   // Zero: effects that are off at first
    {0, 2, 40, 20, false},  // Gain (0..1.5: see scaleDef)
    {1, 8, 7, 0, true},     // Count
    {0, 8, 8, 0, true},     // Every: 0 = never
    {1, 16, 15, 3, true},   // Segment
    {1, 8, 7, 2, true},     // EuclidK
    {1, 16, 15, 7, true},   // EuclidN
    {-12, 12, 24, 12, true},  // Semis
    {0, 15, 15, 0, true},   // N
    {0, 7, 7, 3, true},     // Ladder: kRungs
    {0, 117, 117, 117, false},  // Low: semitones from 20 Hz, fully open
    {0, 117, 117, 0, false},    // High
    {0, 117, 117, 68, false},   // Band: from 1 kHz
    {1, 16, 15, 15, true},  // Crush: off
    {0, 127, 127, 64, true},  // Cc
    {-8192, 8192, 64, 32, true},  // Bend: none
};
const Q kRungs[] = {{1, 4}, {1, 2}, {3, 4}, {1, 1}, {3, 2}, {2, 1}, {3, 1}, {4, 1}};

// the ranges of the devices' parameters in use (Param's index)
constexpr int kRanges = 32;
struct ParamRange {
    float lo, hi;
};
ParamRange gRange[kRanges];
int gRanges = 0;
const IdentitySet* gIdents = nullptr;

struct Owner {
    const char* name;
    uint8_t arg;  // 1-based, 0: any
    Scale scale;
};
const Owner kOwners[] = {
    {"every", 1, Every},       {"every'", 1, Every},      {"euclid", 1, EuclidK},   {"euclidInv", 1, EuclidK},
    {"euclidFull", 1, EuclidK}, {"euclidOff", 1, EuclidK}, {"eoff", 1, EuclidK},     {"euclid", 2, EuclidN},
    {"euclidInv", 2, EuclidN}, {"euclidFull", 2, EuclidN}, {"euclidOff", 2, EuclidN}, {"eoff", 2, EuclidN},
    {"euclidOff", 3, Every},   {"eoff", 3, Every},        {"segment", 1, Segment},  {"ply", 1, Count},
    {"whenmod", 1, Count},     {"whenmod", 2, Every},     {"fast", 1, Ladder},      {"slow", 1, Ladder},
    {"hurry", 1, Ladder},      {"degradeBy", 1, Zero},    {"sometimesBy", 1, Zero}, {"someCyclesBy", 1, Zero},
    {"note", 0, Semis},        {"up", 0, Semis},          {"n1", 0, Semis},         {"n2", 0, Semis},
    {"n", 0, N},               {"gain", 0, Gain},         {"cutoff", 0, Low},       {"lpf", 0, Low},
    {"hpf", 0, High},          {"hcutoff", 0, High},      {"bandf", 0, Band},       {"bpf", 0, Band},
    {"resonance", 0, Zero},    {"lpq", 0, Zero},          {"hpq", 0, Zero},         {"hresonance", 0, Zero},
    {"room", 0, Zero},         {"delay", 0, Zero},        {"shape", 0, Zero},       {"distort", 0, Zero},
    {"begin", 0, Zero},        {"crush", 0, Crush},       {"ccv", 0, Cc},           {"ccn", 0, Cc},
    {"miditouch", 0, Cc},      {"progNum", 0, Cc},        {"midibend", 0, Bend},
};

bool ownRange(int i, uint32_t scale) { return gEncoders[i].hi && gEncoders[i].rangeOf == (uint8_t)scale; }

ScaleDef scaleDef(int i, uint32_t scale) {
    const uint8_t s = (uint8_t)scale;
    if (ownRange(i, scale)) {
        const EncoderState& e = gEncoders[i];
        const int32_t d = e.hi - e.lo;
        int lead = e.hi;
        while (lead >= 10) lead /= 10;
        const bool whole = kScales[s].whole && s != Ladder;
        const int n = whole ? (d > 127 ? 100 : d) : (lead == 3 ? 30 : lead == 5 ? 25 : 20) * (e.lo < 0 ? 2 : 1);
        return ScaleDef{e.lo, e.hi, (int16_t)n, 0, whole};
    }
    if (s >= Param) {
        const ParamRange& r = gRange[(scale >> 8) % kRanges];
        const float d = fabsf(r.hi - r.lo);
        const int n = d < 5 ? 20 : d > 127 ? 127 : (int)(d + 0.5f);
        return ScaleDef{0, 1, (int16_t)n, (int16_t)((n + 1) / 2), d >= 5 && d <= 127};
    }
    ScaleDef d = kScales[s];
    if (s == Gain) d.steps = 30;  // the same 0.05 steps, to 1.5
    return d;
}

// argument `arg` (1-based) of library entry `id` is a whole number
bool wholeArg(int id, int arg) {
    const LibEntry& e = lib(id);
    if (!strcmp(e.name, "ply") || !strcmp(e.name, "segment") || !strcmp(e.name, "whenmod") || !strcmp(e.name, "n"))
        return arg == 1 || (arg == 2 && e.name[0] == 'w');
    const char* c = strstr(e.sig, "=> ");
    c = c ? c + 3 : e.sig;
    int depth = 0;
    for (int i = 1; *c; c++) {
        if (i == arg && depth == 0) return !strncmp(c, "Pat Int ", 8) || !strncmp(c, "Int ", 4);
        if (*c == '(' || *c == '[') depth++;
        if (*c == ')' || *c == ']') depth--;
        if (depth == 0 && c[0] == '-' && c[1] == '>') i++, c += 2;
    }
    return false;
}

// What `x` is an argument of: the library entry and which argument; -1: nothing
int ownerOf(const Program& p, uint16_t x, int& arg, uint16_t par = 0) {
    if (!par) par = p.parentOf(x);
    if (!par) return -1;
    const Node& pn = p.at(par);
    if (pn.kind == Kind::App) {
        if (pn.first == x || p.at(pn.first).kind != Kind::Fn) return -1;
        arg = 0;
        for (uint16_t c = pn.first; c && c != x; c = p.at(c).next) arg++;
        return (int)p.at(pn.first).a;
    }
    if ((pn.kind == Kind::Op || pn.kind == Kind::SectionR) && pn.first == x) {  // 0.25 ~> x
        const char* op = lib((int)pn.a).name;
        arg = 1;
        if (!strcmp(op, "<~") || !strcmp(op, "~>")) return (int)pn.a;
    }
    return -1;
}

uint32_t paramScale(const char* name) {
    ParamRange r{0, 127};
    for (int i = 0; gIdents && i < gIdents->count(); i++)
        if (const IdentParam* q = gIdents->at(i).param(name)) {
            r.lo = q->lo;
            r.hi = q->hi;
            break;
        }
    int k = 0;
    while (k < gRanges && (gRange[k].lo != r.lo || gRange[k].hi != r.hi)) k++;
    if (k == kRanges) k = 0;
    else if (k == gRanges) gRanges++;
    gRange[k] = r;
    return Param | (uint32_t)k << 8;
}

bool literal(const Program& p, uint16_t n, float& v) {
    while (n && (p.at(n).kind == Kind::Mini || (p.at(n).kind == Kind::MSeq && !p.at(p.at(n).first).next))) n = p.at(n).first;
    if (!n || (p.at(n).kind != Kind::Num && p.at(n).kind != Kind::MNum)) return false;
    const Rational r = nodeRational(p.at(n));
    v = (float)r.num / (float)r.den;
    return true;
}

// i: the encoder (x: where it is, or the let it is in); par, up: x's parent
// and that one's, 0: looked up
EncoderUse useAt(const Program& p, uint16_t x, bool midi, int i, uint16_t par = 0, uint16_t up = 0) {
    EncoderUse u;
    u.node = x;
    int arg = 0;
    const int id = ownerOf(p, x, arg, par);
    const char* name = id < 0 ? "" : lib(id).name;
    Scale s = Raw;
    if (id >= 0 && strcmp(name, "range") && strcmp(name, "rangex") && strcmp(name, "toScale") && strcmp(name, "scale")) {
        u.owner = name;
        s = lib(id).cat == Cat::Signal || lib(id).cat == Cat::Operator ? Unit : wholeArg(id, arg) ? Count : Unit;
        for (const Owner& o : kOwners)
            if ((!o.arg || o.arg == arg) && !strcmp(o.name, name)) s = o.scale;
        u.scale = s;
        if (midi && (id >= libStaticCount() || (s != N && s != Semis && s != Gain && libIsDeviceParam(id)))) u.scale = paramScale(name);
    } else if (arg == 3 && id >= 0 && !ownRange(i, Raw)) {  // range lo hi E1: a click is 1 on a range of whole numbers
        if (!par) par = p.parentOf(x);
        float lo, hi;
        if (literal(p, p.child(par, 1), lo) && literal(p, p.child(par, 2), hi)) {
            const float d = fabsf(hi - lo);
            if (d >= 2) u.steps = d > 50 ? 50 : (int)(d + 0.5f);
            int a = 0;
            const int out = ownerOf(p, par, a, up);  // `ply (range 1 8 E1)`
            if (out >= 0) u.owner = lib(out).name, u.whole = wholeArg(out, a);
        }
        return u;
    }
    const ScaleDef d = scaleDef(i, u.scale);
    u.steps = d.steps;
    u.whole = d.whole;
    return u;
}

EncoderUse findUse(const Program& p, uint16_t n, int i, bool midi, int lets) {
    EncoderUse u;
    const Node& nd = p.at(n);
    if (encoderOf(p, n) == i) return useAt(p, n, midi, i);
    if (nd.kind == Kind::Var && lets < 8) {
        const uint16_t e = p.varExpr(n);
        if (!e) return u;
        if (encoderOf(p, e) != i) return findUse(p, e, i, midi, lets + 1);
        u = useAt(p, n, midi, i);  // `let x = E1`: x's place says what it means
        u.node = e;
        return u;
    }
    for (uint16_t c = nd.first; c && !u.node; c = p.at(c).next) u = findUse(p, c, i, midi, lets);
    return u;
}

uint32_t maskOf(const Program& p, uint16_t n, int lets) {
    const int i = encoderOf(p, n);
    if (i >= 0) return 1u << i;
    if (p.at(n).kind == Kind::Var) {
        const uint16_t e = lets < 8 ? p.varExpr(n) : 0;
        return e ? maskOf(p, e, lets + 1) : 0;
    }
    uint32_t m = 0;
    for (uint16_t c = p.at(n).first; c; c = p.at(c).next) m |= maskOf(p, c, lets);
    return m;
}

float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

}  // namespace

int encoderLib(int i) {
    static int first = -1;
    if (first < 0) first = libFind("E1", 2);
    return first + i;
}

int encoderOf(const Program& p, uint16_t n) {
    if (p.at(n).kind != Kind::Fn) return -1;
    const int i = (int)p.at(n).a - encoderLib(0);
    return i >= 0 && i < kEncoders ? i : -1;
}

EncoderUse encoderUse(const Program& p, uint16_t n) {
    const int i = encoderOf(p, n);
    const uint16_t par = p.parentOf(n);
    uint16_t b = n;
    while (const uint16_t up = b == n ? par : p.parentOf(b)) b = up;
    const bool block = p.at(b).kind == Kind::Block;
    if (block && par == b && p.isLet(b))  // `let x = E1`: where x is used
        for (int k = 0; k < p.allBlockCount(); k++) {
            const uint16_t x = p.allBlockAt(k);
            if (p.isLet(x) || !p.at(x).first) continue;
            const EncoderUse u = findUse(p, p.at(x).first, i, p.blockSlot(x) >= kSampleSlots, 0);
            if (u.node == n) return u;
        }
    return useAt(p, n, block && !p.isLet(b) && p.blockSlot(b) >= kSampleSlots, i, par);
}

int encoderNumber(float v, char* buf, int cap) {
    const float x = fabsf(v);
    int d = x < 10 ? 4 : x < 100 ? 3 : x < 1000 ? 2 : x < 10000 ? 1 : 0, p = 1;  // what a float holds
    for (int i = 0; i < d; i++) p *= 10;
    int k = (int)(x * (float)p + 0.5f);
    const char* sign = v < 0 && k ? "-" : "";
    for (; d && k % 10 == 0; k /= 10, p /= 10) d--;
    return d ? snprintf(buf, (size_t)cap, "%s%d.%0*d", sign, k / p, d, k % p) : snprintf(buf, (size_t)cap, "%s%d", sign, k);
}

int encoderText(const Program& p, uint16_t n, uint16_t up, uint16_t up2, bool midi, char* buf, int cap) {
    const int i = encoderOf(p, n);
    if (p.at(n).flags & kEncValue) {  // just parsed (another device's code): as it says there
        float v;
        memcpy(&v, &p.at(n).b, sizeof v);
        int k = snprintf(buf, (size_t)cap, "E%d(", i + 1);
        k += encoderNumber(v, buf + k, cap - k);
        return k + snprintf(buf + k, (size_t)(cap - k), ")");
    }
    const bool known = up && p.at(up).kind != Kind::Block;
    const EncoderUse u = known ? useAt(p, n, midi, i, up, up2) : encoderUse(p, n);
    int k = snprintf(buf, (size_t)cap, "E%d(", i + 1);
    k += encoderNumber(num(encoderValue(i, u.scale)), buf + k, cap - k);
    buf[k++] = ')';
    buf[k] = 0;
    return k;
}

int encodersTyped(Program& p, uint16_t n, EncoderTyped* out, int cap) {
    if (!n) return 0;
    Node& nd = p.at(n);
    int k = 0;
    if (encoderOf(p, n) >= 0) {
        if (cap > 0) {
            out[0].node = n;
            out[0].typed = nd.flags & kEncValue;
            memcpy(&out[0].value, &nd.b, sizeof(float));
        }
        k = 1;
        nd.flags &= (uint16_t)~kEncValue;
        nd.b = 0;
    }
    for (uint16_t c = nd.first; c; c = p.at(c).next) {
        const bool room = k < cap;
        k += encodersTyped(p, c, room ? out + k : nullptr, room ? cap - k : 0);
    }
    return k;
}

EncoderUse findEncoder(const Program& p, uint16_t root, int i, bool midi) {
    return root ? findUse(p, root, i, midi, 0) : EncoderUse();
}

uint32_t encodersIn(const Program& p, uint16_t root) { return root ? maskOf(p, root, 0) : 0; }

void encoderIdentities(const IdentitySet* ids) { gIdents = ids; }

static void annotate(Program& live, uint16_t n, bool midi) {
    if (encoderOf(live, n) >= 0) {
        live.at(n).b = useAt(live, n, midi, encoderOf(live, n)).scale;
        return;
    }
    for (uint16_t c = live.at(n).first; c; c = live.at(c).next) {
        annotate(live, c, midi);
        const Kind k = live.at(c).kind;
        int arg = 0;
        const int id = k == Kind::App || k == Kind::Op ? ownerOf(live, c, arg) : -1;
        if (id >= 0 && wholeArg(id, arg)) live.at(c).flags |= kEncRound;
    }
}

void encoderAnnotate(Program& live, uint16_t root, bool midi) {
    if (!encodersIn(live, root)) return;
    annotate(live, root, midi);
}

void encoderToNumber(Program& p, uint16_t n, float value) {
    Node& nd = p.at(n);
    const float x = fabsf(value);  // (the digits of encoderNumber)
    int dec = x < 10 ? 4 : x < 100 ? 3 : x < 1000 ? 2 : x < 10000 ? 1 : 0, den = 1;
    for (int i = 0; i < dec; i++) den *= 10;
    int32_t k = (int32_t)(x * (float)den + 0.5f);
    for (; dec && k % 10 == 0; k /= 10, den /= 10) dec--;
    for (uint16_t c = nd.first, next; c; c = next) next = p.at(c).next, p.at(c).next = 0, p.freeTree(c);
    nd.first = 0;
    nd.kind = Kind::Num;
    nd.flags &= kBreak;
    setNodeRational(nd, makeRational(value < 0 ? -k : k, den), dec);
    if (value < 0 && k) nd.flags |= kNegParen;
}

void encodersToNumbers(Program& p, uint16_t n, uint32_t which, bool midi, bool live) {
    const Node& nd = p.at(n);
    const int i = encoderOf(p, n);
    if (i >= 0) {
        if (which >> i & 1) encoderToNumber(p, n, num(encoderValue(i, live ? nd.b : useAt(p, n, midi, i).scale)));
        return;
    }
    const uint16_t x = !live && nd.kind == Kind::App && p.childCount(n) == 4 ? p.child(n, 3) : 0;
    const int r = x ? encoderOf(p, x) : -1;
    float lo, hi;
    int arg = 0;
    if (r >= 0 && (which >> r & 1) && literal(p, p.child(n, 1), lo) && literal(p, p.child(n, 2), hi)) {
        const int f = ownerOf(p, x, arg), out = ownerOf(p, n, arg);
        if (f >= 0 && !strcmp(lib(f).name, "range") && out >= 0 && wholeArg(out, arg))
            return encoderToNumber(p, n, floorf(lo + (hi - lo) * encoderPos(r, Raw) + 0.5f));
    }
    for (uint16_t c = nd.first; c; c = p.at(c).next) encodersToNumbers(p, c, which, midi, live);
}

float encoderPos(int i, uint32_t scale) {
    const EncoderState& e = gEncoders[i];
    if (e.turned && !e.atStart) return e.pos;
    if (e.ownStart) return e.start;
    const ScaleDef d = scaleDef(i, scale);
    return (float)d.start / (float)d.steps;
}

Val encoderValue(int i, uint32_t scale) {
    const float pos = encoderPos(i, scale);
    const ScaleDef d = scaleDef(i, scale);
    const int per = d.whole ? 1 : 5, n = d.steps * per;  // steps in all, the fine ones counted
    const int k = (int)(pos * (float)n + 0.5f);
    Val v;
    v.t = VT::Num;
    const float at = pos * (float)n;
    const bool own = ownRange(i, scale);
    // it took a number's place: that number
    const bool between = (!d.whole || ((uint8_t)scale == Semis && !(gEncoders[i].turned && !gEncoders[i].atStart)) || own) && fabsf(at - (float)k) > 0.01f;
    if (own || (between && (uint8_t)scale == Semis)) {
        const float x = (float)d.lo + pos * (float)(d.hi - d.lo);
        if (between && d.whole && (uint8_t)scale != Semis) v.q = qint((int64_t)floorf(x + 0.5f));
        else if (between) return v.fl = x, v;
        else v.q = qlazy((int64_t)d.lo * n + (int64_t)k * (d.hi - d.lo), n);
        v.exact = true;
        return v;
    }
    switch ((uint8_t)scale) {
        case Raw: v.fl = pos; return v;
        case Low:
        case High:
        case Band: v.fl = (float)(int)(20.0f * powf(2.0f, (between ? at : (float)k) / 60.0f) + 0.5f); return v;
        case Unit:
        case Zero:
        case Gain:
            if (between) return v.fl = at / 100.0f, v;
            v.q = qlazy(k, 100);
            break;
        case Ladder: v.q = kRungs[k > 7 ? 7 : k]; break;
        case Param: {
            const ParamRange& r = gRange[(scale >> 8) % kRanges];
            v.fl = r.lo + (r.hi - r.lo) * (float)k / (float)n;
            return v;
        }
        default: v.q = qint(d.lo + k * (d.hi - d.lo) / n); break;
    }
    v.exact = true;
    return v;
}

void encoderLearn(int i, const EncoderUse& u, float value) {
    EncoderState& e = gEncoders[i];
    e = EncoderState{};
    e.ownStart = true;
    const uint8_t s = (uint8_t)u.scale;
    ScaleDef d = scaleDef(i, u.scale);
    const float top = s == Gain ? 1.5f : (float)d.hi;
    switch (s) {
        case Low:
        case High:
        case Band: e.start = value > 20 ? clamp01(log2f(value / 20.0f) * 12.0f / 117.0f) : 0; return;
        case Ladder:
            for (int k = 0; k < 8; k++)
                if (fabsf((float)kRungs[k].n / (float)kRungs[k].d - value) < 0.001f) return (void)(e.start = (float)k / 7.0f);
            break;
        case Crush:
        case Cc:
        case Bend: e.start = clamp01((value - (float)d.lo) / (float)(d.hi - d.lo)); return;
        default:
            if (s >= Param) {
                const ParamRange& r = gRange[(u.scale >> 8) % kRanges];
                e.start = r.hi == r.lo ? 0 : clamp01((value - r.lo) / (r.hi - r.lo));
                return;
            }
            if (value < (float)d.lo || value > top) break;
            e.start = (value - (float)d.lo) / (top - (float)d.lo);
            return;
    }
    // outside: 0..hi (-hi..hi for a negative one), hi = 1, 2, 3, 5, 10, 20, ... with some room
    static const int kLead[] = {1, 2, 3, 5};
    const float want = fabsf(value) * 1.2f;
    int32_t hi = 1;
    for (int32_t ten = 1; ten <= 100000 && (float)hi < want; ten *= 10)
        for (int k = 0; k < 4 && (float)hi < want; k++) hi = kLead[k] * ten;
    e.rangeOf = s;
    e.hi = hi;
    e.lo = value < 0 || s == Semis ? -hi : d.whole && s != Ladder && d.lo > 0 && hi < 100 ? 1 : 0;
    e.start = clamp01((value - (float)e.lo) / (float)(e.hi - e.lo));
}

bool encoderTurn(int i, const EncoderUse& u, int clicks, bool fine, uint32_t ms) {
    static uint32_t last[kEncoders];
    EncoderState& e = gEncoders[i];
    const uint32_t gap = (ms - last[i]) / (uint32_t)(clicks ? abs(clicks) : 1);  // per click
    last[i] = ms;
    int mult = 1;
    if (!fine && u.steps > 24 && gap < 60) mult = gap < 30 && u.steps > 60 ? 4 : 2;
    const int per = u.whole ? 1 : 5;
    const float n = (float)(u.steps * per);
    const float from = encoderPos(i, u.scale);
    const float pos = clamp01((floorf(from * n + 0.5f) + (float)(clicks * mult * (fine ? 1 : per))) / n);
    const bool was = e.turned && !e.atStart;
    e.pos = pos;
    e.turned = true;
    e.atStart = false;
    return pos != from || !was;
}

bool encoderPush(int i) {
    EncoderState& e = gEncoders[i];
    if (!e.turned) return false;
    e.atStart = !e.atStart;
    return true;
}

int encodersWrite(const EncoderState* e, char* buf, int cap) {
    auto put = [&](int n, float v) { return n + snprintf(buf + n, (size_t)(cap - n), "%d.%04d", (int)(v * 10000 + 0.5f) / 10000, (int)(v * 10000 + 0.5f) % 10000); };
    int n = 0;
    buf[0] = 0;
    for (int i = 0; i < kEncoders && n < cap - 48; i++) {
        if (!e[i].turned && !e[i].ownStart) continue;
        n += snprintf(buf + n, (size_t)(cap - n), "%s%d=%s", n ? " " : "-- encoders: ", i + 1, e[i].atStart ? "~" : "");
        if (e[i].turned) n = put(n, e[i].pos);
        if (e[i].ownStart) buf[n++] = '/', n = put(n, e[i].start);
        if (e[i].hi) n += snprintf(buf + n, (size_t)(cap - n), "r%d:%d:%d", (int)e[i].rangeOf, (int)e[i].lo, (int)e[i].hi);
    }
    return n;
}

bool encodersRead(EncoderState* e, const char* s, int len) {
    static const char kHead[] = "-- encoders: ";
    const int h = (int)sizeof kHead - 1;
    if (len < h || memcmp(s, kHead, (size_t)h)) return false;
    int i = h;
    auto number = [&]() {  // 0..1
        float v = 0, unit = 1;
        bool dot = false;
        for (; i < len && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.'); i++) {
            if (s[i] == '.') dot = true;
            else if (dot) v += (unit *= 0.1f) * (float)(s[i] - '0');
            else v = v * 10 + (float)(s[i] - '0');
        }
        return clamp01(v);
    };
    while (i + 1 < len) {
        const int k = s[i] - '1';
        if (k < 0 || k >= kEncoders || s[i + 1] != '=') {
            i++;
            continue;
        }
        i += 2;
        EncoderState x{};
        if (i < len && s[i] == '~') x.atStart = true, i++;
        if (i < len && s[i] != '/') x.pos = number(), x.turned = true;
        if (i < len && s[i] == '/') i++, x.start = number(), x.ownStart = true;
        if (i < len && s[i] == 'r') {
            long r[3] = {0, 0, 0};
            for (int k = 0; k < 3 && i < len; k++) {
                const bool neg = ++i < len && s[i] == '-';
                for (i += neg; i < len && s[i] >= '0' && s[i] <= '9'; i++)
                    if (r[k] < 1000000) r[k] = r[k] * 10 + (s[i] - '0');
                if (neg) r[k] = -r[k];
            }
            if (r[0] >= 0 && r[0] < Param && r[2] > 0 && r[1] < r[2]) x.rangeOf = (uint8_t)r[0], x.lo = (int32_t)r[1], x.hi = (int32_t)r[2];
        }
        e[k] = x;
    }
    return true;
}

}  // namespace tc

#if defined(__arm__)
#pragma GCC pop_options
#endif
