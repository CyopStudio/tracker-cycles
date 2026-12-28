// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Free typing (1.2): what is typed is a small draft at the cursor. The code
// underneath stays as it is until the draft fits, so it is valid at every
// moment. Tab takes the selected suggestion; Space, Enter, an operator or a
// bracket takes the text as typed; one that doesn't fit stays, red, with the
// reason, until it is changed or Esc drops it.
//   inside "...":  a step at the gap or in place of the one at the cursor;
//                  * / ! @ ? ( .. after a step belong to it
//   outside:       a value over the value at the cursor, a function in front
//                  of the pattern (or over the function named there), an
//                  operator with a control behind it
// A bracket typed in "..." makes a valid group at once and the cursor holds
// its partner: Left / Right take steps in and out of the group.
#include "editor_impl.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {

static bool draftAlnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
static bool draftLetter(char c) { return draftAlnum(c) && !(c >= '0' && c <= '9'); }
static bool draftOpChar(char c) { return c && strchr("#|+-*/<>~%", c); }
static char draftLow(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

// 0: no match, 1: s starts with p, 2: s is p (case ignored)
static int draftMatch(const char* s, const char* p) {
    for (; *p; s++, p++)
        if (draftLow(*s) != draftLow(*p)) return 0;
    return *s ? 1 : 2;
}

// brackets opened and not closed in a step's suffix (`*<2 3`)
static int draftDepth(const char* s) {
    int d = 0;
    for (; *s; s++) d += (*s == '(' || *s == '[' || *s == '<' || *s == '{') - (*s == ')' || *s == ']' || *s == '>' || *s == '}');
    return d;
}

void Editor::draftClose() {
    draft_.clear();
    draftKind_ = Draft::None;
    draftBad_ = draftPicked_ = false;
    pairSeq_ = 0;
    if (!menuOpen_) menu_.clear();
}

bool Editor::inMini() const {
    if (gapSeq_) return !listGap();
    return cursor_ && !headGap_ && !preSym_ && !cps_ && (isMiniKind(prog_->at(cursor_).kind) || prog_->at(cursor_).kind == Kind::Mini);
}

// The sequence and place of the step at the cursor (or just before the gap).
bool Editor::stepPlace(uint16_t& seq, int& pos) const {
    const Program& p = *prog_;
    if (gapSeq_) {
        seq = gapSeq_;
        pos = gapPos_ - 1;
        return pos >= 0;
    }
    uint16_t n = cursor_;
    for (;;) {  // out of a modifier's argument too (the 2 of `bd*2`)
        const uint16_t par = n ? p.parentOf(n) : 0;
        if (!par || !isMiniKind(p.at(n).kind)) return false;
        const uint16_t gp = p.parentOf(par);
        if (p.at(par).kind == Kind::MSeq && !(gp && isMiniModifier(p.at(gp).kind))) {
            seq = par;
            pos = 0;
            for (uint16_t c = p.at(par).first; c && c != n; c = p.at(c).next) pos++;
            return true;
        }
        n = par;
    }
}

void Editor::toGap(uint16_t seq, int pos) {
    cursor_ = gapSeq_ = seq;
    gapPos_ = pos;
    onOp_ = headGap_ = preSym_ = false;
}

// ---- what a draft would do -------------------------------------------------

// The edit for `code` (a step, a value, a function's head, a control) at the
// cursor. False: there is nothing here it could apply to.
bool Editor::draftSpec(const Text& code, bool head, EditSpec& s) {
    const Program& p = *prog_;
    switch (draftKind_) {
        case Draft::Step: {
            if (gapSeq_) {
                s = spec(EditKind::InsertGap, 0, code);
                s.seq = gapSeq_;
                s.pos = gapPos_;
                return true;
            }
            s = spec(EditKind::Replace, cursor_, code);
            s.mini = true;
            return true;
        }
        case Draft::Suffix: {
            uint16_t seq;
            int pos;
            if (!stepPlace(seq, pos)) return false;
            s = spec(EditKind::ReplaceRun, 0, renderNode(p, p.child(seq, pos)) + code);
            s.mini = true;
            s.seq = seq;
            s.pos = pos;
            s.cycles = 1;
            return true;
        }
        case Draft::Expr: {
            const uint16_t fn = headGap_ || preSym_ ? 0 : headOf(cursor_);
            if (!head) {  // a value, or a control's name and value over the control; never the pattern around
                if (!cursor_ || headGap_ || preSym_ || onOperator()) return false;
                if (p.at(cursor_).kind == Kind::Block && p.at(cursor_).first) return false;
                if (fn && p.at(fn).type != kTyFn && lib((int)p.at(cursor_).a).cat != Cat::Control) return false;
                s = spec(EditKind::Replace, fn ? fn : cursor_, code[0] == '-' ? "(" + code + ")" : code);
                return true;
            }
            if (fn) {  // over a function's name: its pattern stays
                uint16_t last = p.at(fn).first;
                while (p.at(last).next) last = p.at(last).next;
                if (last == cursor_) return false;
                s = spec(EditKind::Replace, fn, code + " $ " + renderNode(p, last));
                return true;
            }
            if (!headGap_ && !preSym_ && p.at(cursor_).kind == Kind::Num) return false;  // over a value: a value
            uint16_t t = cursor_;  // in front of the pattern
            if (p.at(t).kind == Kind::Block) t = p.at(t).first;
            if (t && p.at(t).kind == Kind::App && (preSym_ || onOperator())) {
                t = p.at(t).first;
                while (t && p.at(t).next) t = p.at(t).next;
            }
            if (!t) return false;
            s = spec(EditKind::WrapApp, t, code);
            return true;
        }
        case Draft::Op: {
            uint16_t t = preSym_ && p.at(cursor_).kind == Kind::Op ? p.at(cursor_).first : controlTarget();
            if (t && p.at(t).kind == Kind::Block) t = p.at(t).first;
            if (!t) return false;
            s = spec(EditKind::WrapOp, t, code);
            Text op;
            for (int i = 0; i < draft_.size() && draftOpChar(draft_[i]); i++) op += draft_[i];
            s.op = op;
            s.left = true;
            return true;
        }
        default: return false;
    }
}

void Editor::draftOffer(const Text& code, bool head) {
    if (menu_.size() >= kDraftOffers) return;
    MenuItem& it = menuTmp_;
    it = MenuItem{};
    if (!draftSpec(code, head, it.spec)) return;
    uint16_t nn = 0;
    if (!trySpec(it.spec, nn)) return;
    Label l;
    if (draftKind_ == Draft::Op) l = it.spec.op + " ";
    l += code;
    if (head) l += " $";
    it.label = l;
    it.checked = true;
    menu_.push_back(it);
}

// The suggestions: what starts with the draft and fits here. An exact name
// comes first; the rest are in the library's order of length, then name.
void Editor::draftSuggest() {
    menu_.clear();
    menuSel_ = 0;
    draftPicked_ = false;
    draftBad_ = false;
    int from = 0;
    if (draftKind_ == Draft::Op)
        while (from < draft_.size() && (draftOpChar(draft_[from]) || draft_[from] == ' ')) from++;
    const Text word = Text(draft_.c_str() + from);
    if (word.empty() || draftKind_ == Draft::Suffix || !draftLetter(word[0])) return;
    if (draftKind_ == Draft::Step) {
        if (!padInstruments()) return;
        const char(*names)[16] = sounds();
        for (int want = 2; want > 0; want--)
            for (int i = 0; i < kInstrumentSlots; i++)
                if (names[i][0] && draftMatch(names[i], word.c_str()) == want) draftOffer(names[i], false);
        return;
    }
    const bool empty = !cursor_;
    if (empty) {
        ensureBlock();
        if (!cursor_) return;
    }
    // names by match, then length, then the table's order: a bounded pick,
    // no sort buffer (a prefix matches a few dozen names at most)
    for (int len = word.size(); len <= 24 && menu_.size() < kDraftOffers; len++) {
        for (int id = 0; id < libCount(); id++) {
            const LibEntry& e = lib(id);
            if (libIsOp(id) || libIsAlias(id) || (int)strlen(e.name) != len || !draftMatch(e.name, word.c_str())) continue;
            Text arg;
            if (e.cat == Cat::Control) {
                if (!controlFits(id) || !controlArg(e.name, arg)) continue;
                if (empty && !midiSlot() && (!strcmp(e.name, "s") || !strcmp(e.name, "sound")) && samples_[0][0])
                    arg = Text("\"") + samples_[0] + "\"";
                draftOffer(Text(e.name) + " " + arg, false);
                continue;
            }
            if (draftKind_ == Draft::Op) continue;
            Text code = e.name;
            if (const char* d = libDefaults(id, midiSlot())) code += Text(" ") + d;
            const int before = menu_.size();
            draftOffer(code, false);                                                // as a value / a pattern
            if (menu_.size() == before) draftOffer(Text("(") + code + ")", false);  // as a function argument
            if (menu_.size() == before) draftOffer(code, true);                     // in front of the pattern
        }
        // the project's lets
        for (int i = 0; i < prog_->allBlockCount() && !letsPage(); i++) {
            const uint16_t b = prog_->allBlockAt(i);
            if (!prog_->isLet(b) || !prog_->at(b).first) continue;
            const char* name = prog_->letName(b);
            if ((int)strlen(name) == len && draftMatch(name, word.c_str())) {
                const int before = menu_.size();
                draftOffer(name, false);
                if (menu_.size() == before) draftOffer(name, true);
            }
        }
    }
    if (empty) dropEmptyBlocks();
}

// ---- taking it -------------------------------------------------------------

// The cursor after an edit: inside "..." the gap after the step; a function
// or control: its first value, so typing goes on there.
bool Editor::draftApply(const EditSpec& given) {
    EditSpec s = given;
    const Draft kind = draftKind_;
    const bool empty = !cursor_;
    if (empty) {
        ensureBlock();
        if (!cursor_) return false;
        s.target = cursor_;
    }
    uint16_t seq = 0;
    int pos = 0;
    if (kind == Draft::Step && gapSeq_) seq = gapSeq_, pos = gapPos_;
    else if (kind == Draft::Step || kind == Draft::Suffix) stepPlace(seq, pos);
    uint16_t nn = 0;
    const uint16_t cursor = cursor_, gap = gapSeq_;
    const int gapAt = gapPos_;
    if (!doSpec(s, nn)) {
        cursor_ = cursor, gapSeq_ = gap, gapPos_ = gapAt;
        if (empty) dropEmptyBlocks();
        return false;
    }
    draftClose();
    headGap_ = preSym_ = onOp_ = false;
    state_[slot_] = SlotState::Edited;
    if (kind == Draft::Step || kind == Draft::Suffix) {
        if (seq && prog_->at(seq).kind == Kind::MSeq) toGap(seq, pos + 1);
    } else {
        const Program& p = *prog_;
        const Node& n = p.at(nn);
        uint16_t v = addedValue(s, nn);
        if (!v && n.kind == Kind::App && s.kind == EditKind::Replace)  // `gain 1`, `fast 2 $ ...` over another
            for (uint16_t c = p.at(n.first).next; c && !v; c = p.at(c).next) {
                if ((n.flags & kDollar) && !p.at(c).next) break;  // the pattern itself
                v = firstNumber(p, c);
                if (!v && p.at(c).kind == Kind::Mini) v = leafValue(c);
            }
        cursor_ = v ? v : nn;
        if (!v && n.kind == Kind::App && (n.flags & kDollar)) preSym_ = cursorMode_;  // `rev $ ...`: before the $
        else if (!v && n.kind == Kind::Op) cursor_ = leafValue(p.at(n.first).next);   // `# pan sine`: on sine
        freshString_ = v && isMiniKind(p.at(v).kind);
    }
    return true;
}

uint16_t Editor::leafValue(uint16_t n) const {
    while (n && prog_->at(n).first) n = prog_->at(n).first;
    return n;
}

// Take the draft: the picked suggestion (Tab, or after Up / Down), else the
// text as typed, else the suggestion of that exact name.
bool Editor::draftTake(bool suggestion) {
    if (draftKind_ == Draft::None) return true;
    const Text typed = Text(draft_.c_str());
    if ((suggestion || draftPicked_) && menuSel_ < menu_.size()) {
        const EditSpec s = menu_[menuSel_].spec;
        if (draftApply(s)) return true;
    } else {
        EditSpec s;
        Text code = typed;
        if (draftKind_ == Draft::Op) {
            int i = 0;
            while (i < code.size() && (draftOpChar(code[i]) || code[i] == ' ')) i++;
            code = code.substr(i);
        }
        const bool named = draftKind_ != Draft::Step && !menu_.empty() && !code.empty() && draftLetter(code[0]);
        if (cursor_ && !code.empty() && draftSpec(code, false, s) && draftApply(s)) return true;
        if (named) {
            const char* l = menu_[0].label.c_str();
            const int at = draftKind_ == Draft::Op ? menu_[0].spec.op.size() + 1 : l[0] == '(' ? 1 : 0;
            if (!strncmp(l + at, code.c_str(), (size_t)code.size()) && !draftAlnum(l[at + code.size()])) {
                const EditSpec pick = menu_[0].spec;
                if (draftApply(pick)) return true;
            }
        }
    }
    draftBad_ = true;
    if (!menu_.empty()) error(typed + " isn't complete: Tab takes " + menu_[menuSel_].label + ", Esc drops it");
    else error(typed + " doesn't fit here (Esc drops it)");
    return false;
}

// ---- brackets --------------------------------------------------------------

static const char kPairOpen[] = "[<{", kPairClose[] = "]>}";

// (Re)build the group: `n` steps from pairPos_ on in pairSeq_, or an empty one.
bool Editor::pairSet(int n) {
    const int k = pairKind_;
    EditSpec s;
    s.seq = pairSeq_;
    s.pos = pairPos_;
    s.mini = true;
    if (n == 0) {
        s.kind = EditKind::InsertGap;
        s.code = Text() + kPairOpen[k] + "~" + kPairClose[k];
    } else {
        s.kind = EditKind::ReplaceRun;
        s.cycles = (uint32_t)n;
        s.code = Text() + kPairOpen[k] + joinSteps(pairSeq_, pairPos_, n, " ") + kPairClose[k];
    }
    if (k == 2) s.code += "%4";
    if (s.code.overflowed()) return false;
    uint16_t nn;
    if (!doSpec(s, nn)) return false;
    pairN_ = n;
    pairNode_ = nn;
    cursor_ = nn;
    if (n == 0) cursor_ = leafValue(nn);
    state_[slot_] = SlotState::Edited;
    return true;
}

void Editor::pairStart(int kind, bool closing) {
    uint16_t seq;
    int pos;
    const bool gap = gapSeq_ != 0;
    if (gap) seq = gapSeq_, pos = gapPos_;
    else if (!stepPlace(seq, pos)) return error("no step here for a bracket");
    pairSeq_ = seq;
    pairKind_ = kind;
    pairLeft_ = closing;
    pairFresh_ = onFreshRest();  // `s "[`: around the ~ still to be typed over
    const int n = gap ? 0 : 1;
    pairPos_ = pos;
    if (closing && gap) {  // `]` in a gap: around the step before it
        if (!pos) return pairSeq_ = 0, error("nothing before this to put in a bracket");
        pairPos_ = pos - 1;
        if (!pairSet(1)) return pairSeq_ = 0, error("a bracket doesn't fit here");
    } else if (!pairSet(n)) {
        return pairSeq_ = 0, error("a bracket doesn't fit here");
    }
    pairInfo();
}

char Editor::pairHeld() const { return !pairSeq_ ? 0 : (pairLeft_ ? kPairOpen : kPairClose)[pairKind_]; }

void Editor::pairInfo() {
    Label m;
    info(m.printf("holding %c: %s, type %c or Enter to finish", pairLeft_ ? kPairOpen[pairKind_] : kPairClose[pairKind_],
                  pairN_ ? "Left / Right move it" : "Right takes in the next step, or type a step", kPairClose[pairKind_]));
}

void Editor::pairMove(int dir) {
    const uint16_t seq = pairSeq_;
    const int was = pairN_, pos = pairPos_;
    const int grow = pairLeft_ ? -dir : dir;
    const int n = was + grow;
    const int total = prog_->childCount(seq) - (was ? 1 - was : 1);  // steps without the group
    const int least = pairLeft_ ? 1 : 0;
    const int to = pairLeft_ && grow > 0 ? pos - 1 : pairLeft_ ? pos + 1 : pos;
    if (n < least || to < 0 || to + n > total) return pairInfo();
    undoEdit();  // the steps as they were, then the group at its new size
    pairPos_ = to;
    if (!pairSet(n)) {
        pairPos_ = pos;
        if (!pairSet(was)) return pairSeq_ = 0, error("the bracket can't go there");
    }
    pairInfo();
}

// Take back the last edit, without a message (the group is rebuilt after it).
void Editor::undoEdit() {
    uint8_t tag;
    const uint8_t* st;
    int len;
    if (!popUndo(tag, st, len) || tag != 'C') return;
    unpackCheckpoint(st, *cp_);
    prog_->rollback(*cp_);
    changes_++;
    gapSeq_ = 0;
}

// Let go of the partner. inside: the cursor at the end of the group, to type on.
void Editor::pairEnd(bool inside) {
    const uint16_t seq = pairSeq_, node = pairNode_;
    const int n = pairN_, pos = pairPos_;
    pairSeq_ = 0;
    if (!inside) return toGap(seq, pos + 1);
    if (n == 0 || pairFresh_) {  // on its ~: the next step replaces it
        freshRest_ = cursor_ = leafValue(node);
        return;
    }
    uint16_t in = node;
    while (in && prog_->at(in).kind != Kind::MSeq) in = prog_->at(in).first;
    if (in) toGap(in, prog_->childCount(in));
}

// A closing bracket: out of the innermost group of that kind around the cursor.
bool Editor::leaveGroup(int kind) {
    static const Kind kKinds[] = {Kind::MSub, Kind::MAlt, Kind::MPoly};
    const Program& p = *prog_;
    uint16_t n = gapSeq_ ? gapSeq_ : cursor_;
    while (n && p.at(n).kind != kKinds[kind] && !(kind == 0 && p.at(n).kind == Kind::MChoice)) {
        if (p.at(n).kind == Kind::Mini) return false;
        n = p.parentOf(n);
    }
    if (!n) return false;
    const uint16_t cursor = cursor_, gap = gapSeq_;
    const int gapAt = gapPos_;
    cursor_ = n;
    gapSeq_ = 0;
    uint16_t seq;
    int pos;
    if (stepPlace(seq, pos)) return toGap(seq, pos + 1), true;
    cursor_ = cursor, gapSeq_ = gap, gapPos_ = gapAt;
    return false;
}

// ---- layers ----------------------------------------------------------------

// On a ~ that only holds the place of the step to type next.
bool Editor::onFreshRest() const {
    return freshRest_ && cursor_ == freshRest_ && !gapSeq_ && prog_->at(cursor_).kind == Kind::MRest;
}

// `,` (layers) or `|` (one of them, at random, each cycle) typed after a step:
// what follows it in its group goes to the new layer, or a ~ to type over.
// Right inside the quotes the whole string becomes the group.
void Editor::typeLayer(char sep) {
    const Kind want = sep == '|' ? Kind::MChoice : Kind::MSub;
    const Label mark = Label() + sep;
    uint16_t seq;
    int pos;
    if (onFreshRest() || !stepPlace(seq, pos)) return error(mark + " goes after a step");
    const Program& p = *prog_;
    const uint16_t grp = p.parentOf(seq);
    const Kind gk = grp ? p.at(grp).kind : Kind::None;
    const bool whole = gk == Kind::Mini;
    if (p.at(seq).flags & kDots) return error(mark + " doesn't go with the . groups");
    if (!whole) {
        const bool one = p.childCount(grp) == 1;  // [a b]: not , or | yet
        if (gk != Kind::MSub && gk != Kind::MChoice && gk != Kind::MAlt && gk != Kind::MPoly) return error(mark + " doesn't fit here");
        if (sep == '|' && (gk == Kind::MAlt || gk == Kind::MPoly)) return error("| goes in [ ], not here");
        if ((gk == Kind::MSub || gk == Kind::MChoice) && gk != want && !one) return error("can't mix , and | in one group");
    }
    if (!beginEdit()) return;
    Program& q = *prog_;
    const uint16_t lay = q.alloc(Kind::MSeq);
    const uint16_t last = q.child(seq, pos);
    uint16_t rest = q.at(last).next;
    const bool split = rest != 0;
    if (!split) rest = q.alloc(Kind::MRest);
    if (!lay || !rest) return abortEdit(), error("out of nodes");
    q.at(last).next = 0;
    q.at(lay).first = rest;
    if (whole) {
        const uint16_t root = q.alloc(Kind::MSeq), g = q.alloc(want);
        if (!root || !g) return abortEdit(), error("out of nodes");
        q.at(grp).first = root;
        q.at(root).first = g;
        q.at(g).first = seq;
        q.at(seq).next = lay;
    } else {
        if (gk == Kind::MSub) q.at(grp).kind = want;
        if (gk == Kind::MPoly && (q.at(grp).flags & kHasSteps)) {  // drop the %n: the first layer sets the steps
            uint16_t before = q.at(grp).first;
            while (q.at(q.at(before).next).next) before = q.at(before).next;
            q.freeTree(q.at(before).next);
            q.at(before).next = 0;
            q.at(grp).flags &= (uint16_t)~kHasSteps;
        }
        q.at(lay).next = q.at(seq).next;
        q.at(seq).next = lay;
    }
    if (!endEdit(rest)) return;
    if (split) toGap(lay, 0);
    else freshRest_ = rest;
    info(sep == '|' ? "| one of these at random, each cycle" : ", played together");
}

// ---- keys ------------------------------------------------------------------

void Editor::draftInfo() {
    if (draftKind_ == Draft::None) return;
    if (menu_.empty()) return info(Label(draft_.c_str()) + "_   (Space / Enter: take it, Esc: drop it)");
    info(Label("Tab: ") + menu_[menuSel_].label + (menu_.size() > 1 ? "   (Up / Down: others)" : ""));
}

void Editor::draftAdd(char c) {
    draft_ += c;
    draftSuggest();
    draftInfo();
}

void Editor::draftStart(Draft k, char c) {
    draftClose();
    draftKind_ = k;
    draftAdd(c);
}

// `s "` typed out after `s "kick"` arrived complete: an empty string to fill.
bool Editor::clearString() {
    uint16_t m = cursor_;
    while (m && prog_->at(m).kind != Kind::Mini) m = prog_->parentOf(m);
    if (!m) return false;
    uint16_t nn;
    if (!doSpec(spec(EditKind::Replace, m, "\"~\""), nn)) return false;
    freshRest_ = cursor_ = leafValue(nn);
    state_[slot_] = SlotState::Edited;
    return true;
}

bool Editor::typeText(char c) {
    if (menuOpen_ || kbdOpen_ || playHeld_ || c < ' ' || c > '~') return false;
    selA_ = selB_ = selSeq_ = 0;
    padAgain_ = -1;
    pending_ = 0;
    newBlockArmed_ = false;
    voicesAdded_ = 0;
    dropEmptyBlocks();
    typeKey(c);
    noteVoices();
    dropEmptyBlocks();
    cursorSettle();
    return true;
}

void Editor::typeKey(char c) {
    const bool fresh = freshString_;
    freshString_ = false;
    if (draft_.full()) return error("too long");
    if (fresh && c == '"' && draftKind_ == Draft::None && clearString()) return info("type the steps, \" ends the string");
    // typing over an example of several steps (n "0 .. 3") replaces all of it
    if (fresh && draftKind_ == Draft::None && (draftAlnum(c) || c == '-' || c == '.' || c == '~')) {
        uint16_t m = cursor_;
        while (m && prog_->at(m).kind != Kind::Mini) m = prog_->parentOf(m);
        const uint16_t step = m ? prog_->at(prog_->at(m).first).first : 0;
        if (step && (prog_->at(step).next || prog_->at(step).first)) clearString();
    }
    if (cps_) {  // the tempo: numbers only
        if (draftKind_ == Draft::None && !((c >= '0' && c <= '9') || c == '.')) return error("on setcps: type a number");
        if (c == ' ') return (void)draftTake(false);
        return draftKind_ == Draft::None ? draftStart(Draft::Expr, c) : draftAdd(c);
    }
    // on a string's quote: into it, at that end
    if (!gapSeq_ && cursor_ && !headGap_ && !preSym_ && prog_->at(cursor_).kind == Kind::Mini && draftKind_ == Draft::None) {
        const uint16_t seq = prog_->at(cursor_).first;
        buildTokens();
        // after the closing quote an operator goes on outside: "bd" |+| n 1
        if ((c == '|' || c == '+' || c == '%') && tokAt_ > tokSpans_[cursor_].start) return draftStart(Draft::Op, c);
        if (seq && prog_->at(seq).kind == Kind::MSeq && c != ' ' && c != '#' && c != '"') {
            toGap(seq, tokAt_ > tokSpans_[cursor_].start ? prog_->childCount(seq) : 0);
        }
    }
    const bool outside = draftKind_ == Draft::Expr || draftKind_ == Draft::Op;  // typed on a string's end
    if (outside || (draftKind_ == Draft::None && !inMini())) return typeExpr(c);
    typeMini(c);
}

void Editor::typeMini(char c) {
    if (draftKind_ == Draft::Suffix) {
        const int depth = draftDepth(draft_.c_str());
        const bool closer = c == ')' || c == ']' || c == '>' || c == '}';
        if (depth > 0 || (closer && depth > 0) || ((c == '(' || c == '<' || c == '[') && draft_.size() == 1 && draft_[0] != '(') ||
            draftAlnum(c) || c == '.' || c == '-') {
            draftAdd(c);
            if (draft_[0] == '(' && draftDepth(draft_.c_str()) == 0) draftTake(false);  // bd(3,8)
            return;
        }
        if (draft_.startsWith(" ..") && c == ' ') {
            if (draft_.size() == 3) return draftAdd(c);
        }
        if (!draftTake(false)) return;
    }
    if (pairSeq_) {
        if (c == kPairClose[pairKind_]) return pairEnd(false), info(cursorInfo());
        if (c == ' ') return pairInfo();
        pairEnd(true);
    }
    const bool word = draftAlnum(c) || c == '~' || c == '\'' || c == ':' || c == '.' || c == '-';
    if (word) {
        draftKind_ == Draft::None ? draftStart(Draft::Step, c) : draftAdd(c);
        if (draft_ == "..") {  // a range: belongs to the step before it (0 .. 7)
            draftClose();
            uint16_t seq;
            int pos;
            if (!stepPlace(seq, pos)) return error(".. needs a number before it");
            draftKind_ = Draft::Suffix;
            draft_ = " ..";
            draftInfo();
        }
        return;
    }
    if (!draftTake(false)) return;
    uint16_t seq;
    int pos;
    switch (c) {
        case ' ':
            if (!gapSeq_ && !onFreshRest() && stepPlace(seq, pos)) toGap(seq, pos + 1);
            return info(cursorInfo());
        case '*': case '/': case '!': case '@': case '?': case '(':
            if (!stepPlace(seq, pos)) return error("no step before this");
            return draftStart(Draft::Suffix, c);
        case '[': case '<': case '{': return pairStart((int)(strchr(kPairOpen, c) - kPairOpen), false);
        case ']': case '>': case '}': {
            const int k = (int)(strchr(kPairClose, c) - kPairClose);
            if (leaveGroup(k)) return info(cursorInfo());
            return pairStart(k, true);
        }
        case ',': case '|': return typeLayer(c);
        case '"': case '#': {  // out of the string
            uint16_t m = gapSeq_ ? gapSeq_ : cursor_;
            while (m && prog_->at(m).kind != Kind::Mini) m = prog_->parentOf(m);
            if (!m) return;
            gapSeq_ = 0;
            cursor_ = m;
            buildTokens();
            tokAt_ = (uint16_t)(tokSpans_[m].end - 1);
            if (c == '#') return draftStart(Draft::Op, c);
            return info(cursorInfo());
        }
        default: return error(Label("no ") + c + " inside \"...\"");
    }
}

void Editor::typeExpr(char c) {
    if (draftKind_ == Draft::Op) {
        const bool named = draftAlnum(draft_.back()) || draft_.back() == '.' || draft_.back() == '\'';
        if (draftAlnum(c) || c == '.' || c == '\'' || (!named && (c == '"' || (draftOpChar(c) && draft_.back() != ' ')))) return draftAdd(c);
        if (c == ' ' && draftOpChar(draft_.back())) return draftAdd(c);
        if (c == ' ' && !named) return;
        if (!draftTake(false)) return;
        if (c == ' ') return info(cursorInfo());
    } else if (draftKind_ == Draft::Expr) {
        if (draftAlnum(c) || c == '.' || c == '\'') return draftAdd(c);
        if (!draftTake(false)) return;
        if (c == '$') return info(cursorInfo());
        if (c == ' ') {  // on to the next value
            if (cursorMode_ && prog_->at(cursor_).kind == Kind::Num) cursorMove(1);
            return info(cursorInfo());
        }
    }
    if (c == ' ') return (void)(cursor_ && cursorMode_ ? cursorMove(1) : info(cursorInfo()));
    const bool num = cursor_ && !headGap_ && !preSym_ && prog_->at(cursor_).kind == Kind::Num;
    if (draftLetter(c)) return draftStart(Draft::Expr, c);
    if (!cursor_) return error("type a name to start: s, n, note ...");
    if ((c >= '0' && c <= '9') || c == '.' || (c == '-' && num)) return draftStart(Draft::Expr, c);
    if (c == '"') return actOne(Action::ToPattern);
    if (num && (c == '[' || c == '<' || c == '{')) return actOne(c == '[' ? Action::Struct3 : c == '<' ? Action::Struct4 : Action::Struct5);
    if (draftOpChar(c)) return draftStart(Draft::Op, c);
    if (c == '$' || c == ')') return;  // the editor writes these
    error(Label("no ") + c + " here");
}

// A key while a draft or a bracket's partner is held. True: it was theirs.
bool Editor::draftAct(Action a) {
    if (draftKind_ == Draft::None && !pairSeq_) return false;
    switch (a) {  // never held up by typing
        case Action::Hush: case Action::SilenceSlot: case Action::UnmuteAll: case Action::PlayCancel: return false;
        case Action::Undo: {  // a draft: only it goes; a bracket is an edit like any other
            const bool was = draftKind_ != Draft::None;
            draftClose();
            if (was) info("dropped");
            return was;
        }
        default: break;
    }
    if (pairSeq_) {
        if (a == Action::Left || a == Action::Right) return pairMove(a == Action::Left ? -1 : 1), true;
        if (a == Action::Confirm) return pairEnd(false), info(cursorInfo()), true;
        if (a == Action::Cancel || ((a == Action::Backspace || a == Action::Delete) && !pairN_)) {
            const uint16_t seq = pairSeq_;
            const int pos = pairPos_;
            pairSeq_ = 0;
            undoEdit();
            toGap(seq, pos);
            return info("bracket dropped"), true;
        }
        pairEnd(true);
        return false;
    }
    switch (a) {
        case Action::Cancel:
            draftClose();
            info("dropped");
            return true;
        case Action::Delete: case Action::Backspace: case Action::Unwrap:
            draft_.pop_back();
            if (draft_.empty() || draft_ == " .") return draftClose(), info(cursorInfo()), true;
            draftSuggest();
            draftInfo();
            return true;
        case Action::Up: case Action::Down: case Action::WheelUp: case Action::WheelDown:
            if (!menu_.empty()) {
                const int n = menu_.size();
                menuSel_ = (menuSel_ + (a == Action::Down || a == Action::WheelUp ? 1 : n - 1)) % n;
                draftPicked_ = true;
                draftBad_ = false;
            }
            draftInfo();
            return true;
        case Action::Confirm:
            if (draftTake(false)) info(cursorInfo());
            return true;
        default: return !draftTake(false);  // first the draft; one that doesn't fit stays
    }
}

bool Editor::draftTab() {
    if (draftKind_ == Draft::None) return false;
    if (draftTake(true)) info(cursorInfo());
    return true;
}

bool Editor::draftSettled() {
    if (pairSeq_) pairEnd(true);
    return draftKind_ == Draft::None || draftTake(false);
}

}  // namespace tc
TC_COLD_END
