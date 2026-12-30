// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Lets (1.1, docs/tidal_lets.md): `let name = expr` blocks shared by the
// whole project. Shift+FX2 shows them (the lets page, slot kLetSlot), Shift+
// FX1 offers the ones that fit at the cursor, Shift+Config renames one, Play
// on a let checks it and re-evaluates the playing blocks that use it.
#include <ctype.h>

#include "editor_impl.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {

// Does the code at n name `let` (directly, or through another let)?
bool ed::usesLet(const Program& p, uint16_t n, uint16_t let, int depth) {
    if (!n || depth > kMaxLetDepth) return false;
    const Node& x = p.at(n);
    if (x.kind == Kind::Var) {
        const uint16_t l = p.letByName((int)x.a);
        return l && (l == let || usesLet(p, p.at(l).first, let, depth + 1));
    }
    for (uint16_t c = x.first; c; c = p.at(c).next)
        if (usesLet(p, c, let, depth)) return true;
    return false;
}

// The name of a block (code or let) that uses `let` ("" = none)
static Text letUserName(const Program& p, uint16_t let) {
    for (int i = 0; i < p.allBlockCount(); i++) {
        const uint16_t b = p.allBlockAt(i);
        if (b == let || !usesLet(p, p.at(b).first, let)) continue;
        return p.isLet(b) ? Text(p.letName(b)) : slotName(p.blockSlot(b));
    }
    return Text();
}

static void renameVars(Program& p, uint16_t n, int from, int to) {
    for (; n; n = p.at(n).next) {
        if (p.at(n).kind == Kind::Var && p.at(n).a == (uint32_t)from) p.at(n).a = (uint32_t)to;
        renameVars(p, p.at(n).first, from, to);
    }
}

void Editor::toggleLets() {
    if (menuOpen_ || kbdOpen_) return;
    abortEdit();
    dropEmptyBlocks();
    headGap_ = preSym_ = onOp_ = false;
    newBlockArmed_ = false;
    pending_ = gapSeq_ = selSeq_ = 0;
    padAgain_ = -1;
    if (letsPage()) {  // back to the code, where it was
        prog_->setLetView(false);
        enterSlot(codeSlot_);
        if (cursorMode_) cursorSettle();
        return info("code: " + cursorInfo());
    }
    codeSlot_ = slot_;
    prog_->setLetView(true);
    uint16_t b = prog_->block[kLetSlot];  // the let selected last time, else the first
    if (!b || prog_->blockIndex(b) < 0) b = prog_->blockCount() ? prog_->blockAt(0) : 0;
    prog_->block[kLetSlot] = b;
    enterSlot(kLetSlot);
    if (cursorMode_) cursorSettle();
    if (!b) return info("lets page: no lets yet; Note / Instrument / Screen 1-8 start let0 (Shift+FX2: back to the code)");
    info("lets page: Play checks a let and re-evaluates the blocks using it, Shift+Config renames, Shift+FX2 goes back");
}

// An empty let on the lets page: a bare mini-notation pattern, `let let0 =
// "~"`, usable by any function (n, s, struct, every ...); the cursor on its
// first step, pads fill it in.
bool Editor::startBareLet(const Text& code) {
    if (!letsPage() || emptyRowIndex() < 0) return false;
    ensureBlock();
    if (!cursor_) return true;
    uint16_t nn;
    EditSpec sp = spec(EditKind::Replace, cursor_, code);
    if (!doSpec(sp, nn)) {
        const Label why = messageError_ ? message_ : Label("");
        error(Label("can't start a let with ") + code.c_str() + (why.empty() ? "" : ": ") + why.c_str());
        return true;
    }
    uint16_t leaf = nn;
    while (prog_->at(leaf).first) leaf = prog_->at(leaf).first;  // the first step
    cursor_ = leaf;
    state_[kLetSlot] = SlotState::Edited;
    info(Text(prog_->letName(prog_->block[kLetSlot])) + " = " + code + ": pads fill it in; Shift+FX1 on a block uses it");
    return true;
}

static bool numericWord(const char* w) {
    if (*w == '-') w++;
    if (!*w) return false;
    for (; *w; w++)
        if (!isdigit((unsigned char)*w) && *w != '.') return false;
    return true;
}
static bool hasNameWord(const Program& p, uint16_t n) {
    if (p.at(n).kind == Kind::MWord && !numericWord(p.str((int)p.at(n).a))) return true;
    for (uint16_t c = p.at(n).first; c; c = p.at(c).next)
        if (hasNameWord(p, c)) return true;
    return false;
}

int Editor::bareLetPads() const {
    const uint16_t at = gapSeq_ ? gapSeq_ : cursor_;  // a step, or a gap between steps
    if (!letsPage() || menuOpen_ || !at) return 0;
    const Program& p = *prog_;
    const uint16_t b = p.block[kLetSlot];
    const uint16_t root = b ? p.at(b).first : 0;
    if (!root || p.at(root).kind != Kind::Mini) return 0;
    uint16_t m = at;
    while (m && m != root) m = p.parentOf(m);
    if (!m) return 0;
    return hasNameWord(p, root) ? 2 : 1;
}

// Shift+FX1: the lets that fit at the cursor, by name (a pattern spot) and
// as `# name` (a control chain after the pattern)
void Editor::openLets() {
    if (cps_) return error("lets: not in setcps");
    const Program& p = *prog_;
    int lets = 0;
    for (int i = 0; i < p.allBlockCount(); i++) lets += p.isLet(p.allBlockAt(i)) && p.at(p.allBlockAt(i)).first;
    if (!lets) return error("no lets yet (Shift+FX2: the lets page)");
    ensureBlock();
    if (!cursor_) return;
    const uint16_t self = letsPage() ? p.block[kLetSlot] : 0;
    // a let replaces a whole value: out of "..." to the string, from a
    // function's name to its application (cursor mode stops on tokens)
    {  // (a gap between steps: its "...")
        uint16_t t = gapSeq_ ? gapSeq_ : cursor_;
        gapSeq_ = 0;
        while (isMiniKind(p.at(t).kind) && p.parentOf(t)) t = p.parentOf(t);
        const uint16_t up = p.parentOf(t);
        if (p.at(t).kind == Kind::Fn && up && p.at(up).kind == Kind::App && p.at(up).first == t) t = up;
        cursor_ = t;
    }
    // `# name`: after the control around the cursor, else the block's end
    const uint16_t onBlock = p.at(cursor_).kind == Kind::Block ? cursor_ : 0;
    const uint16_t wrapAt = onBlock ? blockEnd() : controlAfter(cursor_);
    MenuList& items = menuBuild();
    for (int i = 0; i < p.allBlockCount(); i++) {
        const uint16_t b = p.allBlockAt(i);
        // not the let itself, nor one that uses it (a let can't contain itself)
        if (!p.isLet(b) || !p.at(b).first || b == self || (self && usesLet(p, p.at(b).first, self))) continue;
        const Text name = p.letName(b);
        uint16_t nn;
        EditSpec sp;
        const uint16_t here = cursor_;
        if (!onBlock || !p.at(onBlock).first) {
            // in place of the value; on a function's application (s "bd") in
            // place of its "..." first
            uint16_t mini = 0;
            if (p.at(here).kind == Kind::App)
                for (uint16_t a = p.at(p.at(here).first).next; a && !mini; a = p.at(a).next)
                    if (p.at(a).kind == Kind::Mini) mini = a;
            cursor_ = mini;
            bool ok = mini && tryReplace(name, false, nn, &sp);
            cursor_ = here;
            if (!ok) ok = tryReplace(name, false, nn, &sp);
            if (ok) items.push_back(MenuItem{name, sp, nn});
        }
        cursor_ = wrapAt;
        if (wrapAt && p.at(wrapAt).kind != Kind::Block && tryWrapOp("#", name, true, nn, &sp))
            items.push_back(MenuItem{"# " + name, sp, nn});
        cursor_ = here;
    }
    // checked now (no type-context cache: what fits changes when a let is edited)
    const bool lazy = lazyMenus_;
    lazyMenus_ = false;
    openMenu("lets");
    lazyMenus_ = lazy;
}

// Play on the lets page: check the let, then re-evaluate every playing block
// that uses it (their live copies hold the let's old code).
void Editor::evaluateLet() {
    const uint16_t b = prog_->block[kLetSlot];
    if (!b || !prog_->at(b).first || emptyRowIndex() >= 0) return error("nothing to evaluate");
    Error e;
    if (!checkLet(*prog_, b, e)) {
        state_[kLetSlot] = SlotState::Error;
        flash(b, false);
        return error(e.msg);
    }
    const Text name = prog_->letName(b);
    Text done, bad;
    for (int s = 0; s < kSlots; s++) {
        const uint16_t pb = playing_[s];
        if (!pb || !usesLet(*prog_, prog_->at(pb).first, b)) continue;
        Label err;
        if (evaluateBlock(s, pb, err)) {
            done += (done.empty() ? "" : " ") + slotName(s);
        } else if (bad.empty()) {
            bad = slotName(s) + ": " + err;
        }
    }
    state_[kLetSlot] = SlotState::Edited;
    flash(b, bad.empty());
    if (!bad.empty()) return error(name + ": " + bad);
    if (done.empty()) return info(name + " fits (no playing block uses it)");
    info(name + ": re-evaluated " + done);
}

// Check and play block b on slot s (b need not be s's selected block).
bool Editor::evaluateBlock(int s, uint16_t b, Label& err) {
    const uint16_t sel = prog_->block[s];
    prog_->block[s] = b;
    Error e;
    bool ok = checkBlock(*prog_, s, e) && (!trackerMode_ || trackerCheck(*prog_, s, e));
    if (!ok) err = e.msg;
    else if (out_ && !out_->evaluate(*prog_, s, err)) ok = false;
    prog_->block[s] = sel;
    if (ok) {
        state_[s] = SlotState::Playing;
        perfForget(s);
        playing_[s] = b;
        playPage_[s] = -1;
    } else if (b == sel) {
        state_[s] = SlotState::Error;
    }
    return ok;
}

// After an edit of a let: every block using it must still type-check (an
// empty let can't be used at all).
bool Editor::checkLetUsers(Program& p, uint16_t let, Text& err) const {
    if (!let) return true;
    for (int i = 0; i < p.allBlockCount(); i++) {
        const uint16_t b = p.allBlockAt(i);
        if (b == let || !usesLet(p, p.at(b).first, let)) continue;
        const Text who = p.isLet(b) ? Text(p.letName(b)) : slotName(p.blockSlot(b));
        if (!p.at(let).first) {
            err = who + " uses " + p.letName(let);
            return false;
        }
        Error e;
        if (!(p.isLet(b) ? checkLet(p, b, e) : checkBlockNode(p, b, e))) {
            err = who + " uses " + p.letName(let) + ": " + e.msg;
            return false;
        }
    }
    return true;
}

// Delete on a let's top: refused while something uses it ("" = it can go)
Text Editor::letInUse(uint16_t let) const {
    const Text who = letUserName(*prog_, let);
    return who.empty() ? who : Text(prog_->letName(let)) + " is used by " + who + " (change that first)";
}

// The string id of the first free letN (-1: the string table is full)
int Editor::newLetName() {
    for (int k = 0; k < 1000; k++) {
        char name[16];
        const int len = snprintf(name, sizeof name, "let%d", k);
        const int id = prog_->findString(name, len);
        if (id >= 0 && prog_->letByName(id)) continue;
        return id >= 0 ? id : prog_->intern(name, len);
    }
    return -1;
}

// Shift+Config on the lets page: the keyboard screen renames the let
void Editor::openRenameKeyboard() {
    const uint16_t b = prog_->block[kLetSlot];
    if (!b || emptyRowIndex() >= 0) return error("no let to rename (start one first)");
    abortEdit();
    kbdOpen_ = true;
    kbdRename_ = true;
    kbdPage_ = false;
    kbdBlock_ = b;  // the let's node (a comment keeps its list index here)
    kbdText_ = prog_->letName(b);
    kbdPos_ = (int)kbdText_.size();
    kbdSel_ = 0;
    kbdCaps_ = false;
    kbdMax_ = kMaxStringLen;
    menuOpen_ = false;
    kbdTitle_ = "rename " + Text(prog_->letName(b));
    info("keyboard: pads type, arrows + Screen 1 type the lit key, jog moves the cursor, Screen 8 OK, Screen 7 Cancel");
}

void Editor::renameLetTo(const Text& text) {
    Program& p = *prog_;
    const uint16_t b = (uint16_t)kbdBlock_;
    kbdRename_ = false;
    if (kbdBlock_ <= 0 || p.blockIndex(b) < 0 || !p.isLet(b)) return error("let gone");
    Text t = text;
    while (!t.empty() && t.back() == ' ') t.pop_back();
    const Text old = p.letName(b);
    if (t == old) return info("name unchanged");
    const char* why = letNameIssue(p, t.c_str(), (int)t.size());
    if (why[0]) return error(why);
    const int from = (int)p.at(b).b, to = p.intern(t.c_str(), (int)t.size());
    if (to < 0) return error("too many names (the string table is full)");
    if (uint8_t* d = reserveUndo('R', 10)) {  // undo step: the let and both names
        memcpy(d, &b, 2);
        memcpy(d + 2, &from, 4);
        memcpy(d + 6, &to, 4);
    }
    renameLet(b, from, to);
    info("renamed " + old + " to " + t);
}

// The let and every name of it in the code (the live copies were expanded:
// nothing to re-evaluate)
void Editor::renameLet(uint16_t b, int from, int to) {
    Program& p = *prog_;
    if (!b || !p.isLet(b)) return;
    p.at(b).b = (uint32_t)to;
    for (int i = 0; i < p.allBlockCount(); i++) renameVars(p, p.at(p.allBlockAt(i)).first, from, to);
    renameInPages(p.str(from), p.str(to));
    changes_++;
}

}  // namespace tc
TC_COLD_END
