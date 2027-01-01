// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Free typing (1.2): the current block's code as text with a text cursor.
// While something is being typed the shown text (text_) is what was typed;
// the tree underneath is its last version that parses and type-checks, so
// the code stays valid at every moment. Leaving the block, Play, a menu, the
// jog ... need the text to be valid ("settle"); Esc goes back to the tree's.
//   The cursor: a slot between two items (a word, a number, an operator, a
//   bracket), or an item selected (Left / Right go slot, item, slot ...).
//   Typing in a slot adds an item (its spaces come by themselves), typing on
//   a selected item replaces it. Never inside a word.
//   Brackets and quotes come in pairs; the cursor holds the new bracket's
//   partner: Left / Right take steps in and out.
//   Suggestions: names that make the block valid here, Tab takes one.
#include "editor_impl.h"
#include "wrap.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {

static bool chDigit(char c) { return c >= '0' && c <= '9'; }
static bool chLetter(char c) { return chAlnum(c) && !chDigit(c); }
static bool chOp(char c) { return c && strchr("#|+-*/<>~%$.=&^!?@:", c); }
static bool chSuffix(char c) { return c && strchr("*/!@?%:", c); }  // after a step in "..."
static char chLow(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }
static char closerOf(char c) { return c == '[' ? ']' : c == '<' ? '>' : c == '{' ? '}' : c == '(' ? ')' : 0; }
static char openerOf(char c) { return c == ']' ? '[' : c == '>' ? '<' : c == '}' ? '{' : c == ')' ? '(' : 0; }

// 0: no match, 1: s starts with p, 2: s is p (case ignored)
static int nameMatch(const char* s, const char* p, int n) {
    for (; n > 0; s++, p++, n--)
        if (!*s || chLow(*s) != chLow(*p)) return 0;
    return *s ? 1 : 2;
}

// The items of a text, in order: [a, b), str = inside "..." (its quotes too)
namespace {
struct Items {
    const char* t;
    int n;
    int i = 0, a = 0, b = 0;
    bool in = false, str = false;
    Items(const char* text, int len) : t(text), n(len) {}
    bool next() {
        while (i < n && chSpace(t[i])) i++;
        if (i >= n) return false;
        a = i;
        const char c = t[i++];
        str = in;
        if (c == '"') {
            in = !in;
            str = true;
        } else if (chAlnum(c) || ((c == '-' || c == '.') && i < n && chDigit(t[i]) && (a == 0 || !chAlnum(t[a - 1])) &&
                                  (c == '-' ? in || (a && t[a - 1] == '(') : in))) {
            while (i < n) {
                const char d = t[i];
                const bool more = i + 1 < n && chAlnum(t[i + 1]);
                if (chAlnum(d) || d == '\'' || (d == '.' && more && (in || chDigit(t[i - 1]))) || (in && d == ':' && more)) i++;
                else break;
            }
        } else if (in) {
            if (c == '.')
                while (i < n && t[i] == '.') i++;
        } else if (chOp(c)) {
            while (i < n && chOp(t[i])) i++;
        }
        b = i;
        return true;
    }
    bool quote() const { return t[a] == '"'; }
};
}  // namespace

// ---- the text --------------------------------------------------------------

uint32_t Editor::textKeyNow() const {
    uint32_t key = 2166136261u;
    const uint16_t b = cps_ ? prog_->cpsExpr : cursor_ || gapSeq_ ? prog_->block[slot_] : 0;
    for (uint32_t v : {changes_, (uint32_t)slot_, (uint32_t)b, (uint32_t)cps_, (uint32_t)textMode()}) key = (key ^ v) * 16777619u;
    return key;
}

// The tree's text of the current block (the pattern, without its "d1 $ ").
void Editor::textLoad() {
    const Program& p = *prog_;
    textN_ = 0;
    textLong_ = false;
    textPre_.clear();
    if (cps_) {
        for (int i = 0; i < tokUsedN_; i++) tokSpans_[tokUsed_[i]] = Span{0, 0};
        tokUsedN_ = tokN_ = 0;
        tokValid_ = false;
        Renderer r(text_, kTextMax + 1, tokSpans_);
        r.setBreaks(true);
        textPre_ = "setcps (";
        if (p.cpsExpr) textN_ = r.expr(p, p.cpsExpr);
        tokRecord(p.cpsExpr);
        textLong_ = r.overflow();
    } else {
        const uint16_t b = cursor_ || gapSeq_ ? p.block[slot_] : 0, e = b ? p.at(b).first : 0;
        if (e && buildTokens()) {
            const Span& sp = tokSpans_[e];
            textPre_.assign(tokText_, sp.start);
            textN_ = sp.end - sp.start;
            textLong_ = textN_ > kTextMax || sp.end >= kTokText;
            if (textLong_) textN_ = 0;
            memcpy(text_, tokText_ + sp.start, (size_t)textN_);
        } else if (letsPage()) {
            textPre_ = Text("let ") + (b ? p.letName(b) : "x") + " = ";
        } else {
            textPre_ = slotName(slot_) + " $ ";
        }
    }
    if (textLong_) textN_ = 0;
    text_[textN_] = 0;
    textKey_ = textKeyNow();
    textChg_ = changes_;
    textSeq_ = encSeq_;
    memcpy(encText_, gEncoders, sizeof encText_);
}

// The text cursor where the tree's cursor is. changed: after an edit, the
// value it is on is selected (typing replaces it).
void Editor::textFromCursor(bool changed) {
    uint32_t was = 2166136261u, now = was;
    for (int i = 0; i < textN_; i++) was = (was ^ (uint8_t)text_[i]) * 16777619u;
    textLoad();
    for (int i = 0; i < textN_; i++) now = (now ^ (uint8_t)text_[i]) * 16777619u;
    if (now != was) fieldN_ = 0, curOn_ = false;  // other text (another block): its placeholders are gone
    textStop();
    caret_ = anchor_ = 0;
    if (!textN_) return;
    int a = 0, b = 0;
    bool item = false;
    if (cps_) {
        const Span& sp = tokSpans_[cursor_];
        a = sp.start, b = sp.end;
        item = cursor_ && !prog_->at(cursor_).first;
    } else {
        const int pre = textPre_.size();
        int c = tokenIndex();
        const bool sect = changed && c >= 0 && isSection(prog_->at(cursor_).kind);
        for (int i = 0; sect && i < tokN_; i++)  // (|+ n 12): its operator, not the bracket
            if (toks_[i].node == cursor_ && toks_[i].end > toks_[i].start && chOp(text_[std::max(0, toks_[i].start - pre)])) c = i;
        if (selSeq_ && selFirst()) {
            a = tokSpans_[selFirst()].start - pre, b = tokSpans_[selLast()].end - pre;
            item = true;
        } else if (c >= 0) {
            a = toks_[c].start - pre, b = toks_[c].end - pre;
            item = sect || toks_[c].kind == kTokSym || (toks_[c].kind == kTokNode && !prog_->at(toks_[c].node).first);
        }
    }
    a = std::max(0, std::min(a, textN_));
    b = std::max(a, std::min(b, textN_));
    anchor_ = a;
    caret_ = changed && item ? b : a;
}

// The tree's cursor where the text cursor is (the text is settled). useGap:
// in a slot of a "..." its gap (keys that insert), else the item after it.
void Editor::textToCursor(bool useGap) {
    if (!textN_) return;
    const Program& p = *prog_;
    selA_ = selB_ = selSeq_ = 0;
    const int a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    if (cps_) {
        textLoad();
        uint16_t best = p.cpsExpr;
        for (int i = 0; i < tokUsedN_; i++) {
            const Span& sp = tokSpans_[tokUsed_[i]];
            if (!p.at(tokUsed_[i]).first && sp.start <= b && sp.end >= a && sp.end > sp.start) {
                best = tokUsed_[i];
                if (sp.end >= b) break;
            }
        }
        cursor_ = best;
        return;
    }
    if (!buildTokens()) return;
    if (head_) {  // the block's $
        for (int i = 0; i < tokN_; i++)
            if (toks_[i].kind == kTokHead) return setToken(i);
    }
    const int pre = textPre_.size(), x = a + pre, y = b + pre;
    int at = -1, gap = -1, before = -1;
    for (int i = 0; i < tokN_; i++) {
        const Tok& t = toks_[i];
        if (t.kind == kTokTop || t.kind == kTokHead || t.kind == kTokPre) continue;
        if (t.kind == kTokGap) {
            if (t.start == x && gap < 0) gap = i;
            continue;
        }
        if (y > x ? t.start < y && t.end > x : t.start == x) {
            if (at < 0) at = i;
        }
        if (t.end <= x) before = i;
    }
    if (y > x && at >= 0 && toks_[at].end < y) {  // more than one item: whole steps of a "..." are a run
        uint16_t first = 0, last = 0, seq = 0;
        for (int i = 0; i < gapN_ && !first; i++) {
            const uint16_t s = gaps_[i].seq;
            for (uint16_t c = p.at(s).first; c; c = p.at(c).next) {
                const Span& sp = tokSpans_[c];
                if (sp.start < x || sp.end > y) continue;
                if (!first) first = c, seq = s;
                last = c;
            }
            if (first && (tokSpans_[first].start != x || tokSpans_[last].end != y)) first = 0;
        }
        if (first) {
            selA_ = first, selB_ = last, selSeq_ = seq;
            cursor_ = last;
            gapSeq_ = 0;
            headGap_ = preSym_ = onOp_ = false;
            return;
        }
    }
    // in a slot: the item after it, at the end of a "..." its gap, else the item before
    const int i = useGap && gap >= 0 && y == x ? gap : at >= 0 ? at : gap >= 0 ? gap : before;
    if (i >= 0) setToken(i);
}

void Editor::textSync() {
    if (textMode() && !textOpen_ && !menuOpen_ && textKey_ != textKeyNow()) textFromCursor(textKey_ && textChg_ != changes_);
    else if (textMode() && !textOpen_ && !menuOpen_ && textSeq_ != encSeq_) {  // an encoder turned: E1(4)'s 4
        const int c = caret_, a = anchor_, n = textN_;
        memcpy(textAlt_, text_, (size_t)n + 1);
        textLoad();
        caret_ = textMap(textAlt_, c);
        anchor_ = a == c ? caret_ : textMap(textAlt_, a);
        fieldsMap(textAlt_, n, false);
    }
}

void Editor::setTextMode(bool on) {
#if TC_FREE_TYPING
    textMode_ = on;
#else
    (void)on;
#endif
    textClose();
    if (on) textFromCursor(false);
}

// Typing over (a word, a bracket's partner, the suggestions); the text stays.
void Editor::textStop() {
    selShift_ = head_ = false;
    wordOpen_ = opOpen_ = autoSp_ = autoDollar_ = typedSp_ = selNew_ = false;
    hold_ = false;
    textCol_ = -1;
    offersClose();
}

void Editor::offersClose() {
    offers_ = picked_ = fieldPop_ = run_.on = false;
    if (!menuOpen_) menu_.clear();
}

// Forget what was typed since the last valid version.
void Editor::textClose() {
    textStop();
    fieldN_ = 0, curOn_ = false;
    textOpen_ = textNew_ = textBad_ = false;
    textOk_ = true;
    textKey_ = 0;
}

bool Editor::inString(int at) const {
    bool in = false;
    for (int i = 0; i < at && i < textN_; i++) in ^= text_[i] == '"';
    return in;
}

bool Editor::textPut(int at, const char* s) {
    const int k = (int)strlen(s);
    if (textN_ + k > kTextMax) return error("the block is too long"), false;
    memmove(text_ + at + k, text_ + at, (size_t)(textN_ - at + 1));
    memcpy(text_ + at, s, (size_t)k);
    textN_ += k;
    fieldsShift(at, k);
    if (caret_ >= at) caret_ += k;
    anchor_ = caret_;
    textTouched();
    return true;
}

void Editor::textCut(int a, int b) {
    if (b <= a) return;
    memmove(text_ + a, text_ + b, (size_t)(textN_ - b + 1));
    textN_ -= b - a;
    fieldsShift(a, a - b);
    if (caret_ >= b) caret_ -= b - a;
    else if (caret_ > a) caret_ = a;
    anchor_ = caret_;
    textTouched();
}

void Editor::textTouched() {
    if (!textOpen_) textVoices_ = blockVoices();
    textOpen_ = textNew_ = true;
    textBad_ = false;
    textVer_++;
}

// ---- text -> tree ----------------------------------------------------------

// `t` with a ~ where a step is still missing: "", [ ], `bd |`, `<bd ,>`.
int Editor::textFilled(const char* t, int n, char* out) const {
    int k = 0;
    bool in = false;
    char last = 0;  // the last character that isn't a space, in this string
    for (int i = 0; i < n && k < kTextMax; i++) {
        const char c = t[i];
        if (in && !chSpace(c)) {
            const bool ends = c == '"' || c == ']' || c == '>' || c == '}' || c == ')' || c == ',' || c == '|';
            if (ends && (last == '"' || last == '[' || last == '<' || last == '{' || last == ',' || last == '|') && k + 2 < kTextMax) {
                out[k++] = '~';
                if (c == '|' || c == ',') out[k++] = ' ';
            }
        }
        if (c == '"') in = !in, last = in ? '"' : 0;
        else if (!chSpace(c)) last = c;
        out[k++] = c;
    }
    out[k] = 0;
    return k;
}

static bool sameTree(const Program& p, uint16_t a, uint16_t b) {
    const Node &x = p.at(a), &y = p.at(b);
    if (x.kind != y.kind || x.flags != y.flags || x.a != y.a || x.b != y.b) return false;
    uint16_t c = x.first, d = y.first;
    for (; c && d; c = p.at(c).next, d = p.at(d).next)
        if (!sameTree(p, c, d)) return false;
    return !c && !d;
}

// The old tree `o` changed into `n` in place: nodes that stay keep their
// ids (the steps lit while the block plays). Returns the root to use.
static uint16_t mergeTree(Program& p, uint16_t o, uint16_t n) {
    if (p.at(o).kind != p.at(n).kind) {
        p.freeTree(o);
        return n;
    }
    Node &x = p.at(o), &y = p.at(n);
    x.flags = y.flags, x.type = y.type, x.a = y.a, x.b = y.b;
    uint16_t oc = x.first, nc = y.first, tail = 0;
    y.first = 0;
    x.first = 0;
    p.freeTree(n);
    int on = 0, nn = 0;
    for (uint16_t c = oc; c; c = p.at(c).next) on++;
    for (uint16_t c = nc; c; c = p.at(c).next) nn++;
    while (nc) {
        const uint16_t nnext = p.at(nc).next;
        // the rest is shorter: old ones not in it go; longer: a new one unless it's the old one here
        while (oc && on > nn && !sameTree(p, oc, nc)) {
            const uint16_t gone = oc;
            oc = p.at(oc).next, on--;
            p.at(gone).next = 0;
            p.freeTree(gone);
        }
        uint16_t use = nc;
        p.at(nc).next = 0;
        if (oc && (on >= nn || sameTree(p, oc, nc))) {
            const uint16_t old = oc;
            oc = p.at(oc).next, on--;
            p.at(old).next = 0;
            use = mergeTree(p, old, nc);
        }
        if (tail) p.at(tail).next = use;
        else p.at(o).first = use;
        tail = use;
        nc = nnext, nn--;
    }
    while (oc) {
        const uint16_t gone = oc;
        oc = p.at(oc).next;
        p.at(gone).next = 0;
        p.freeTree(gone);
    }
    return o;
}

// Does `t` parse and fit as the block's code? keep: it becomes the code.
bool Editor::textTry(const char* t, int n, bool keep) {
    n = textFilled(t, n, textFill_);
    bool str = false;
    for (int i = 0; i < n; i++) {  // no ?? holes (the parser takes them)
        str ^= textFill_[i] == '"';
        if (!str && !holesOk_ && textFill_[i] == '?') return textErr_ = "? goes after a step in \"...\"", false;
    }
    const uint16_t blk = cps_ ? 0 : prog_->block[slot_];
    if (!cps_ && !blk) return false;
    Error e;
    if (!beginEdit()) return false;
    Program& P = *prog_;
    uint16_t x = parseExpr(P, textFill_, n, e);
    if (!x) {
        abortEdit();
        textErr_ = e.msg[0] ? Label(e.msg) : Label("not finished");
        return false;
    }
    EncoderTyped enc[16];
    const int encs = encodersTyped(P, x, enc, 16);
    const uint16_t old = cps_ ? P.cpsExpr : P.at(blk).first;
    if (keep && old && sameTree(P, old, x)) {  // as it was (but for E1(4)'s 4)
        abortEdit();
        if (encs) encodersFromText(old, enc, encs);
        return true;
    }
    if (old && keep) {
        const uint16_t root = mergeTree(P, old, x);
        if (cps_) P.cpsExpr = root;
        else P.at(blk).first = root;
        x = root;
    } else if (old) {
        P.replace(old, x);
        P.freeTree(old);
    } else {
        P.appendChild(blk, x);
    }
    Text err;
    if (!recheck(P, err)) {
        abortEdit();
        textErr_ = err;
        return false;
    }
    if (!keep) return abortEdit(), true;
    if (!endEdit(x, false)) return false;
    if (encs) encodersFromText(x, enc, encs);
    return true;
}

// After a change: is it valid, what fits; a finished word goes into the tree.
void Editor::textChanged() {
    textStopSpans();
    textOk_ = textTry(text_, textN_, false);
    suggest();
    if (textOk_ && !wordOpen_ && !opOpen_ && textTry(text_, textN_, true)) textNew_ = false;
    if (hold_) return holdInfo();
    if (offers_) return offersInfo();
    info(textOk_ ? Label("ok") : Label("typing: ") + textErr_);
}

// (the token cache holds spans of the tree before: a new render clears them)
void Editor::textStopSpans() { tokValid_ = false; }

// The typed text into the tree, the tree's own text shown again. False: it
// doesn't fit; it stays, with the reason, and nothing else happens.
bool Editor::textSettle(bool voices) {
    if (!textMode_ || !textOpen_) return true;
    bool blank = true;
    for (int i = 0; i < textN_; i++) blank &= chSpace(text_[i]);
    if (blank && !cps_) {  // all deleted: the block goes
        const uint16_t b = prog_->block[slot_];
        textClose();
        if (b && prog_->at(b).first) {
            cursor_ = b;
            gapSeq_ = 0;
            deleteNode();
        }
        dropEmptyBlocks();
        textFromCursor(false);
        return true;
    }
    if (textNew_) fieldClose();
    curOn_ = false;
    if (textNew_ && !textTry(text_, textN_, true)) {
        textStop();
        for (int i = 0; i < fieldN_; i++)
            if (text_[fields_[i].a] == '_') {  // a placeholder with nothing in it: there
                fieldGo(i);
                textBad_ = true;
                return false;
            }
        textBad_ = true;
        error(textErr_ + "  (Esc goes back)");
        return false;
    }
    const uint16_t blk = prog_->block[slot_];
    if (voices && !cps_ && blk && blockVoices() > textVoices_ && beginEdit()) {  // overlapping notes: # voices N
        voicesBefore_ = textVoices_;
        Text err;
        voicesAdded_ = 0;
        raiseVoices();
        if (!voicesAdded_ || !recheck(*prog_, err)) abortEdit(), voicesAdded_ = 0;
        else endEdit(prog_->at(blk).first, false);
    }
    const int c = caret_, a = anchor_, n = textN_;
    memcpy(textAlt_, text_, (size_t)n + 1);
    const int fields = fieldN_;
    textClose();
    fieldN_ = fields;
    gapSeq_ = 0;
    headGap_ = preSym_ = onOp_ = false;
    cursor_ = cps_ ? prog_->cpsExpr : prog_->at(blk).first;
    textLoad();
    caret_ = textMap(textAlt_, c);
    anchor_ = a == c ? caret_ : textMap(textAlt_, a);
    fieldsMap(textAlt_, n, false);
    return true;
}

bool Editor::textLeave(bool gap) {
    if (!textMode() || menuOpen_ || kbdOpen_) return true;
    textSync();
    if (!textSettle()) return false;
    textToCursor(gap);
    return true;
}

// Where place `at` of the typed text is in the tree's own text (which may
// have other spaces, brackets around `a | b`, a ~ ...).
int Editor::textMap(const char* from, int at) const {
    int k = 0;
    for (int i = 0; i < at; i++) {
        if (chSpace(from[i])) continue;
        for (int j = k; j < textN_ && j < k + 6; j++)
            if (text_[j] == from[i]) {
                k = j + 1;
                break;
            }
    }
    if (at && chSpace(from[at - 1]))
        while (k < textN_ && chSpace(text_[k])) k++;
    return k;
}

// ---- moving ----------------------------------------------------------------

// the slot after an item ending at b: past the spaces, before the next item
int Editor::slotAfter(int b) const {
    int i = b;
    while (i < textN_ && chSpace(text_[i])) i++;
    return i < textN_ ? i : b;
}

bool Editor::itemAfter(int at, int& a, int& b) const {
    Items it(text_, textN_);
    while (it.next())
        if (it.b > at) return a = it.a, b = it.b, true;
    return false;
}
bool Editor::itemBefore(int at, int& a, int& b) const {
    Items it(text_, textN_);
    bool any = false;
    while (it.next() && it.b <= at) a = it.a, b = it.b, any = true;
    return any;
}

void Editor::textMove(int dir, bool select, bool word) {
    int a, b;
    const int lo = std::min(anchor_, caret_), hi = std::max(anchor_, caret_);
    const bool head = head_;
    if (select) {  // Shift: item by item, the anchor stays
        if (!selShift_ && lo != hi) anchor_ = dir > 0 ? lo : hi, caret_ = dir > 0 ? hi : lo;  // an item the arrows chose: more on either side
        textStop();
        selShift_ = true;
        const bool back = lo != hi && (caret_ > anchor_) != (dir > 0);
        if (dir > 0 ? itemAfter(caret_, a, b) : itemBefore(caret_, a, b)) {
            if (anchor_ == caret_) anchor_ = dir > 0 ? a : b;  // without the space beside it
            caret_ = dir > 0 ? b : a;
        }
        if (back) {  // one item less: to the end / start of the next one still in
            if (dir < 0) caret_ = caret_ > anchor_ && itemBefore(caret_, a, b) ? std::max(b, anchor_) : anchor_;
            else caret_ = caret_ < anchor_ && itemAfter(caret_, a, b) ? std::min(a, anchor_) : anchor_;
        }
        return textCaretInfo();
    }
    textStop();
    if (word) {  // from item to item
        if (dir > 0 ? itemAfter(hi, a, b) : itemBefore(lo, a, b)) {
            while (text_[a] == '"' && (dir > 0 ? itemAfter(b, a, b) : itemBefore(a, a, b))) {}
            anchor_ = a, caret_ = b;
        }
        return textCaretInfo();
    }
    if (hi > lo) {
        caret_ = anchor_ = dir > 0 ? slotAfter(hi) : lo;
    } else if (dir > 0 ? itemAfter(caret_, a, b) : itemBefore(caret_, a, b)) {
        if (text_[a] == '"') caret_ = anchor_ = dir > 0 ? slotAfter(b) : a;  // a quote: over it
        else if (!head) anchor_ = a, caret_ = b;
    } else if (dir < 0 && !cps_ && textN_) {
        head_ = true;  // left of the pattern: the block's $
    }
    textCaretInfo();
}

// Rows and columns as the code view wraps them (wrap.h): the place on row
// `row` (-1: the last) nearest to column `col`.
void Editor::textRow(int at, int& row, int& col, int& rows) {
    const int pre = textPre_.size(), n = pre + textN_;
    tokValid_ = false;
    memcpy(tokText_, textPre_.c_str(), (size_t)pre);
    memcpy(tokText_ + pre, text_, (size_t)textN_ + 1);
    TextWrap w(tokText_, n, wrapCols_);
    row = col = 0;
    if (at < textN_) {
        w.at(pre + at, row, col);
    } else if (n > 0) {
        w.at(n - 1, row, col);
        col++;
    }
    rows = w.rows();
}
int Editor::textPlace(int row, int col) {
    int best = 0, bestD = 0x7FFF, r, c, rows;
    auto see = [&](int at) {
        textRow(at, r, c, rows);
        if (row < 0) row = rows - 1;
        const int d = c > col ? c - col : col - c;
        if (r == row && d < bestD) best = at, bestD = d;
    };
    see(0);
    Items it(text_, textN_);
    while (it.next()) see(it.a), see(slotAfter(it.b));
    return best;
}

void Editor::textLine(int dir) {
    int row, col, rows;
    textRow(std::min(anchor_, caret_), row, col, rows);
    const int goal = textCol_ >= 0 ? textCol_ : col;
    if (row + dir >= 0 && row + dir < rows) {
        textStop();
        caret_ = anchor_ = textPlace(row + dir, goal);
    } else {
        if (!textSettle()) return;
        const uint32_t was = textKeyNow();
        const int before = emptyRowIndex();
        blockStep(dir);
        dropEmptyBlocks();
        if (textKeyNow() == was && emptyRowIndex() == before) {  // no block there: the line's start / end
            textStop();
            caret_ = anchor_ = dir < 0 ? 0 : textN_;
        } else {
            textFromCursor(false);
            caret_ = anchor_ = textPlace(dir > 0 ? 0 : -1, goal);
        }
    }
    textCol_ = goal;
    textCaretInfo();
}

void Editor::textJump(TextJump to, bool select) {
    if (!textReady()) return;
    if (to == TextJump::PrevItem || to == TextJump::NextItem) {
        const int dir = to == TextJump::NextItem ? 1 : -1;
        return textMove(dir, select, !select);
    }
    textStop();
    if (to == TextJump::All) {
        anchor_ = 0, caret_ = textN_;
        return textCaretInfo();
    }
    int row, col, rows;
    textRow(caret_, row, col, rows);
    caret_ = textPlace(row, to == TextJump::Home ? 0 : 0x3FFF);
    if (!select) anchor_ = caret_;
    textCaretInfo();
}

void Editor::textCaretInfo() {
    if (!textN_) return info(cursorInfo());
    if (head_) return info("the block's start: type a function to put in front, $ or Ctrl+Space lists them");
    const int a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    if (textOpen_ && !textOk_) return info(Label("not finished: ") + textErr_);
    if (b > a) {
        Label m = "on ";
        m.append(text_ + a, std::min(b - a, 60));
        return info(m + ": type over it, Shift+Up / Down change it");
    }
    info("type here, Ctrl+Space shows what fits");
}

// ---- brackets --------------------------------------------------------------

// The partner of the bracket at `at` (-1: none).
int Editor::partnerOf(int at) const {
    const char c = text_[at], o = openerOf(c) ? openerOf(c) : c, z = closerOf(o);
    if (!z || (inString(at) ? false : o == '<' || o == '{')) return -1;
    const int dir = c == o ? 1 : -1;
    const bool str = inString(at);
    bool in = str;
    int d = 0;
    for (int i = at; i >= 0 && i < textN_; i += dir) {
        if (text_[i] == '"') {
            if (str) return -1;
            in = !in;
            continue;
        }
        if (in != str) continue;
        if (text_[i] == c) d++;
        else if (text_[i] == (dir > 0 ? z : o) && --d == 0) return i;
    }
    return -1;
}

// The end of the step starting at i: to the next space, comma, | or closing
// bracket of the group around it; brackets, strings and a range (0 .. 7)
// inside it whole.
int Editor::stepEnd(int i) const {
    const bool str = inString(i);
    int d = 0;
    for (; i < textN_; i++) {
        const char c = text_[i];
        if (c == '"') {
            if (str) return i;
            for (i++; i < textN_ && text_[i] != '"'; i++) {}
            continue;
        }
        if (str && !d && c == ' ') {
            int j = i;
            while (text_[j] == ' ') j++;
            if (text_[j] == '.' && text_[j + 1] == '.') {
                for (j += 2; text_[j] == ' ';) j++;
                i = j - 1;
                continue;
            }
        }
        const bool angle = str || (c != '<' && c != '>');
        if (closerOf(c) && angle) d++;
        else if (openerOf(c) && angle && --d < 0) return i;
        else if (!d && (chSpace(c) || c == ',' || (str && c == '|'))) return i;
    }
    return i;
}

void Editor::holdStart(int open, int close, bool left) {
    hold_ = true;
    holdLeft_ = left;
    holdOpen_ = open;
    holdClose_ = close;
    caret_ = anchor_ = left ? open : close;
}

void Editor::holdInfo() {
    Label m;
    info(m.printf("holding %c: Left / Right move it over a step, type inside it, %c or Enter to finish",
                  text_[holdLeft_ ? holdOpen_ : holdClose_], text_[holdClose_]));
}

// The held bracket over the next step (dir > 0: to the right).
void Editor::holdMove(int dir) {
    const char o = text_[holdOpen_], z = text_[holdClose_];
    int open = holdOpen_, close = holdClose_;
    if (!holdLeft_ && dir > 0) {
        int i = close + 1;
        while (i < textN_ && chSpace(text_[i])) i++;
        const int e = i < textN_ ? stepEnd(i) : i;
        if (e <= i) return holdInfo();
        textCut(close, close + 1 == i || close > open + 1 ? close + 1 : i);  // an empty group: the space goes too
        const int gone = holdClose_ + 1 == i || holdClose_ > holdOpen_ + 1 ? 1 : i - holdClose_;
        close = e - gone;
        const char s[2] = {z, 0};
        if (!textPut(close, s)) return;
    } else if (!holdLeft_) {
        int last = -1;
        for (int i = open + 1; i < close;) {
            while (i < close && chSpace(text_[i])) i++;
            if (i >= close) break;
            last = i;
            const int e = stepEnd(i);
            i = e > i ? e : i + 1;
        }
        if (last < 0) return holdInfo();
        textCut(close, close + 1);
        int at = last;
        while (at > open + 1 && chSpace(text_[at - 1])) at--;
        const char s[3] = {z, at == last ? ' ' : (char)0, 0};
        if (!textPut(at, s)) return;
        close = at;
    } else if (dir < 0) {
        int a = -1, from = open;
        while (from > 0 && !strchr(",|\"", text_[from - 1]) && !(closerOf(text_[from - 1]) && partnerOf(from - 1) > close)) from--;
        for (int i = from; i < open;) {
            while (i < open && chSpace(text_[i])) i++;
            if (i >= open) break;
            a = i;
            const int e = stepEnd(i);
            i = e > i ? e : i + 1;
        }
        if (a < 0) return holdInfo();
        textCut(open, open + 1);
        const char s[2] = {o, 0};
        if (!textPut(a, s)) return;
        open = a;
    } else {
        int i = stepEnd(open + 1);
        while (i < close && chSpace(text_[i])) i++;
        if (i >= close) return holdInfo();  // the last step stays in
        const char s[2] = {o, 0};
        if (!textPut(i, s)) return;
        textCut(open, open + 1);
        open = i - 1;
    }
    holdStart(open, close, holdLeft_);
    textChanged();
}

// ---- typing ----------------------------------------------------------------

bool Editor::textReady() {
    if (!textMode_ || menuOpen_ || kbdOpen_ || playHeld_) return false;
    if (!cursorMode_) setCursorMode(true);
    textSync();
    return true;
}

// On an empty slot: a block to type in. False: no room for one.
bool Editor::textStart() {
    if (cps_ || textOpen_ || emptyRowIndex() < 0) return true;
    ensureBlock();
    if (!cursor_) return false;
    textLoad();
    caret_ = anchor_ = 0;
    return true;
}

bool Editor::typeText(char c) {
    if (c < ' ' || c > '~') return false;
    if (menuOpen_ && textMode_) return menuFilter(c), true;
    if (!textReady()) return false;
    if (textLong_) return error("this block is too long to type in"), true;
    padAgain_ = -1;
    pending_ = 0;
    newBlockArmed_ = false;
    voicesAdded_ = 0;
    if (c == ' ' && !textOpen_ && onEmptySlot()) return true;
    if (!textStart()) return true;
    typeKey(c);
    if (!textOpen_) dropEmptyBlocks();
    return true;
}

void Editor::typeKey(char c) {
    if (picked_ && offers_ && c == ' ') {  // one picked with Up / Down: Space takes it too
        const bool field = fieldPop_;
        offerTake(menuSel_);
        if (field || anchor_ != caret_) return;
    }
    if (hold_) {
        const char z = text_[holdClose_], o = text_[holdOpen_];
        if (c == z || (holdLeft_ && c == o)) {
            caret_ = anchor_ = holdClose_ + 1;
            hold_ = false;
            return textChanged();
        }
        if (c == ' ' && holdClose_ == holdOpen_ + 1) return holdInfo();
        if (holdLeft_) caret_ = anchor_ = holdClose_ + 1;
        hold_ = false;
    }
    if (caret_ != anchor_ && !typeOver(c)) return;
    if (c == '$' && caret_ == 0 && textN_ && !cps_) return openHere();  // the functions that go in front
    head_ = false;
    const bool in = inString(caret_);
    const bool word = wordOpen_, op = opOpen_, sp = autoSp_;
    typedSp_ = false;
    in ? typeStep(c, word, sp) : typeCode(c, word, op, sp);
}

// A key on a selection: true: go on at the text cursor.
bool Editor::typeOver(char c) {
    const int a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    const bool in = inString(a), one = b == a + 1;
    const char s = text_[a];
    if (c == ' ') {
        textStop();
        caret_ = anchor_ = slotAfter(b);
        textCaretInfo();
        return false;
    }
    const int mate = one ? partnerOf(a) : -1;
    if (mate >= 0 && (closerOf(c) || openerOf(c)) && (in || c == '(' || c == '[')) {  // [ ] into < >
        const char o = openerOf(c) ? openerOf(c) : c;
        text_[std::min(a, mate)] = o;
        text_[std::max(a, mate)] = closerOf(o);
        caret_ = anchor_ = a + 1;
        textTouched();
        return textChanged(), false;
    }
    const bool fresh = selNew_;
    selNew_ = false;
    if (!fresh) {
        if (in && (chSuffix(c) || c == ',' || c == '|' || c == '"' || c == '#' || openerOf(c) || (c == '(' && mate < 0))) {
            caret_ = anchor_ = b;  // behind it
            return true;
        }
        if (!in && chOp(c) && c != '-' && c != '.' && !chOp(s)) {
            caret_ = anchor_ = b;
            return true;
        }
        if (!in && (c == ',' || openerOf(c))) return caret_ = anchor_ = b, true;
        if (c == '"' && !in && mate >= 0) return caret_ = anchor_ = b, true;
        const bool open = (closerOf(c) && (in || c == '(' || c == '[')) || (c == '"' && !in);
        if (open && !chOp(s)) {  // around it
            const char o[2] = {c, 0}, z[2] = {c == '"' ? '"' : closerOf(c), 0};
            if (!textPut(b, z) || !textPut(a, o)) return false;
            textStop();
            if (c == '"') caret_ = anchor_ = b + 1;
            else holdStart(a, b + 1, false);
            return textChanged(), false;
        }
    }
    textCut(a, b);  // over it
    caret_ = anchor_ = a;
    textStop();
    if (fresh && c == '"' && in) return textChanged(), false;  // `s "` over the example
    if (chAlnum(c) || c == '-' || c == '.' || c == '~') wordOpen_ = true;
    if (!in && chOp(c)) opOpen_ = true, wordOpen_ = false;
    return true;
}

// what may stand right before a new item without a space
static bool opensItem(char c) { return !c || chSpace(c) || c == '(' || c == '[' || c == '"' || c == '<' || c == '{' || c == ','; }
// the same outside "...", where a quote before the cursor is a closing one
static bool opensCode(char c) { return c != '"' && opensItem(c); }

// Inside "..."
void Editor::typeStep(char c, bool word, bool sp) {
    const char prev = caret_ ? text_[caret_ - 1] : 0, next = text_[caret_];
    char s[4] = {c, 0, 0, 0};
    auto toStep = [&]() {  // back to the end of the step before the slot
        while (caret_ > 0 && chSpace(text_[caret_ - 1])) caret_--;
        anchor_ = caret_;
        return caret_ > 0 && !strchr("\"[<{(,|", text_[caret_ - 1]);
    };
    auto fresh = [&]() {  // a new item here: a space before it, and after it
        if (!opensItem(prev) && !chSuffix(prev) && !textPut(caret_, " ")) return false;
        const char nx = text_[caret_];
        autoSp_ = false;
        if (nx && !chSpace(nx) && !strchr("\"]>}),|*/!@?%", nx)) {
            if (!textPut(caret_, " ")) return false;
            caret_ = --anchor_;
            autoSp_ = true;
        }
        return true;
    };
    if (c == ' ') {
        wordOpen_ = false;
        if (sp && next == ' ') {
            caret_ = ++anchor_;
            autoSp_ = false;
        } else if (chSpace(next)) {
            caret_ = anchor_ = slotAfter(caret_);
        } else if (!opensItem(prev)) {
            if (!textPut(caret_, " ")) return;
            typedSp_ = word;
        }
        return textChanged();
    }
    if (chAlnum(c) || c == '\'' || c == '.' || c == '-' || c == '~' || c == ':') {
        if (c == ':' && !word && !toStep()) return error(": goes after a step");
        if (c == '~' && word && prev && !opensItem(prev) && !chSuffix(prev)) word = false;
        if (!word && c != ':' && !fresh()) return;
        if (!textPut(caret_, s)) return;
        wordOpen_ = c != '~';
        return textChanged();
    }
    wordOpen_ = autoSp_ = false;
    if (chSuffix(c) || c == '(' || c == ',' || c == '|') {
        if (!toStep()) return error(Label() + c + " goes after a step");
        if (c == ',') s[1] = ' ';
        if (c == '|') s[0] = ' ', s[1] = '|', s[2] = ' ';
        if (c == '(') s[1] = ')';
        const bool space = (c == ',' || c == '|') && chSpace(text_[caret_]);
        if (space) textCut(caret_, slotAfter(caret_));
        if (!textPut(caret_, s)) return;
        if (c == '(') caret_ = --anchor_;
        return textChanged();
    }
    if (closerOf(c)) {
        const bool arg = chSuffix(prev);  // bd*<..>: a group for the mark, no step to take in
        if (!arg && !fresh()) return;
        s[1] = closerOf(c);
        if (!textPut(caret_, s)) return;
        autoSp_ = false;
        caret_ = --anchor_;
        if (!arg) holdStart(caret_ - 1, caret_, false);
        return textChanged();
    }
    if (openerOf(c)) {
        for (int i = caret_ - 1; i >= 0 && text_[i] != '"'; i--)  // out of the group of that kind around it
            if (text_[i] == openerOf(c) && partnerOf(i) >= caret_) {
                caret_ = anchor_ = partnerOf(i) + 1;
                return textChanged();
            }
        if (c == ')' || !toStep()) return error(Label("no ") + openerOf(c) + " to close here");
        int from = caret_, a = caret_;  // around the step before
        while (from > 0 && !strchr(",|\"", text_[from - 1]) && !(closerOf(text_[from - 1]) && partnerOf(from - 1) >= caret_)) from--;
        for (int i = from; i < caret_;) {
            while (i < caret_ && chSpace(text_[i])) i++;
            a = i;
            const int e = stepEnd(i);
            i = e > i ? e : i + 1;
        }
        const int z = caret_ + 1;
        const char o[2] = {openerOf(c), 0};
        if (!textPut(caret_, s) || !textPut(a, o)) return;
        holdStart(a, z, true);
        return textChanged();
    }
    if (c == '"' || c == '#') {  // out of the string
        while (caret_ < textN_ && text_[caret_] != '"') caret_++;
        if (caret_ < textN_) caret_++;
        anchor_ = caret_;
        if (c == '#') return typeCode(c, false, false, false);
        return textChanged();
    }
    error(Label("no ") + c + " inside \"...\"");
}

// Outside "...": functions, controls, numbers, operators
void Editor::typeCode(char c, bool word, bool op, bool sp) {
    const char prev = caret_ ? text_[caret_ - 1] : 0, next = text_[caret_];
    char s[4] = {c, 0, 0, 0};
    int a, b;
    const int nextAt = slotAfter(caret_);
    const char nextItem = nextAt < textN_ ? text_[nextAt] : 0;
    auto before = [&]() { return opensCode(prev) || textPut(caret_, " "); };
    auto after = [&]() {
        const char nx = text_[caret_];
        autoSp_ = false;
        if (!nx || chSpace(nx) || strchr(")],", nx)) return true;
        if (!textPut(caret_, " ")) return false;
        caret_ = --anchor_;
        return autoSp_ = true;
    };
    if (c == ' ') {
        wordOpen_ = opOpen_ = false;
        for (int i = 0; i < fieldN_; i++)
            if (chSpace(next) && fields_[i].a == nextAt && !fieldNeedsMore()) {  // the next placeholder
                if (curOn_) return (void)fieldNext();
                textChanged();
                return fieldGo(i);
            }
        if (sp && next == ' ') {
            caret_ = ++anchor_;
            autoSp_ = false;
        } else if (chSpace(next) && !chOp(nextItem) && nextItem) {
            caret_ = anchor_ = nextAt;
        } else if (!opensCode(prev)) {
            if (!textPut(caret_, " ")) return;
            typedSp_ = word || op;
        }
        return textChanged();
    }
    if (chAlnum(c) || (c == '\'' && word) || (c == '.' && word && chDigit(prev)) || (c == '/' && word && chDigit(prev) && !chLetter(next))) {
        opOpen_ = false;
        if (!word) {
            // in front of a pattern: a function, with its $
            const bool first = !itemBefore(caret_, a, b) || text_[a] == '$' || text_[a] == '[' || text_[a] == ',';
            const bool head = chLetter(c) && !cps_ && first && nextItem && (chAlnum(nextItem) || nextItem == '"' || nextItem == '(' || nextItem == '[');
            if (!before()) return;
            if (head) {
                caret_ = anchor_ = slotAfter(caret_);
                if (!textPut(caret_, " $ ")) return;
                caret_ = anchor_ = caret_ - 3;
                autoDollar_ = true;
                autoSp_ = false;
            } else if (!after()) {
                return;
            }
        }
        if (!textPut(caret_, s)) return;
        wordOpen_ = true;
        return textChanged();
    }
    wordOpen_ = false;
    if (c == '$' && nextItem == '$') {  // the one that is there
        if (chSpace(prev)) textCut(caret_, nextAt);
        caret_ = anchor_ = slotAfter(slotAfter(caret_) + 1);
        textStop();
        return textChanged();
    }
    if (c == '-' && !op && itemBefore(caret_, a, b) && chLetter(text_[a])) {  // gain (-1)
        if (!before() || !textPut(caret_, "(-)")) return;
        caret_ = --anchor_;
        wordOpen_ = true;
        return textChanged();
    }
    if (chOp(c)) {
        if (c == '-' && prev == '(') {
            if (!textPut(caret_, s)) return;
            wordOpen_ = true;
            return textChanged();
        }
        if (!op && (!before() || !after())) return;
        if (!textPut(caret_, s)) return;
        opOpen_ = true;
        return textChanged();
    }
    opOpen_ = autoSp_ = false;
    if (c == '"' && nextItem == '"') {  // into the string that is there
        caret_ = anchor_ = nextAt + 1;
        return textChanged();
    }
    if (c == '"' || c == '(' || c == '[') {
        // E1( : its value
        const bool enc = c == '(' && caret_ > 1 && text_[caret_ - 2] == 'E' && text_[caret_ - 1] >= '1' && text_[caret_ - 1] <= '8' &&
                         (caret_ == 2 || opensItem(text_[caret_ - 3]));
        if ((!enc && !before()) || !after()) return;
        autoSp_ = false;
        s[1] = c == '"' ? '"' : closerOf(c);
        if (!textPut(caret_, s)) return;
        caret_ = --anchor_;
        if (c != '"') holdStart(caret_ - 1, caret_, false);
        return textChanged();
    }
    if (c == ')' || c == ']') {
        for (int i = caret_ - 1; i >= 0; i--)
            if (text_[i] == openerOf(c) && !inString(i) && partnerOf(i) >= caret_) {
                caret_ = anchor_ = partnerOf(i) + 1;
                return textChanged();
            }
        return error(Label("no ") + openerOf(c) + " to close here");
    }
    if (c == ',') {
        while (caret_ > 0 && chSpace(text_[caret_ - 1])) caret_--;
        anchor_ = caret_;
        if (chSpace(text_[caret_])) textCut(caret_, slotAfter(caret_));
        if (textPut(caret_, ", ")) textChanged();
        return;
    }
    error(Label("no ") + c + " here");
}

// An item (or a selection) goes, with a space beside it.
void Editor::textErase(int a, int b) {
    if (b == a + 1) {
        if (text_[a] == '"') {  // a quote stays: step over it; "" goes
            const int dir = inString(a) ? -1 : 1;
            int z = a + dir;
            while (z >= 0 && z < textN_ && chSpace(text_[z])) z += dir;
            if (z >= 0 && z < textN_ && text_[z] == '"') return textErase(std::min(a, z), std::max(a, z) + 1);
            caret_ = anchor_ = caret_ > a ? a : b;
            return info("select the string (Shift+arrows) to delete it");
        }
        const int mate = partnerOf(a);
        if (mate >= 0) {  // a bracket goes with its partner
            textStop();
            const int lo = std::min(a, mate), hi = std::max(a, mate);
            textCut(hi, hi + 1);
            textCut(lo, lo + 1);
            caret_ = anchor_ = a < mate ? lo : hi - 1;
            return textChanged();
        }
    }
    textStop();
    textCut(a, b);
    caret_ = anchor_ = a;
    if (inString(a) ? opensItem(a ? text_[a - 1] : 0) : opensCode(a ? text_[a - 1] : 0))  // first in its group: the space after it
        while (chSpace(text_[a])) textCut(a, a + 1);
    if (a > 0 && chSpace(text_[a - 1]) && (a == textN_ || chSpace(text_[a]) || strchr("\"]>})", text_[a]))) {
        while (caret_ > 0 && chSpace(text_[caret_ - 1]) && (caret_ == textN_ || chSpace(text_[caret_]) || strchr("\"]>})", text_[caret_])))
            textCut(caret_ - 1, caret_);
    }
    caret_ = anchor_ = slotAfter(caret_);
    textChanged();
}

void Editor::textDelete(bool back) {
    int a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    if (hold_) {  // the brackets go, what is in them stays
        const int o = holdOpen_, z = holdClose_;
        textStop();
        textCut(z, z + 1);
        textCut(o, o + 1);
        caret_ = anchor_ = o;
        return textChanged();
    }
    if (b > a) return textErase(a, b);
    if (back && typedSp_) {  // the space just typed: back in the word
        textStop();
        textCut(caret_ - 1, caret_);
        wordOpen_ = true;
        return textChanged();
    }
    if (back && (wordOpen_ || opOpen_) && caret_ > 0) {  // still typing it: a character
        const bool sp = autoSp_, dollar = autoDollar_, word = wordOpen_;
        textCut(caret_ - 1, caret_);
        const char prev = caret_ ? text_[caret_ - 1] : 0;
        if (word ? !(chAlnum(prev) || prev == '\'' || prev == '.' || prev == ':' || prev == '-') : !chOp(prev)) {
            textStop();
            if (sp && text_[caret_] == ' ') textCut(caret_, caret_ + 1);
            if (dollar && !strncmp(text_ + caret_, " $ ", 3)) textCut(caret_, caret_ + 3);
        }
        return textChanged();
    }
    if (back ? !itemBefore(caret_, a, b) : !itemAfter(caret_, a, b)) return error(back ? "nothing to the left" : "nothing to the right");
    textErase(a, b);
}

// ---- suggestions -----------------------------------------------------------

// The value a new `code` leaves selected: its first number, or what is in
// its first "...".
static void firstValue(const char* c, int& a, int& b) {
    a = b = (int)strlen(c);
    for (int i = 0; c[i]; i++) {
        if (c[i] == '"') {
            a = i + 1;
            for (b = a; c[b] && c[b] != '"'; b++) {}
            return;
        }
        if (chDigit(c[i]) && (i == 0 || !chAlnum(c[i - 1]))) {
            a = i && c[i - 1] == '-' ? i - 1 : i;
            for (b = i; chDigit(c[b]) || (c[b] == '.' && chDigit(c[b + 1])); b++) {}
            return;
        }
        while (chAlnum(c[i]) && chAlnum(c[i + 1])) i++;
    }
}

// `code` in place of [a, b), if the block is valid with it.
bool Editor::offer(int a, int b, const Text& code, bool trial) {
    if (code.overflowed() || menu_.full()) return false;
    const int k = code.size();
    if (trial) {
        if (textN_ - (b - a) + k > kTextMax) return false;
        memcpy(textAlt_, text_, (size_t)a);
        memcpy(textAlt_ + a, code.c_str(), (size_t)k);
        memcpy(textAlt_ + a + k, text_ + b, (size_t)(textN_ - b));
        if (!textTry(textAlt_, textN_ - (b - a) + k, false)) return false;
    }
    MenuItem& it = menuTmp_;
    it = MenuItem{};
    it.spec.code = code;
    it.spec.seq = (uint16_t)a;
    it.spec.pos = b;
    int f = 0;
    while (code[f] == ' ') f++;
    it.label = Label(code.c_str() + f);
    while (it.label.back() == ' ') it.label.pop_back();
    it.checked = true;
    return menu_.push_back(it);
}

// The same for a function's form with ?? for `args` arguments; the label has
// their types.
bool Editor::offerFn(int a, int b, const char* form, int id, int args) {
    holesOk_ = true;
    const bool ok = offer(a, b, form, true);
    holesOk_ = false;
    if (!ok) return false;
    MenuItem& it = menu_.back();
    if (!args) return true;
    it.spec.launch = id + 1;
    const int at = it.label.find(" ??");
    it.label.resize(at);
    if (it.label[0] == '(') it.label = Label(Text(it.label.c_str() + 1).c_str());
    it.label += "  ";
    for (int i = 0; i < args; i++) it.label = it.label + (i ? ", " : "") + fieldTypeName(id, i);
    return true;
}

// A function chosen in a menu of the tree's (Screen 1, FX1): around the
// pattern s.target, its ?? as placeholders.
void Editor::textWrapFn(const EditSpec& s) {
    if (!buildTokens()) return;
    const Program& p = *prog_;
    const int pre = textPre_.size(), a = tokSpans_[s.target].start - pre, b = tokSpans_[s.target].end - pre;
    if (a < 0 || b > textN_ || b <= a) return error("can't put it here");
    const bool whole = s.target == p.at(p.block[slot_]).first, dollar = whole || (a > 1 && text_[a - 2] == '$' && b == textN_) || (a && text_[a - 1] == '(' && text_[b] == ')');
    const Text code = (dollar ? "" : "(") + s.code + " $ ";
    textStop();
    if (!dollar && !textPut(b, ")")) return;
    if (!textPut(a, code.c_str())) return;
    fieldsFill(a, a + code.size(), s.launch - 1);
    textStop();
    textChanged();
    if (fieldN_) fieldGo(0);
}

// The control whose "..." the text cursor is in: its name, or "".
Label Editor::stringOwner() const {
    int i = caret_;
    while (i > 0 && text_[i - 1] != '"') i--;
    i -= 2;
    while (i >= 0 && (chSpace(text_[i]) || text_[i] == '(')) i--;
    int a = i + 1;
    while (a > 0 && (chAlnum(text_[a - 1]) || text_[a - 1] == '\'')) a--;
    Label l;
    if (i >= a) l.assign(text_ + a, i + 1 - a);
    return l;
}

// Names that start with the word at the text cursor [a, b) and fit there
// (an empty word: everything that fits), up to `most`.
void Editor::offerNames(int a, int b, int most, bool pin) {
    offerStart(a, b, most, pin);
    while (offerStep()) {}
}

// The same, one name per offerStep(): on the device a name is up to six
// trials of a few ms each, so the main loop runs them in between
// (offerMore()). What is in "..." is there at once.
void Editor::offerStart(int a, int b, int most, bool pin) {
    run_.on = run_.menu = false;
    run_.pin = pin;
    const int n = caret_ - a;
    if (inString(a)) {
        const char* w = text_ + a;
        const bool pad = n == 0 && a < textN_ && !chSpace(text_[a]) && !strchr(")],", text_[a]);
        const Text lead = a && !opensItem(text_[a - 1]) ? " " : "";
        const Label ctl = stringOwner();
        const Text tail = pad && !strchr("\"]>}|*/!@?%", text_[a]) ? " " : "";
        auto name = [&](const char* s) {
            if (s[0] && menu_.size() < most && (n == 0 || nameMatch(s, w, n) == 1)) offer(a, b, lead + s + tail, false);
        };
        if (ctl == "drum" && blockIdentity()) {
            const Identity* bi = blockIdentity();
            for (int i = 0; i < bi->ndrums; i++) name(bi->drums[i].name);
        } else if (ctl == "s" || ctl == "sound") {
            for (int i = 0; i < kInstrumentSlots; i++) name(midiSlot() ? midiNames_[i] : samples_[i]);
            for (int id = 0; id < kBankSounds && !midiSlot(); id++)  // then the other banks'
                if (bankOf(id) != bank_) name(banks_[bankOf(id)][bankSlot(id)]);
        }
        if (n) return;
        // the marks for the step before, a rest
        int e = a;
        while (e > 0 && chSpace(text_[e - 1])) e--;
        if (e > 0 && !strchr("\"[<{(,|*/!@?%", text_[e - 1]))
            for (const char* m : {"*2", "/2", "!2", "@2", "?", "(3,8)", "*<2 3>"}) offer(e, e, m, true);
        offer(a, a, lead + "~" + tail, true);
        return;
    }
    run_.a = (int16_t)a, run_.b = (int16_t)b, run_.n = (int16_t)n, run_.most = (int16_t)most;
    run_.len = (int16_t)(n ? n : 1);  // short names first
    run_.id = 0;
    run_.level = 0;
    run_.last = -1;
    run_.sigN = 0;
    run_.ver = textVer_;
    run_.on = true;
}

// How well a name fits the filter of the menu being searched: 0 first, -1 not.
static int labelMatch(const char* l, const char* f);
static int nameLevel(const char* name, const Str<24>& f) {
    if (f.empty()) return 0;
    const int m = labelMatch(name, f.c_str());
    return m >= 3 ? 0 : m ? 1 : -1;
}

// The library's name or the project's let after `last` in the alphabet (ids
// from libCount(): lets), at this level of the filter.
int Editor::offerNext(int last) const {
    auto nameOf = [&](int i) -> const char* {
        if (i < libCount()) return libIsOp(i) || libIsAlias(i) ? nullptr : lib(i).name;
        const uint16_t l = prog_->allBlockAt(i - libCount());
        return prog_->isLet(l) && prog_->at(l).first ? prog_->letName(l) : nullptr;
    };
    const int all = libCount() + (letsPage() ? 0 : prog_->allBlockCount());
    const char* after = last >= 0 && last < all ? nameOf(last) : nullptr;
    int best = -1;
    for (int i = 0; i < all; i++) {
        const char* s = nameOf(i);
        if (!s || nameLevel(s, run_.filter) != run_.level) continue;
        if (after) {
            const int c = menuKeyCmp(s, after);
            if (c < 0 || (c == 0 && i <= last)) continue;
        }
        if (best < 0 || menuKeyCmp(s, nameOf(best)) < 0) best = i;
    }
    return best;
}

bool Editor::offerStep() {
    if (run_.on && (run_.ver != textVer_ || menu_.size() >= run_.most || (run_.menu && (!menuOpen_ || !menuText_)))) run_.on = false;
    if (!run_.on) return false;
    if (run_.menu) {  // the device's menu: in its order
        const int next = offerNext(run_.last);
        if (next < 0) {
            run_.last = -1;
            if (run_.level++ == 0 && !run_.filter.empty() && menu_.empty()) return true;  // then a match inside a word
            return run_.on = false;
        }
        run_.last = (int16_t)next;
        next < libCount() ? offerLib(next) : offerLet(prog_->letName(prog_->allBlockAt(next - libCount())));
        return true;
    }
    const int lets = letsPage() ? 0 : prog_->allBlockCount();  // the project's
    for (; run_.len <= 24; run_.len++, run_.id = 0)
        while (run_.id < libCount() + lets) {
            const int id = run_.id++;
            const char* w = text_ + run_.a;
            if (id < libCount()) {
                const LibEntry& e = lib(id);
                if (libIsOp(id) || libIsAlias(id) || (int)strlen(e.name) != run_.len) continue;
                if (run_.n && !nameMatch(e.name, w, run_.n)) continue;
                offerLib(id);
                return true;
            }
            const uint16_t l = prog_->allBlockAt(id - libCount());
            if (!prog_->isLet(l) || !prog_->at(l).first) continue;
            const char* name = prog_->letName(l);
            if ((int)strlen(name) != run_.len || (run_.n && nameMatch(name, w, run_.n) != 1)) continue;
            offerLet(name);
            return true;
        }
    return run_.on = false;
}

// The ways to write a name at [run_.a, run_.b), the first that fits. What
// fits depends on the types alone, so the names after one of the same
// signature only try its form (or are skipped: none fitted). A control can
// also be refused for itself (not on the Tracker): that says nothing about
// the others.
static constexpr int kLetKind = 255;  // (not remembered)
template <class F>
bool Editor::offerForms(const char* sig, int kind, int count, bool control, F&& form) {
    int at = 0;
    while (at < run_.sigN && !(run_.sig[at].kind == kind && !strcmp(run_.sig[at].sig, sig))) at++;
    if (at < run_.sigN) return run_.sig[at].form >= 0 && form(run_.sig[at].form);
    int got = -1;
    for (int f = 0; f < count && got < 0; f++)
        if (form(f)) got = f;
    if ((got >= 0 || !control) && at < kSigs && kind != kLetKind) run_.sig[run_.sigN++] = {sig, (uint8_t)kind, (int8_t)got};
    return got >= 0;
}

bool Editor::offerPlace(Text& lead, Text& tail) const {
    const int a = run_.a;
    const int b = std::max(a, (int)run_.b);  // (what is replaced ends there)
    const bool pad = run_.n == 0 && b < textN_ && !chSpace(text_[b]) && !strchr(")],", text_[b]);
    lead = a && !opensCode(text_[a - 1]) ? " " : "";
    tail = pad ? " " : "";
    int pa, pb;
    return itemBefore(a, pa, pb) && !chOp(text_[pa]) && !closerOf(text_[pa]);  // after a value or a pattern
}

void Editor::offerName(const char* sig, int kind, const Text& name, const Text& arg, bool control) {
    const int a = run_.a, b = run_.b, n = run_.n;
    Text lead, tail;
    const bool chain = offerPlace(lead, tail);
    const Text full = arg.empty() ? name : name + " " + arg;
    offerForms(sig, kind, 6, control, [&](int f) {
        switch (f) {
            case 0: return n && offer(a, b, name, true);  // the word alone: what follows are its arguments
            case 1: return !n && arg.empty() && offer(a, b, lead + name + tail, true);
            case 2: return !arg.empty() && offer(a, b, lead + full + tail, true);
            case 3: return control ? chain && offer(a, b, lead + "# " + full + tail, true) : offer(a, b, lead + "(" + full + ")" + tail, true);
            case 4: return !control && chain && offer(a, b, lead + "$ " + full + tail, true);  // fast 4 rev: fast 4 $ rev
            default: return !control && offer(a, b, lead + full + " $ ", true);
        }
    });
}

void Editor::offerLet(const char* name) { offerName(name, kLetKind, name, "", false); }

void Editor::offerLib(int id) {
    const LibEntry& e = lib(id);
    const int a = run_.a, b = run_.b, n = run_.n, was = menu_.size();
    if (run_.menu && id == run_.exact) return;  // there already
    if (run_.pin)  // these too, first
        for (const int16_t f : fits_)
            if (f == id) return;
    const int kind = (int)e.cat * 8 + (int)e.device;
    if (e.cat == Cat::Control) {
        Text arg;
        if (!controlFits(id) || !controlArg(e.name, arg)) return;
        if (!midiSlot() && (!strcmp(e.name, "s") || !strcmp(e.name, "sound")) && samples_[0][0])
            arg = Text("\"") + samples_[0] + "\"";
        offerName(e.sig, kind, e.name, arg, true);
    } else if (const int args = fnArgs(id); args <= 0) {
        offerName(e.sig, kind, e.name, "", false);
    } else {
        // with arguments: tried with ?? for them, as many as leave room for
        // the pattern behind it, else all (a value: range 1 5 sine)
        Text lead, tail;
        const bool chain = offerPlace(lead, tail);
        Text all = e.name, most1 = all;
        for (int i = 0; i < args; i++) {
            all += " ??";
            if (i < args - 1) most1 += " ??";
        }
        offerForms(e.sig, kind, 7, false, [&](int f) {
            switch (f) {
                case 0: return n && offer(a, b, e.name, true);
                case 1: return offerFn(a, b, (lead + most1 + tail).c_str(), id, args - 1);
                case 2: return args > 1 && offerFn(a, b, (lead + "(" + most1 + ")" + tail).c_str(), id, args - 1);
                case 3: return chain && offerFn(a, b, (lead + "$ " + most1 + tail).c_str(), id, args - 1);
                case 4: return offerFn(a, b, (lead + most1 + " $ ").c_str(), id, args - 1);
                case 5: return tail.empty() && offerFn(a, b, (lead + all).c_str(), id, args);
                default: return offerFn(a, b, (lead + "(" + all + ")" + tail).c_str(), id, args);
            }
        });
    }
    // the word as it stands isn't news
    const int len = (int)strlen(e.name);
    if (menu_.size() > was && n && b - a == len && menu_.back().spec.code.size() == len && !strncmp(menu_.back().spec.code.c_str(), text_ + a, (size_t)len))
        menu_.pop_back();
}

// Up to n more names (the device's main loop, with setLazyMenus()); false:
// there is nothing left to search.
bool Editor::offerMore(int n) {
    if (!run_.on) return false;
    const Label err = textErr_;
    const bool none = menu_.empty();
    while (n-- > 0 && offerStep()) {}
    textErr_ = err;
    if (!run_.menu && none && !menu_.empty()) {
        offers_ = true;
        menuSel_ = 0;
        offersInfo();
    }
    if (run_.menu && menuOpen_ && menuText_) {
        menuNext_ = menu_.size();
        if (!menu_.empty()) run_.good = run_.filter;
        else if (!run_.on) menuNothing();
    }
    return run_.on;
}

void Editor::offersInfo() { info(Label("Tab: ") + menu_[menuSel_].label + (menu_.size() > 1 ? "   (Up / Down: others)" : "")); }

void Editor::suggest() {
    offersClose();
    if (!wordOpen_) return;
    int a = caret_;
    while (a > 0 && (chAlnum(text_[a - 1]) || text_[a - 1] == '\'')) a--;
    if (a == caret_ || !chLetter(text_[a])) return;
    const Label err = textErr_;
    menuSel_ = 0;
    offerStart(a, caret_, kOffers);
    while (!lazyMenus_ && offerStep()) {}
    textErr_ = err;
    offers_ = !menu_.empty();
    if (!offers_) menu_.clear();
}

int Editor::typeOffers(int& from) const {
    from = caret_;
    if (!offers_) return 0;
    from = menu_[0].spec.seq;
    return menu_.size();
}

void Editor::offerTake(int i) {
    const Text code = menu_[i].spec.code;
    const int a = menu_[i].spec.seq, b = menu_[i].spec.pos, fn = menu_[i].spec.launch - 1;
    if (fieldPop_) return fieldTake(code, a, b);
    const bool dollar = autoDollar_;
    menuOpen_ = false;
    textStop();
    textCut(a, b);
    if (!textPut(a, code.c_str())) return;
    if (fn >= 0) {  // a function with arguments: its placeholders
        if (dollar && !strncmp(text_ + a + code.size(), "$ ", 2) && code.back() == ' ') textCut(a + code.size(), a + code.size() + 2);
        const int was = fieldN_;
        fieldsFill(a, a + code.size(), fn);
        curOn_ = false;
        textStop();
        textChanged();
        for (int f = 0; f < fieldN_ && fieldN_ > was; f++)
            if (fields_[f].a >= a) return fieldGo(f);
        return;
    }
    if (curOn_ && a >= cur_.a && a <= cur_.b && code.find(" ") < 0) return (void)fieldNext();  // a word over a placeholder: taken
    int va, vb;
    firstValue(code.c_str(), va, vb);
    if (va > 1 && va < vb && code[va - 1] == ' ') {  // # room 0.3: the value is a placeholder
        int s = va - 1;
        while (s > 0 && chAlnum(code[s - 1])) s--;
        const int id = libFind(code.c_str() + s, va - 1 - s);
        if (id >= 0 && lib(id).cat == Cat::Control) {
            fieldAdd(id, 0, a + va, a + vb);
            curOn_ = false;
            textChanged();
            const int f = fieldAt(a + va, a + vb);
            if (f >= 0) return fieldGo(f);
        }
    }
    if (va < vb) {
        anchor_ = a + va, caret_ = a + vb;
        selNew_ = true;
    } else {
        caret_ = a + code.size();
        while (caret_ > a && chSpace(text_[caret_ - 1])) caret_--;
        if (dollar && !strncmp(text_ + caret_, " $ ", 3)) caret_ += 3;  // `rev $ `: on to the pattern
        else if (caret_ < textN_) caret_ = slotAfter(caret_);
        anchor_ = caret_;
    }
    const bool fresh = selNew_;
    textChanged();
    selNew_ = fresh;
    int f = 0;
    while (code[f] == ' ') f++;
    const Label l = code.c_str() + f;
    if (textOk_) info(l + (va < vb ? ": type its value, or go on" : ""));
}

bool Editor::typeTab() {
    if (!textMode_ || menuOpen_) return false;
    while (!offers_ && offerMore(1)) {}  // still searching: up to the first
    if (!offers_ && (fieldN_ || curOn_)) return fieldNext();
    if (!offers_) {  // `# cutoff ` Tab, `off ` Tab: the word's arguments
        if (!textOpen_ || textOk_ || anchor_ != caret_ || !caret_ || inString(caret_) || text_[caret_ - 1] != ' ') return false;
        const int at = caret_;
        int e = at;
        while (e > 0 && text_[e - 1] == ' ') e--;
        int a = e;
        while (a > 0 && (chAlnum(text_[a - 1]) || text_[a - 1] == '\'')) a--;
        if (a == e || !chLetter(text_[a])) return false;
        const Text word(text_ + a, e - a);
        const Label err = textErr_;
        menu_.clear();
        caret_ = e;
        offerNames(a, at, 1);
        caret_ = anchor_ = at;
        textErr_ = err;
        if (menu_.empty() || strncmp(menu_[0].spec.code.c_str(), word.c_str(), (size_t)word.size()) || menu_[0].spec.code[word.size()] != ' ') return menu_.clear(), false;
        menuSel_ = 0;
    }
    offerTake(menuSel_);
    return true;
}

// The names the wheel goes through (jogFits()), for the one at a: the first in
// the menu, in the same order. They keep its arguments.
void Editor::offerFits(int a, const Str<24>& f) {
    int b = a;
    while (b < textN_ && (chAlnum(text_[b]) || text_[b] == '\'')) b++;
    menuSel_ = 0;
    for (const int16_t id : fits_) {
        if (nameLevel(lib(id).name, f) < 0) continue;
        if (f.empty() && id == (int)prog_->at(cursor_).a) menuSel_ = menu_.size();
        offer(a, b, lib(id).name, false);
    }
}

// Where the function `fn` ends, its name ending at b, with its own arguments:
// all but the pattern it works on (`every 4 (fast 2)` of `every 4 (fast 2) $ x`,
// `fast 2` of `fast 2 (s "bd")`); a control's value goes with it.
int Editor::callEnd(uint16_t fn, int b) {
    const Program& p = *prog_;
    const uint16_t app = p.parentOf(fn);
    if (!app || p.at(app).kind != Kind::App || p.at(app).first != fn || !buildTokens()) return b;
    const int id = (int)p.at(fn).a, a = b;
    int k = 0;
    for (uint16_t x = p.at(fn).next; x; x = p.at(x).next) k++;
    if (lib(id).cat != Cat::Control && k >= fnArgs(id)) k = fnArgs(id) - 1;
    for (uint16_t x = p.at(fn).next; x && k > 0; x = p.at(x).next, k--) b = std::max(b, tokSpans_[x].end - textPre_.size());
    if (b > textN_) return a;
    while (b < textN_ && text_[b] == ')' && partnerOf(b) >= a) b++;  // (its brackets aren't in the span)
    return b;
}

// Ctrl+Space: everything that fits at the text cursor, as a menu (typing
// filters it). On an item: what could stand there instead (of a function, with
// its arguments).
void Editor::openHere() {
    if (!textReady() || textLong_) return;
    if (!textStart()) return;
    int a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    if (b == a + 1 && text_[a] == '(' && !inString(a) && itemAfter(b, a, b)) anchor_ = a, caret_ = b;  // on a bracket: what it starts with
    if (b > a && !inString(a) && chOp(text_[a]) && text_[a] != '$') {  // on an operator: the others that fit
        int e = a;
        while (e < b && chOp(text_[e])) e++;
        if (e == b) {
            if (!textLeave(false)) return;
            if (cursor_ && ((prog_->at(cursor_).kind == Kind::Op && onOperator()) || isSection(prog_->at(cursor_).kind))) return openOps();
        }
    }
    bool pin = false;
    if (b > a && !inString(a) && chLetter(text_[a])) {  // on a function's name: the wheel's names, then all that works there with its own arguments
        int e = a;
        while (e < b && (chAlnum(text_[e]) || text_[e] == '\'')) e++;
        if (e == b) {
            if (!textLeave(false)) return;
            pin = cursor_ && prog_->at(cursor_).kind == Kind::Fn;
            a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
            if (pin) jogFits(false), b = callEnd(cursor_, b);
        }
    }
    if (b == a + 1 && text_[a] == '$' && !inString(a)) a = b = slotAfter(b);  // on a $: what goes behind it
    if (wordOpen_ && a == b)
        while (a > 0 && (chAlnum(text_[a - 1]) || text_[a - 1] == '\'')) a--;
    textStop();
    const int caret = caret_;
    menuBuild();
    buildOnly_ = false;
    caret_ = a;  // no word: all of them
    const bool lazy = lazyMenus_ && !inString(a);
    int pins = 0;
    if (lazy) {
        run_.filter.clear();
        run_.good.clear();
        run_.pins = pin;
        menuSearch(a, b);
    } else {
        if (pin) offerFits(a, Str<24>());
        pins = menu_.size();
        offerNames(a, b, kMenuMax, pin);
    }
    caret_ = caret;
    if (menu_.empty() && !lazy) {
        if (!textOpen_) dropEmptyBlocks();
        return error(textOpen_ && !textOk_ ? Label("nothing fits: ") + textErr_ : Label("nothing fits here"));
    }
    if (!inString(a) && !lazy) sortMenu(menu_, pins);
    const int sel = pin ? menuSel_ : 0;
    menuOpened(b > a ? "instead" : "fits here");
    menuSel_ = sel;
}

void Editor::menuOpened(const char* title) {
    menuTitle_ = title;
    menuSel_ = 0;
    menuNext_ = menu_.size();
    menuOpen_ = menuText_ = true;
    menuTouched_ = true;
    menuKey_ = 0;
    menuChecking_ = false;
    menuTotal_ = 0;
    menuWord_.clear();
    info("type to find one, Enter takes it, Esc closes");
}

// ---- a menu filtered by typing ---------------------------------------------

// 4: f is the label's first word, 3: it starts with f (signs aside), 2: a word of it does, 1: f is somewhere in it
static int labelMatch(const char* l, const char* f) {
    int best = 0;
    for (int i = 0; l[i]; i++) {
        int k = 0;
        while (f[k] && chLow(l[i + k]) == chLow(f[k])) k++;
        if (f[k]) continue;
        int s = 0;
        while (s < i && !chAlnum(l[s])) s++;
        if (s == i) return i == 0 && (!l[k] || l[k] == ' ') ? 4 : 3;
        best = std::max(best, !chAlnum(l[i - 1]) ? 2 : 1);
    }
    return best;
}

// The menu being searched, from the start with run_.filter. It is empty until
// offerMore() finds the first name; that can take long, so not here.
void Editor::menuSearch(int a, int b) {
    const int caret = caret_;
    const Str<24> f = run_.filter;
    menu_.clear();
    menuSel_ = 0;
    caret_ = a;
    offerStart(a, b, kMenuMax);
    run_.exact = -1;
    if (run_.pins) {
        const int id = f.empty() ? -1 : libFind(f.c_str(), f.size());
        bool there = false;
        for (const int16_t w : fits_) there |= w == id;
        if (id >= 0 && !there && !libIsOp(id) && !libIsAlias(id)) offerLib(id), run_.exact = (int16_t)id;  // the very name typed: before longer ones
        offerFits(a, f);
        run_.pin = true;
    }
    caret_ = caret;
    run_.filter = f;
    run_.menu = true;
    menuNext_ = menu_.size();
}

// Searched to the end and there is nothing.
void Editor::menuNothing() {
    if (!run_.filter.empty()) {  // the filter before it
        const Label f = Label("nothing that fits has ") + run_.filter;
        menuWord_ = run_.filter = run_.good;
        menuSearch(run_.a, run_.b);
        return error(f);
    }
    menuOpen_ = menuText_ = false;
    if (!textOpen_) dropEmptyBlocks();
    error("nothing fits here");
}

bool Editor::menuShow(const Str<24>& f) {
    if (menuText_ && run_.menu) {  // searched a name at a time: only the names with f
        menuWord_ = run_.filter = f;
        menuSearch(run_.a, run_.b);
        return true;
    }
    if (!menuTotal_) {
        if (menuNext_ < menu_.size()) checkMenu(menu_.size());
        if (!menuOpen_) return false;
        menuTotal_ = menu_.size();
        for (int i = 0; i < menuTotal_; i++) menu_[i].order = (uint16_t)i;
    }
    menu_.setSize(menuTotal_);
    int best = 0;
    for (const MenuItem& it : menu_) best = std::max(best, labelMatch(it.label.c_str(), f.c_str()));
    if (!best) {
        menuShow(menuWord_);
        return false;
    }
    // the best matches first (a match inside a word only if there's no other)
    auto rank = [&](const MenuItem& it) {
        const int m = labelMatch(it.label.c_str(), f.c_str());
        return (m >= std::min(best, 2) ? 3 - m : 4) * 0x1000 + it.order;
    };
    for (int i = 0; i < menuTotal_; i++) {
        int m = i;
        for (int k = i + 1; k < menuTotal_; k++)
            if (rank(menu_[k]) < rank(menu_[m])) m = k;
        if (m != i) menuTmp_ = menu_[i], menu_[i] = menu_[m], menu_[m] = menuTmp_;
    }
    int n = 0;
    while (n < menuTotal_ && rank(menu_[n]) < 0x4000) n++;
    menu_.setSize(n);
    menuNext_ = n;
    menuWord_ = f;
    menuSel_ = 0;
    menuTouched_ = true;
    return true;
}

void Editor::menuFilter(char c) {
    Str<24> f = menuWord_;
    f += c;
    if (f.overflowed() || !menuShow(f)) {
        if (menuOpen_) error(Label("nothing here has ") + f);
        return;
    }
    info(menuTitle_ + ": " + menuWord_ + "  (Enter takes it, Backspace, Esc closes)");
}

bool Editor::menuFilterBack() {
    if (!menuOpen_ || menuWord_.empty()) return false;
    Str<24> f = menuWord_;
    f.pop_back();
    menuShow(f);
    info(menuTitle_ + ": " + menuWord_);
    return true;
}

// ---- keys ------------------------------------------------------------------

bool Editor::textBusy() const { return textMode_ && (textOpen_ || hold_ || offers_); }

// Out of act(): a key for the text. True: done with it (or refused, the text
// isn't valid). False: it goes on, the text settled, the tree's cursor in place.
bool Editor::textAct(Action a) {
    if (!textMode() || menuOpen_ || kbdOpen_) return false;
    textSync();
    const bool sel = caret_ != anchor_, text = textN_ || textOpen_;
    switch (a) {
        case Action::Hush: case Action::SilenceSlot: case Action::UnmuteAll: case Action::PlayCancel: return false;
        case Action::Left: case Action::Right:
            if (!text) break;
            if (hold_) holdMove(a == Action::Left ? -1 : 1);
            else textMove(a == Action::Left ? -1 : 1, false, false);
            return true;
        case Action::SelLeft: case Action::SelRight:
            if (text) textMove(a == Action::SelLeft ? -1 : 1, true, false);
            return true;
        case Action::Up: case Action::Down:
            if (offers_) {
                const int n = menu_.size();
                menuSel_ = (menuSel_ + (a == Action::Down ? 1 : n - 1)) % n;
                picked_ = true;
                info(Label("Tab: ") + menu_[menuSel_].label);
                return true;
            }
            textLine(a == Action::Up ? -1 : 1);
            return true;
        case Action::Home: textJump(TextJump::Home, false); return true;
        case Action::Delete: case Action::Backspace: case Action::Unwrap:
            if (!text) break;
            textDelete(a != Action::Delete);
            return true;
        case Action::Confirm:
            if (offers_ && picked_) return typeTab();
            if (hold_) {
                caret_ = anchor_ = slotAfter(holdClose_ + 1);
                hold_ = false;
                textChanged();
                return true;
            }
            if (textSettle()) textCaretInfo();
            return true;
        case Action::Cancel:
            if (offers_) return offersClose(), textCaretInfo(), true;
            if (hold_) return textDelete(true), true;
            if (!textOpen_) return textCaretInfo(), true;
            if (textOk_) {
                if (textSettle()) textCaretInfo();
                return true;
            }
            textDrop();
            info("back to the last valid code");
            return true;
        case Action::Undo:
            if (textOpen_ && textNew_) return textDrop(), info("undone"), true;
            break;
        case Action::Copy:
            if (!sel) break;
            clip_.assign(text_ + std::min(anchor_, caret_), std::max(anchor_, caret_) - std::min(anchor_, caret_));
            if (clip_.overflowed()) return clip_.clear(), error("too much to copy"), true;
            clipText_ = true;
            clipMini_ = inString(std::min(anchor_, caret_));
            clipOp_.clear();
            info("copied " + clip_);
            return true;
        case Action::Paste:
            if (!clipText_ || !textReady()) break;
            typePaste();
            return true;
        default: break;
    }
    clipText_ = clipText_ && a != Action::Copy;
    if (!textSettle(a != Action::Undo)) return true;
    if (a < Action::WheelUp || a > Action::WheelDownFast) fieldN_ = 0;  // Play and the rest take the suggestions left
    switch (a) {  // the keys that change the item at the cursor; others insert in a slot
        case Action::WheelUp: case Action::WheelDown: case Action::WheelUpFast: case Action::WheelDownFast:
        case Action::Replace: case Action::Copy: case Action::StepRepeat: case Action::StepWeight:
        case Action::StepFast: case Action::StepSlow: case Action::Shift7:
            textToCursor(false);
            break;
        default: textToCursor(true); break;
    }
    return false;
}

void Editor::typePaste() {
    const Text what = clip_;
    if (!textStart()) return;
    const int a = std::min(anchor_, caret_), b = std::max(anchor_, caret_);
    textStop();
    textCut(a, b);
    caret_ = anchor_ = a;
    if (a && !(inString(a) ? opensItem(text_[a - 1]) : opensCode(text_[a - 1])) && !textPut(caret_, " ")) return;
    if (!textPut(caret_, what.c_str())) return;
    const char nx = text_[caret_];
    if (nx && !chSpace(nx) && !strchr("\"]>}),", nx)) textPut(caret_, " ");
    textChanged();
}

bool Editor::textCutOut() {
    if (!textReady() || caret_ == anchor_) return false;
    act(Action::Copy);
    if (clipText_) textErase(std::min(anchor_, caret_), std::max(anchor_, caret_));
    return true;
}

// What was typed since the last valid version goes.
void Editor::textDrop() {
    memcpy(textAlt_, text_, (size_t)textN_ + 1);
    textClose();
    if (!cps_) cursor_ = prog_->block[slot_] ? prog_->at(prog_->block[slot_]).first : 0;
    if (!cursor_ && !cps_ && prog_->block[slot_]) cursor_ = prog_->block[slot_];
    dropEmptyBlocks();
    gapSeq_ = 0;
    textLoad();
    textDiff();
}

// The text cursor behind what differs from the text before (textAlt_).
void Editor::textDiff() {
    const int m = (int)strlen(textAlt_);
    int i = 0, k = m, at = textN_;  // spaces don't count
    while (i < m && i < textN_ && textAlt_[i] == text_[i]) i++;
    for (int j = textN_;;) {
        while (k > i && chSpace(textAlt_[k - 1])) k--;
        while (j > i && chSpace(text_[j - 1])) j--;
        if (k <= i || j <= i || textAlt_[k - 1] != text_[j - 1]) break;
        k--, at = --j;
    }
    int a, b;
    caret_ = anchor_ = !textN_ ? 0 : itemBefore(at, a, b) && b == at ? slotAfter(at) : itemAfter(at, a, b) ? a : textN_;
}

// After a key that went on: the text cursor follows the tree's.
void Editor::textAfter(const TextWas& was, Action a) {
    if (!textMode() || menuOpen_ || kbdOpen_ || textOpen_) return;
    if (a == Action::Undo && textKey_ != textKeyNow() && was.key != 0) {
        memcpy(textAlt_, text_, (size_t)textN_ + 1);
        textLoad();
        textStop();
        return textDiff();
    }
    if (changes_ != was.changes && (a == Action::LineBreak || a == Action::Shift7) && textN_) {  // the cursor stays where it is
        const int c = caret_, n = anchor_;
        memcpy(textAlt_, text_, (size_t)textN_ + 1);
        textLoad();
        textStop();
        caret_ = textMap(textAlt_, c);
        anchor_ = n == c ? caret_ : textMap(textAlt_, n);
        return;
    }
    if (textKey_ != textKeyNow()) {
        const int end = std::max(anchor_, caret_), n = textN_;
        memcpy(textAlt_, text_, (size_t)n + 1);
        fieldsShift(std::min(anchor_, caret_), std::min(anchor_, caret_) - end);  // the one that changed is taken ...
        for (int i = 0; i < fieldN_; i++)  // ... (undone in the numbers: they are of the text before)
            if (fields_[i].a >= std::min(anchor_, caret_)) fields_[i].a = (int16_t)(fields_[i].a + end - std::min(anchor_, caret_)), fields_[i].b = (int16_t)(fields_[i].b + end - std::min(anchor_, caret_));
        const int fields = fieldN_;
        textFromCursor(changes_ != was.changes);
        fieldN_ = fields;
        return fieldsMap(textAlt_, n, true);
    }
    if (messageError_) return;  // nothing done: the cursor stays
    if (!was.menu && (cursor_ != was.cursor || gapSeq_ != was.gap || gapPos_ != was.gapPos)) textFromCursor(false);
}

Editor::TextWas Editor::textWas() const { return TextWas{textKey_, changes_, cursor_, gapSeq_, gapPos_, menuOpen_ || kbdOpen_}; }

}  // namespace tc
TC_COLD_END
