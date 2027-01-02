// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Pads: entering numbers / notes / instruments, chords, steps, and the
// Note / Instrument jumps to the block's n / s pattern.
#include "editor_impl.h"
#include "../core/engine.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {

bool Editor::padNumeric() const {
    if (menuOpen_ || !cursor_) return false;
    if (const int bare = bareLetPads()) return bare == 1;  // a bare "..." let: by its steps
    const Node& n = prog_->at(cursor_);
    // a number argument, the quotes of a numeric pattern, or anything inside
    // them (a step, or a group like <1 2> / 0 .. 7, which gets replaced)
    if (!(n.kind == Kind::Num || n.kind == Kind::Mini || isMiniKind(n.kind))) return false;
    return n.type == kTyPatBase + (int)Base::Time || n.type == kTyPatBase + (int)Base::Double ||
           n.type == kTyPatBase + (int)Base::Int || n.type == kTyPatBase + (int)Base::Note;
}

// Bool patterns (UI notes 2026-11-22): `acc "0 1"`, `time "1 0 ~"`,
// `struct "t f"`: the cursor on the quotes or anything inside them.
bool Editor::padBool() const {
    if (menuOpen_ || !cursor_) return false;
    const Node& n = prog_->at(cursor_);
    return (n.kind == Kind::Mini || isMiniKind(n.kind)) && n.type == kTyPatBase + (int)Base::Bool;
}

// A Bool step in the pattern's own style: 1 / 0, or t / f when the pattern
// already writes them so.
static const char* boolText(const Program& p, uint16_t at, bool on) {
    uint16_t m = at;
    while (m && p.at(m).kind != Kind::Mini) m = p.parentOf(m);
    struct Find {
        static int style(const Program& p, uint16_t n) {  // 1 digits, 0 letters, -1 none
            if (!n) return -1;
            if (p.at(n).kind == Kind::MBool) return (p.at(n).flags & kDigitStyle) ? 1 : 0;
            for (uint16_t c = p.at(n).first; c; c = p.at(c).next)
                if (int s = style(p, c); s >= 0) return s;
            return -1;
        }
    };
    const bool letters = m && Find::style(p, m) == 0;
    return letters ? (on ? "t" : "f") : (on ? "1" : "0");
}

bool Editor::cursorInt(int& v) const {
    if (!cursor_) return false;
    const Node& n = prog_->at(cursor_);
    if (n.kind == Kind::MNote || n.kind == Kind::MBool) {
        v = (int32_t)n.a;
        return true;
    }
    if ((n.kind == Kind::Num || n.kind == Kind::MNum) && n.b == 1) {
        v = (int32_t)n.a;
        return true;
    }
    return false;
}

bool Editor::cursorRest() const { return cursor_ && prog_->at(cursor_).kind == Kind::MRest; }

// The step a mini node belongs to: climb out of modifier targets (bd in
// bd*2). A range's ends (lo .. hi) are values of their own, so stop there.
uint16_t stepOf(const Program& p, uint16_t n) {
    for (;;) {
        uint16_t par = p.parentOf(n);
        if (!par || !isMiniModifier(p.at(par).kind) || p.at(par).kind == Kind::MRange || p.at(par).first != n)
            return n;
        n = par;
    }
}

// The value to select in a step: descend into modifier targets.
uint16_t ed::valueOf(const Program& p, uint16_t step) {
    while (step && isMiniModifier(p.at(step).kind) && p.at(step).first) step = p.at(step).first;
    return step;
}

void Editor::enterNumber(int v, bool rest) {
    if (!textLeave()) return;
    headGap_ = preSym_ = false;
    padAgain_ = -1;
    if (padBool()) {  // pads 1 / 2 = 0 / 1 (or f / t), pad 48 = a rest
        if (rest) return enterStep("~", "", "~");
        if (v != 0 && v != 1) return error("in a Bool pattern pad 1 = 0, pad 2 = 1, pad 48 = ~");
        const char* b = boolText(*prog_, cursor_, v == 1);
        return enterStep(b, "", b);
    }
    if (!padNumeric()) return error("pads enter numbers inside a numeric pattern");
    Text n = tnum(v);
    if (rest) return enterStep("~", "", "~");
    enterValue(n, v < 0 ? "(" + n + ")" : n);
}

void Editor::enterValue(const Text& mini, const Text& expr) {
    if (entryHeld() && chordHere()) return chordAdd(mini, mini);
    const uint16_t s0 = gapSeq_;
    const int p0 = gapPos_;
    enterStep(mini, expr, mini);
    if (entryDone(s0, p0)) chord_.push_back(mini.c_str());
}

// ---- a MIDI keyboard's keys -------------------------------------------------

static const char* const kPitch[12] = {"c", "cs", "d", "ef", "e", "f", "fs", "g", "af", "a", "bf", "b"};

static Text noteName(int semitones, bool octave = true) {  // Tidal: c5 = c = 0
    const int pc = ((semitones % 12) + 12) % 12, oct = 5 + (semitones - pc) / 12;
    return oct == 5 && !octave ? Text(kPitch[pc]) : Text(kPitch[pc]) + tnum(oct);
}

// The scale's name when node m is the steps of `scale "name" ...`, else nullptr.
static const char* scaleOver(const Program& p, uint16_t m) {
    for (uint16_t up = p.parentOf(m); up; m = up, up = p.parentOf(up)) {
        if (p.at(up).kind != Kind::App) continue;
        const Node& f = p.at(p.at(up).first);
        if (f.kind != Kind::Fn || strcmp(lib((int)f.a).name, "scale") || f.next == m || !f.next) continue;
        uint16_t w = f.next;  // only one plain name: which scale is it now, otherwise?
        while (p.at(w).first && !p.at(p.at(w).first).next && (p.at(w).kind == Kind::Mini || p.at(w).kind == Kind::MSeq))
            w = p.at(w).first;
        return p.at(w).kind == Kind::MWord ? p.str((int)p.at(w).a) : nullptr;
    }
    return nullptr;
}

void Editor::noteKeyDown(int note) {
    if (note < 0 || note > 127 || menuOpen_ || kbdOpen_ || performOpen() || playHeld() || instrHeld()) return;
    textSync();
    bool empty = false;  // nothing between the quotes or brackets yet
    if (textMode()) {
        int a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
        if (!inString(a)) return;
        empty = a == b;
        while (chSpace(text_[a - 1])) a--;
        while (chSpace(text_[b])) b++;
        empty = empty && strchr("\"[<{", text_[a - 1]) && text_[b] && strchr("\"]>}", text_[b]);
    }
    if (!textLeave()) return;  // (it says what is wrong with the text)
    if (empty && gapSeq_)      // it has a ~ now: the note takes its place
        for (int i : {gapPos_, gapPos_ - 1}) {
            const uint16_t c = i >= 0 ? prog_->child(gapSeq_, i) : 0;
            if (!c || prog_->at(c).kind != Kind::MRest) continue;
            cursor_ = c;
            gapSeq_ = 0;
            break;
        }
    if (!cursor_) return;
    const Node& at = prog_->at(cursor_);
    if (at.kind != Kind::Mini && !isMiniKind(at.kind)) return;
    uint16_t m = cursor_;
    while (prog_->at(m).kind != Kind::Mini && prog_->parentOf(m)) m = prog_->parentOf(m);
    const char* scale = at.type == kTyPatBase + (int)Base::Int ? scaleOver(*prog_, m) : nullptr;
    if (at.type != kTyPatBase + (int)Base::Note && bareLetPads() != 1 && !scale)
        return info("notes go into the \"...\" of n, note and up");
    headGap_ = preSym_ = false;
    padAgain_ = -1;
    const int v = note - 60;
    // (in a bare let a name would be an instrument's)
    Text t = at.type == kTyPatBase + (int)Base::Note ? noteName(v) : tnum(v);
    if (scale) {
        const int step = scaleStep(scale, v);
        if (step == kNotInScale) return info(noteName(v) + " isn't in the scale " + scale);
        if (step != kNoScale) t = tnum(step);
    }
    enterValue(t, t);
    heldKeys_[note >> 5] |= 1u << (note & 31);
}

void Editor::noteKeyUp(int note) {
    if (note < 0 || note > 127) return;
    heldKeys_[note >> 5] &= ~(1u << (note & 31));
    if (!entryHeld()) chord_.clear();
}

void Editor::noteKeysUp() {
    memset(heldKeys_, 0, sizeof heldKeys_);
    if (!entryHeld()) chord_.clear();
}

// The control whose string pattern the cursor is in ("s", "drum", "arp" ...),
// or nullptr.
const char* Editor::cursorPatternControl() const {
    if (!cursor_) return nullptr;
    uint32_t key = 2166136261u;
    for (uint32_t v : {changes_, (uint32_t)slot_, (uint32_t)cursor_, (uint32_t)prog_->at(cursor_).type})
        key = (key ^ v) * 16777619u;
    if (patCtlValid_ && key == patCtlKey_ && !prog_->checkpointOpen()) return patCtl_;
    patCtl_ = findPatternControl();
    patCtlKey_ = key;
    patCtlValid_ = true;
    return patCtl_;
}

const char* Editor::findPatternControl() const {
    const Node& n = prog_->at(cursor_);
    if (n.type != kTyPatBase + (int)Base::String) return nullptr;
    if (!(n.kind == Kind::Mini || isMiniKind(n.kind))) return nullptr;
    uint16_t m = cursor_;
    while (m && prog_->at(m).kind != Kind::Mini) m = prog_->parentOf(m);
    uint16_t app = m ? prog_->parentOf(m) : 0;
    if (!app || prog_->at(app).kind != Kind::App) return nullptr;
    const Node& f = prog_->at(prog_->at(app).first);
    return f.kind == Kind::Fn ? lib((int)f.a).name : nullptr;
}

// The control whose pattern holds the cursor, whatever its type ("n1", "n" ...).
const char* Editor::cursorNumberControl() const {
    uint16_t m = cursor_;
    while (m && prog_->at(m).kind != Kind::Mini) m = prog_->parentOf(m);
    const uint16_t app = m ? prog_->parentOf(m) : 0;
    if (!app || prog_->at(app).kind != Kind::App) return nullptr;
    const Node& f = prog_->at(prog_->at(app).first);
    return f.kind == Kind::Fn ? lib((int)f.a).name : nullptr;
}

// Instrument mode: pads are the 48 instrument slots (samples_; MIDI blocks:
// the identities, in a drum pattern the device's drum sounds).
bool Editor::padInstruments() const {
    if (menuOpen_) return false;
    if (const int bare = bareLetPads()) return bare == 2;
    // only the pattern of s / sound / drum (not arp "up", scale "major", ...)
    const char* name = cursorPatternControl();
    if (!name) return false;
    if (!strcmp(name, "drum")) return midiSlot();
    return strcmp(name, "s") == 0 || strcmp(name, "sound") == 0;
}

const char (*Editor::sounds() const)[16] {
    if (!midiSlot()) return samples_;
    const char* here = cursorPatternControl();
    if (!here || strcmp(here, "drum") != 0) return midiNames_;
    // the block's drum machine's sounds (kept while the code and block stand)
    uint32_t key = 2166136261u;
    for (uint32_t v : {changes_, (uint32_t)slot_, (uint32_t)prog_->block[slot_], (uint32_t)(uintptr_t)ids_})
        key = (key ^ v) * 16777619u;
    if (drumValid_ && key == drumKey_ && !prog_->checkpointOpen()) return drumNames_;
    const Identity* bi = blockIdentity();
    if (!drumValid_ || bi != drumIdent_) {
        memset(drumNames_, 0, sizeof drumNames_);
        if (bi)
            for (int i = 0; i < bi->ndrums && i < kInstrumentSlots; i++) memcpy(drumNames_[i], bi->drums[i].name, 16);
    }
    drumIdent_ = bi;
    drumKey_ = key;
    drumValid_ = true;
    return drumNames_;
}

bool Editor::cursorOnSample() const {
    return cursor_ && prog_->at(cursor_).kind == Kind::MWord && padInstruments();
}

// as cursorInsert / doInsert decide
bool Editor::insertAddsBlock() const {
    if (menuOpen_ || kbdOpen_ || gapSeq_ || !cursor_ || cps_) return false;
    if (cursorMode_ && (headGap_ || preSym_)) return false;
    return prog_->at(cursor_).kind == Kind::Block;
}

int Editor::cursorInstrument() const {
    if (!cursor_ || prog_->at(cursor_).kind != Kind::MWord) return -1;
    const char* w = prog_->str((int)prog_->at(cursor_).a);
    const char(*names)[16] = sounds();  // once (1.1 notes: per name it stalled MIDI blocks' pad lights)
    for (int i = 0; i < kInstrumentSlots; i++)
        if (!strcmp(names[i], w)) return i;
    return -1;
}

void Editor::enterInstrument(int i) {
    if (!textLeave()) return;
    headGap_ = preSym_ = false;
    padAgain_ = -1;
    if (!padInstruments()) return error("pads pick instruments inside an s pattern");
    const char(*names)[16] = sounds();
    if (i < 0 || i >= kInstrumentSlots || !names[i][0])
        return error(names == drumNames_ ? "the device has no drum sound on pad " + tnum(i + 1)
                     : midiSlot() ? "no MIDI identity on pad " + tnum(i + 1) + " (project folder/Midi/*.txt)"
                                           : "instrument slot " + tnum(i + 1) + " is empty");
    if (entryHeld() && chordHere()) return chordAdd(names[i], names[i]);
    const uint16_t s0 = gapSeq_;
    const int p0 = gapPos_;
    enterStep(names[i], "", names[i]);
    if (entryDone(s0, p0)) chord_.push_back(names[i]);
}

// ---- chords (held pads, Shift+Note) ----------------------------------------

void Editor::entryPadDown(int pad) {
    if (pad >= 0 && pad < 64) heldPads_ |= (uint64_t)1 << pad;
}

void Editor::entryPadUp(int pad) {
    if (pad >= 0 && pad < 64) heldPads_ &= ~((uint64_t)1 << pad);
    if (!entryHeld()) chord_.clear();  // all up: the chord is done
}

// The cursor is still in the gap after the step the held pads entered.
bool Editor::chordHere() const {
    return !chord_.empty() && gapSeq_ && gapSeq_ == chordSeq_ && gapPos_ == chordPos_ && gapPos_ > 0 &&
           !menuOpen_;
}

// A pad entry ended in a gap it moved (a step entered): the start of a chord
// if more pads come while this one is held.
bool Editor::entryDone(uint16_t seq0, int pos0) {
    chord_.clear();
    if (!gapSeq_ || (gapSeq_ == seq0 && gapPos_ == pos0) || listGap() || gapPos_ < 1) return false;
    // only a plain value (not the range or group the pads just ended)
    const Kind k = prog_->at(prog_->child(gapSeq_, gapPos_ - 1)).kind;
    if (k != Kind::MNum && k != Kind::MNote && k != Kind::MWord) return false;
    chordSeq_ = gapSeq_;
    chordPos_ = gapPos_;
    return true;
}

// A pad while another is held: the step before the gap becomes the stack of
// every held pad's value, "[0,4,7]"; the cursor stays in the gap.
void Editor::chordAdd(const Text& code, const Label& label) {
    if (chord_.size() >= chord_.capacity()) return error("a chord takes at most 8 notes");
    for (const auto& c : chord_)
        if (code == c.c_str()) return info("already in the chord: " + label);
    chord_.push_back(code.c_str());
    Text st = "[";
    for (int i = 0; i < chord_.size(); i++) st = st + (i ? "," : "") + chord_[i].c_str();
    st = st + "]";
    const uint16_t seq = gapSeq_;
    const int pos = gapPos_;
    EditSpec sp = spec(EditKind::Replace, prog_->child(seq, pos - 1), st);
    sp.mini = true;
    uint16_t nn;
    if (!doSpec(sp, nn)) {
        chord_.pop_back();
        gapSeq_ = seq;
        gapPos_ = pos;
        cursor_ = seq;
        return error("chord " + st + " doesn't fit here");
    }
    gapSeq_ = seq;
    gapPos_ = pos;
    cursor_ = seq;
    if (chord_.size() == 2) ensureVoices();
    info("= chord " + st + "  (hold pads to add)");
}

uint16_t ed::findControlApp(const Program& p, uint16_t n, const char* name) {
    if (!n) return 0;
    const Node& x = p.at(n);
    if (x.kind == Kind::App && x.first && p.at(x.first).kind == Kind::Fn && !strcmp(lib((int)p.at(x.first).a).name, name))
        return n;
    for (uint16_t c = x.first; c; c = p.at(c).next)
        if (uint16_t f = findControlApp(p, c, name)) return f;
    return 0;
}

// Chords ring only with more than one voice: a sample block without a
// `voices` control gets `# voices 3` on its whole pattern (MIDI blocks
// play chords anyway; an existing voices is left as the user set it).
void Editor::ensureVoices() {
    if (midiSlot()) return;
    const uint16_t b = prog_->block[slot_];
    if (!b || !exprRoot() || findControlApp(*prog_, b, "voices")) return;
    const uint16_t old = cursor_, seq = gapSeq_;
    const int pos = gapPos_;
    cursor_ = exprRoot();
    gapSeq_ = 0;
    uint16_t nn;
    EditSpec sp;
    const bool ok = tryWrapOp("#", "voices 3", true, nn, &sp) && doSpec(sp, nn);
    cursor_ = old;
    gapSeq_ = seq;
    gapPos_ = pos;
    if (!ok) error("chord: can't add # voices 3 (it would cut its own notes)");
}

// Shift+Note: chord names on the note at the cursor (in a gap: the step
// before it, e.g. right after pad entry). The root is written as a note name
// (Tidal: c5 = 0), since the chord syntax takes one: 4 -> e'maj, 12 -> c6'maj.
void Editor::openChords() {
    if (gapSeq_) {
        if (gapPos_ == 0 || listGap()) return error("chords: on a note, or in the gap after one");
        cursor_ = prog_->child(gapSeq_, gapPos_ - 1);
        gapSeq_ = 0;
    }
    if (!cursor_) return error("chords: on a note in an n / note pattern");
    const uint16_t v = valueOf(*prog_, cursor_);
    const Node& x = prog_->at(v);
    if (x.type != kTyPatBase + (int)Base::Note) return error("chords: on a note in an n / note pattern");
    int root = 0;
    bool chord = false;
    if (x.kind == Kind::MNote || ((x.kind == Kind::MNum) && x.b == 1)) {
        root = (int32_t)x.a;
    } else if (x.kind == Kind::MChord) {
        const char* w = prog_->str((int)x.a);
        const char* q = strchr(w, '\'');
        if (!q || !parseNoteName(w, (int)(q - w), root)) return error("chords: can't read this chord's root");
        chord = true;
    } else {
        return error("chords: on a whole-number note (0, e, c6 ...)");
    }
    if (const uint16_t par = prog_->parentOf(v))
        if (prog_->at(par).kind == Kind::MRange) return error("chords: not on a range's end (0 .. 7)");
    cursor_ = v;
    const Text name = noteName(root, false);
    MenuList& items = menuBuild();
    for (const char* c : {"maj", "min", "maj7", "dom7", "min7", "dim", "dim7", "aug", "sus2", "sus4", "six", "five"}) {
        const Text code = name + "'" + c;
        addReplaceItems(items, code, code, true);
    }
    if (chord) addReplaceItems(items, "single note " + tnum(root), tnum(root), true);
    menuVoices_ = true;
    openMenu("chord");
}

// Pad entry: replace the value at the cursor (mini code inside "...",
// exprCode for a number argument; empty = not allowed there), then select
// the next step's value or append a copy to type over (Delete removes it).
void Editor::enterStep(const Text& miniCode, const Text& exprCode, const Label& label) {
    if (gapSeq_) return insertAtGap(miniCode, label);
    const uint16_t oldCursor = cursor_;
    if (prog_->at(cursor_).kind == Kind::Mini) cursor_ = prog_->at(cursor_).first;  // whole "..."
    bool mini = isMiniKind(prog_->at(cursor_).kind);
    Text code = mini ? miniCode : exprCode;
    if (code.empty()) {
        cursor_ = oldCursor;
        return error(label + " only goes inside \"...\"");
    }
    uint16_t nn;
    EditSpec sp = spec(EditKind::Replace, cursor_, code);
    sp.mini = mini;
    if (!openSpec(sp, nn)) {
        cursor_ = oldCursor;
        return error(label + " doesn't fit here");
    }
    Program* r = prog_;  // the edit is open: the follow-up below is part of it
    uint16_t cur = nn, appended = 0;
    if (mini) {
        // replacing a whole sequence leaves a one-step sequence: use its step
        while (r->at(cur).kind == Kind::MSeq && r->at(cur).first && !r->at(r->at(cur).first).next)
            cur = r->at(cur).first;
        uint16_t step = stepOf(*r, cur), par = r->parentOf(step);
        if (par && r->at(par).kind == Kind::MRange) {
            if (r->at(step).next) {
                par = 0;  // lo: go on to hi
                cur = r->at(step).next;
            } else {
                step = stepOf(*r, par);  // hi: continue after the range
                par = r->parentOf(step);
            }
        }
        if (par && r->at(par).kind == Kind::MSeq) {
            // then the gap after the step: the next pads insert there (Delete
            // there removes the step before, the arrows move on)
            int idx = 0;
            for (uint16_t c = r->at(par).first; c && c != step; c = r->at(c).next) idx++;
            if (!endEdit(par)) {
                cursor_ = oldCursor;
                return;
            }
            gapSeq_ = par;
            gapPos_ = idx + 1;
            cursor_ = par;
            return info("= " + label + "  (gap: more pads insert more)");
        }
    }
    if (!endEdit(cur)) {
        cursor_ = oldCursor;
        return;
    }
    pending_ = appended;
    info("= " + label);
}

// The quoted pattern of the first `name "..."` (or `alt "..."`) in the tree
// under `n`, preorder; 0 if none.
// The "..." of a control's argument; through operators (`"0,7,10" +| "0 1 2"`)
// it follows the side the structure comes from: +| the right operand, |+
// the left, + / |+| the left.
static uint16_t structMini(const Program& p, uint16_t n) {
    for (int depth = 0; n && depth < 16; depth++) {
        const Node& x = p.at(n);
        if (x.kind == Kind::Mini) return n;
        if (x.kind != Kind::Op || !x.first) return 0;
        const char* op = lib((int)x.a).name;
        const int len = (int)strlen(op);
        const bool right = len >= 2 && op[len - 1] == '|' && op[0] != '|';
        n = right ? p.at(x.first).next : x.first;
    }
    return 0;
}

static uint16_t findControlMini(const Program& p, uint16_t n, const char* name, const char* alt) {
    if (!n) return 0;
    const Node& x = p.at(n);
    if (x.kind == Kind::App && x.first && p.at(x.first).kind == Kind::Fn) {
        const char* fn = lib((int)p.at(x.first).a).name;
        uint16_t arg = p.at(x.first).next;
        if ((!strcmp(fn, name) || !strcmp(fn, alt)) && arg)
            if (const uint16_t m = structMini(p, arg)) return m;
    }
    for (uint16_t c = x.first; c; c = p.at(c).next)
        if (uint16_t f = findControlMini(p, c, name, alt)) return f;
    return 0;
}

const Identity* Editor::blockIdentity() const {
    if (!midiSlot() || !ids_) return nullptr;
    const uint16_t b = prog_->block[slot_];
    uint16_t m = b ? findControlMini(*prog_, b, "s", "sound") : 0;
    // the first word of the pattern (depth-first)
    uint16_t stack[32];
    int sp = 0;
    if (m) stack[sp++] = m;
    while (sp) {
        const uint16_t x = stack[--sp];
        const Node& n = prog_->at(x);
        if (n.kind == Kind::MWord) return ids_->find(prog_->str((int)n.a));
        uint16_t kids[32];
        int nk = 0;
        for (uint16_t c = n.first; c && nk < 32; c = prog_->at(c).next) kids[nk++] = c;
        while (nk && sp < 32) stack[sp++] = kids[--nk];
    }
    return nullptr;
}

// The block's s / sound / drum patterns (their Mini nodes) in reading order
// (preorder: a stack's voices, then a # s after it); `drumOnly`: drum ones.
static int soundMinis(const Program& p, uint16_t x, uint16_t* out, int cap, bool drumOnly, int depth = 0) {
    if (!x || depth > 64) return 0;
    int n = 0;
    const Node& nd = p.at(x);
    if (nd.kind == Kind::App && nd.first) {
        const Node& f = p.at(nd.first);
        const uint16_t arg = f.next;
        if (f.kind == Kind::Fn && arg && p.at(arg).kind == Kind::Mini) {
            const char* name = lib((int)f.a).name;
            const bool drum = !strcmp(name, "drum");
            if (drum || (!drumOnly && (!strcmp(name, "s") || !strcmp(name, "sound")))) {
                if (n < cap) out[n++] = arg;
                return n;
            }
        }
    }
    for (uint16_t c = nd.first; c; c = p.at(c).next) n += soundMinis(p, c, out + n, cap - n, drumOnly, depth + 1);
    return n;
}

void Editor::cursorToSoundPattern(int k) {
    const uint16_t b = prog_->block[slot_];
    uint16_t m[32];
    const int n = b ? soundMinis(*prog_, b, m, 32, k < 0) : 0;
    if (!n) return;
    const uint16_t mini = m[k < 0 ? n - 1 : k % n];
    uint16_t step = prog_->at(mini).first;
    while (step && prog_->at(step).kind == Kind::MSeq && prog_->at(step).first) step = prog_->at(step).first;
    cursor_ = step ? valueOf(*prog_, step) : mini;
    gapSeq_ = 0;
}

void Editor::nextSoundPattern() {
    headGap_ = preSym_ = false;
    const uint16_t b = prog_->block[slot_];
    uint16_t m[32];
    const int n = b ? soundMinis(*prog_, b, m, 32, false) : 0;
    if (!n) return jumpControl(false);
    // the pattern the cursor is in (-1: none: the first)
    uint16_t at = cursor_;
    while (at && prog_->at(at).kind != Kind::Mini) at = prog_->parentOf(at);
    int i = -1;
    for (int k = 0; k < n; k++)
        if (m[k] == at) i = k;
    const int next = (i + 1) % n;
    cursorToSoundPattern(next);
    const char* what = cursorPatternControl();
    Label msg;
    if (what && !strcmp(what, "drum")) {
        int voice = 0, voices = 0;
        for (int k = 0; k < n; k++) {
            const uint16_t app = prog_->parentOf(m[k]);
            if (strcmp(lib((int)prog_->at(prog_->at(app).first).a).name, "drum")) continue;
            voices++;
            if (k == next) voice = voices;
        }
        info(msg.printf("drum voice %d of %d: pads pick its sound (Shift+Instrument: the next)", voice, voices));
    } else {
        info(msg.printf("%s pattern %d of %d: pads pick %s (Shift+Instrument: the next)", what ? what : "s", next + 1, n,
                        midiSlot() ? "devices" : "instruments"));
    }
}

bool Editor::drumVoiceSpec(EditSpec& out) const {
    if (!midiSlot()) return false;
    const char* here = cursorPatternControl();
    if (!here || strcmp(here, "drum") != 0) return false;
    uint16_t mini = cursor_;
    while (mini && prog_->at(mini).kind != Kind::Mini) mini = prog_->parentOf(mini);
    const uint16_t app = mini ? prog_->parentOf(mini) : 0;
    if (!app) return false;
    // the new voice: the device's next sound after the first one this voice plays
    const Identity* bi = blockIdentity();
    const char* sound = "~";
    if (bi && bi->ndrums) {
        int k = 0;
        uint16_t w = mini;
        while (w && prog_->at(w).kind != Kind::MWord) w = prog_->at(w).first;
        if (w)
            for (int i = 0; i < bi->ndrums; i++)
                if (!strcmp(bi->drums[i].name, prog_->str((int)prog_->at(w).a))) k = i + 1;
        sound = bi->drums[k % bi->ndrums].name;
    }
    const Text voice = Text("drum \"") + sound + "\"";
    // in a stack already: one more element (one voice per line); else this
    // voice becomes a stack of two
    const uint16_t list = prog_->parentOf(app);
    const uint16_t stackApp = list ? prog_->parentOf(list) : 0;
    const bool inStack = list && prog_->at(list).kind == Kind::List && stackApp &&
                         prog_->at(stackApp).kind == Kind::App && prog_->at(prog_->at(stackApp).first).kind == Kind::Fn &&
                         !strcmp(lib((int)prog_->at(prog_->at(stackApp).first).a).name, "stack");
    Text code;
    if (inStack) {
        code = "[";
        for (uint16_t c = prog_->at(list).first; c; c = prog_->at(c).next) {
            code += renderNode(*prog_, c);
            code += ",\n    ";
        }
        code += voice + "]";
        out = spec(EditKind::Replace, list, code);
    } else {
        code = Text("stack [") + renderNode(*prog_, app) + ",\n    " + voice + "]";
        out = spec(EditKind::Replace, app, code);
    }
    return true;
}

// Note / Instrument (v2): the cursor goes to the first step of the block's
// n / note (or s / sound) pattern; a block without one gets `# n "0"` /
// `# s "bd"` on its whole pattern first.
void Editor::jumpControl(bool notes) {
    const bool midi = midiSlot();
    const char(*names)[16] = midi ? midiNames_ : samples_;
    // the first instrument (MIDI blocks: the first identity)
    const char* firstIns = midi ? "" : "bd";
    for (int i = 0; i < kInstrumentSlots; i++)
        if (names[i][0]) {
            firstIns = names[i];
            break;
        }
    if (!notes && midi && !firstIns[0])
        return error("no MIDI identities: put device files in the project folder's Midi folder");
    auto drumDevice = [&](const Identity* id) { return id && id->type == IdentType::Drum && id->ndrums > 0; };
    // the lets page: an empty let starts as a bare "0" / "<first instrument>"
    if (startBareLet(notes ? Text("\"0\"") : "\"" + Text(firstIns) + "\"")) return;
    if (letsPage() && prog_->block[kLetSlot] && exprRoot() && prog_->at(exprRoot()).kind == Kind::Mini) {
        uint16_t leaf = exprRoot();  // a bare let: onto its first step (no n / s to jump to)
        while (prog_->at(leaf).first) leaf = prog_->at(leaf).first;
        cursor_ = leaf;
        return info(bareLetPads() == 2 ? "pads pick instruments" : "pads enter numbers");
    }
    if (emptyRowIndex() >= 0) {
        // the empty placeholder: start the block with the pattern this key jumps to
        const Identity* first = ids_ && midi ? ids_->find(firstIns) : nullptr;
        Text code;
        if (!notes && midi && drumDevice(first))  // a drum machine plays its sounds
            code.printf("drum \"%s\" # s \"%s\"", first->drums[0].name, firstIns);
        else if (!notes && midi) code.printf("n \"0\" # s \"%s\"", firstIns);  // a device plays notes
        else if (!notes) code.printf("s \"%s\"", firstIns);
        else if (midi) code = "n \"0\"";
        else code.printf("n \"0\" # s \"%s\"", firstIns);
        ensureBlock();
        uint16_t nn;
        EditSpec sp = spec(EditKind::Replace, cursor_, code);
        if (!cursor_ || !doSpec(sp, nn)) {  // the edit's own reason too (1.0.0 device pass: hidden)
            const Label why = messageError_ ? message_ : Label("");
            return error(Label("can't start a block with ") + code.c_str() + (why.empty() ? "" : ": ") + why.c_str());
        }
    }
    // Instrument on a drum machine's block: its (first) drum pattern;
    // Shift+Instrument goes through the voices and the s pattern
    const Identity* bi = !notes && midi ? blockIdentity() : nullptr;
    const bool drums = drumDevice(bi);
    // Note on a two-channel device's block: its n1 pattern; from there n2
    const Identity* nbi = notes && midi ? blockIdentity() : nullptr;
    const bool halves = nbi && nbi->nchan == 2;
    const char* hereNotes = halves ? cursorNumberControl() : nullptr;
    // (a plain n is the first half too: the mapper plays it as n1)
    const bool second = halves && hereNotes && (!strcmp(hereNotes, "n1") || !strcmp(hereNotes, "n"));
    const char* what = notes ? (halves ? (second ? "n2" : "n1") : "n") : drums ? "drum" : "s";
    const char* alt = notes ? (halves ? (second ? "n2" : "n") : "note") : drums ? "drum" : "sound";
    uint16_t b = prog_->block[slot_];
    if (!b || !exprRoot()) return error("empty slot: replace to start a pattern");
    uint16_t mini = findControlMini(*prog_, b, what, alt);
    if (!mini) {
        const uint16_t old = cursor_;
        cursor_ = exprRoot();
        uint16_t nn;
        EditSpec sp;
        Text rhs;
        if (notes) rhs = Text(what) + " \"0\"";
        else if (drums) rhs = Text("drum \"") + bi->drums[0].name + "\"";
        else rhs = Text("s \"") + firstIns + "\"";
        if (!tryWrapOp("#", rhs, true, nn, &sp)) {
            cursor_ = old;
            return error(Text("can't add # ") + what + " to this block");
        }
        if (!doSpec(sp, nn)) return;
        mini = findControlMini(*prog_, prog_->block[slot_], what, alt);
        if (!mini) return;
    }
    uint16_t step = prog_->at(mini).first;
    while (step && prog_->at(step).kind == Kind::MSeq && prog_->at(step).first) step = prog_->at(step).first;
    cursor_ = step ? valueOf(*prog_, step) : mini;
    info(Text(what) + " pattern: " +
         (halves  ? (second ? "pads enter the second channel's notes (Note again: n1)"
                            : "pads enter the first channel's notes (Note again: n2)")
          : notes ? "pads enter notes"
          : drums ? "pads pick drum sounds (Shift+Instrument: next voice / the device)"
          : midi  ? "pads pick MIDI identities"
                  : "pads pick instruments"));
}

}  // namespace tc
TC_COLD_END
