// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Encoders in code (docs/tidal_encoders.md): turning and pushing them, learning
// (a push on a number), and when the player hears about it.
#include "editor_impl.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {

// What encoder i does: in the block at the cursor, else in what plays (the
// page it is on needn't be open), else on this page.
EncoderUse Editor::encoderUseOf(int i) {
    const Program& p = *prog_;
    auto in = [&](uint16_t b) { return b ? findEncoder(p, p.at(b).first, i, p.blockSlot(b) >= kSampleSlots && !p.isLet(b)) : EncoderUse(); };
    EncoderUse u = in(p.block[slot_]);
    if (!u.node && out_) out_->encoderPlays(i, u);
    for (int k = 0; k < p.allBlockCount() && !u.node; k++) u = in(p.allBlockAt(k));
    return u;
}

Label Editor::encoderInfo(int i, const EncoderUse& u) const {
    Label m;
    char v[20];
    encoderNumber(num(encoderValue(i, u.scale)), v, sizeof v);
    return m.printf("E%d %s%s%s", i + 1, u.owner, u.owner[0] ? " " : "", v), m;
}

void Editor::encoderMoved(int i, uint32_t ms) {
    memcpy(prog_->encoders, gEncoders, sizeof gEncoders);
    encSeq_++;
    encNew_ |= 1u << i;
    encCc_ |= 1u << i;
    encSave_ = true;
    encMs_ = ms;
    textSync();  // the code shows the value
}

void Editor::turnEncoder(int i, int clicks, bool fine, uint32_t ms) {
    if (i < 0 || i >= kEncoders || !clicks) return;
    const EncoderUse u = encoderUseOf(i);
    Label m;
    if (!u.node) return info(m.printf("E%d isn't in the code (push it with the cursor on a number)", i + 1));
    if (encoderTurn(i, u, clicks, fine, ms)) encoderMoved(i, ms);
    info(encoderInfo(i, u));
}

// The number at the cursor (or the string with nothing else in it) an encoder
// can take the place of, 0: none.
uint16_t Editor::encoderPlace(float& value) const {
    const Program& p = *prog_;
    uint16_t n = gapSeq_ ? gapSeq_ : cursor_;  // a gap in "0.5" too
    if (!n || cps_ || (gapSeq_ && p.at(n).kind != Kind::MSeq) || onOperator() || preSym_ || headGap_) return 0;
    if (p.at(n).kind == Kind::Mini && p.at(n).first) n = p.at(n).first;
    if (p.at(n).kind == Kind::MSeq && p.at(n).first) n = p.at(n).first;
    if (p.at(n).kind != Kind::Num && p.at(n).kind != Kind::MNum) return 0;
    const Rational r = nodeRational(p.at(n));
    value = (float)r.num / (float)r.den;
    if (p.at(n).kind == Kind::Num) return n;
    if (p.at(n).next) return 0;
    n = p.parentOf(n);  // "0.5": the whole string
    if (n && p.at(n).kind == Kind::MSeq && !p.at(p.at(n).first).next) n = p.parentOf(n);
    return n && p.at(n).kind == Kind::Mini ? n : 0;
}

void Editor::pushEncoder(int i, bool shift, uint32_t ms, bool code) {
    if (i < 0 || i >= kEncoders) return;
    if (code && !perfOpen_ && !menuOpen_ && !kbdOpen_ && textLeave(false)) {
        float value = 0;
        if (const uint16_t n = encoderPlace(value)) return encoderHere(i, n, value, !shift, ms);
        const int was = shift && cursor_ && !cps_ ? encoderOf(*prog_, cursor_) : -1;
        if (was == i) return encoderAway(i, cursor_);
        if (was >= 0) return encoderHere(i, cursor_, num(encoderValue(was, encoderUse(*prog_, cursor_).scale)), false, ms);
    }
    const EncoderUse u = encoderUseOf(i);
    Label m;
    if (!u.node) return info(m.printf("E%d isn't in the code (push it with the cursor on a number)", i + 1));
    if (encoderPush(i)) encoderMoved(i, ms);
    info(encoderInfo(i, u) + (gEncoders[i].atStart ? " (its start, push again: back)" : ""));
}

// Learn: the number n becomes encoder i, which starts there. move: where the
// encoder was before, its value there stays as a number, in the code and in
// what plays. One undo step for all of it.
void Editor::encoderHere(int i, uint16_t n, float value, bool move, uint32_t ms) {
    Program& p = *prog_;
    Label m;
    const uint16_t b = p.block[slot_];
    // as it plays: then the new code can play at once (it sounds the same)
    const bool plays = !letsPage() && state_[slot_] == SlotState::Playing && playing_[slot_] == b && blockLaunch(p.at(b)) == Launch::Now;
    uint16_t roots[kMaxBlocks + 1];
    int others = 0;
    roots[others++] = b;
    for (int k = 0; k < p.allBlockCount(); k++) {
        const uint16_t x = p.allBlockAt(k);
        if (x != b && p.at(x).first && (encodersIn(p, p.at(x).first) >> i & 1)) roots[others++] = x;
    }
    const bool used = encoderUseOf(i).node != 0;
    if (!beginEdit()) return;
    if (move && others > 1) {
        abortEdit();
        if (!p.beginCheckpoint(*cp_, roots, others)) return error("too much code to edit at once");
    }
    if (move && used) {
        for (int k = 0; k < others; k++) {  // `let x = E1`: what it is where x is used
            if (p.isLet(roots[k])) continue;
            const EncoderUse u = findEncoder(p, p.at(roots[k]).first, i, p.blockSlot(roots[k]) >= kSampleSlots);
            if (u.node && p.isLet(p.parentOf(u.node))) encoderToNumber(p, u.node, num(encoderValue(i, u.scale)));
        }
        for (int k = 0; k < others; k++)
            encodersToNumbers(p, p.at(roots[k]).first, 1u << i, !p.isLet(roots[k]) && p.blockSlot(roots[k]) >= kSampleSlots, false);
    }
    Node& nd = p.at(n);
    if (nd.first) p.freeTree(nd.first);
    nd.first = 0;
    nd.kind = Kind::Fn;
    nd.flags &= kBreak;
    nd.a = (uint32_t)encoderLib(i);
    nd.b = 0;
    Error e;
    if (move && others > 1 && !checkProgram(p, e)) {
        abortEdit();
        return error(m.printf("E%d stays: where it was doesn't take its value as a number", i + 1));
    }
    encStep_ = move || !used ? i : -1;
    const bool fits = endEdit(n);
    encStep_ = -1;
    if (!fits) return error(m.printf("E%d doesn't fit here", i + 1));
    const EncoderUse u = encoderUse(p, n);
    if (move || !used) {
        if (out_) out_->encoderFreeze(i);
        encoderLearn(i, u, value);
        encoderMoved(i, ms);
        encCc_ &= ~(1u << i);
        encNew_ &= ~(1u << i);
        encSent_[i] = encWas_[i] = gEncoders[i];
    }
    if (plays) {
        evaluate();
        if (messageError_) return;
        if (out_) out_->requeue(1u << slot_, EditorOutput::Requeue::Now);
    }
    info(encoderInfo(i, u) + (plays ? "" : " (Play to hear it)"));
}

// Shift + push on the encoder's own name: its value as a number again
void Editor::encoderAway(int i, uint16_t n) {
    const EncoderUse u = encoderUse(*prog_, n);
    if (!beginEdit()) return;
    encoderToNumber(*prog_, n, num(encoderValue(i, u.scale)));
    Label m;
    if (endEdit(n)) info(m.printf("E%d off: %s is a number again", i + 1, u.owner[0] ? u.owner : "this"));
}

// Undo of an assignment: the encoder stands where it did; what plays keeps the
// number it has now, until Play.
void Editor::encoderUndo(const uint8_t* step) {
    const int i = step[0];
    if (out_) out_->encoderFreeze(i);
    for (int k = 0; k < kSlots; k++) {
        const uint16_t b = playing_[k];
        if (state_[k] == SlotState::Playing && b && (encodersIn(*prog_, prog_->at(b).first) >> i & 1)) state_[k] = SlotState::Edited;
    }
    memcpy(&gEncoders[i], step + 1, sizeof(EncoderState));
    encoderMoved(i, encMs_);
    encCc_ &= ~(1u << i), encNew_ &= ~(1u << i);
    encSent_[i] = encWas_[i] = gEncoders[i];
}

// A file was read: where its encoders stand, by its "-- encoders:" line, else
// by the values in the code.
void Editor::encodersLoaded() {
    Program& p = *prog_;
    memcpy(gEncoders, p.encoders, sizeof gEncoders);
    for (int k = 0; k < p.allBlockCount(); k++) {
        EncoderTyped t[16];
        const int n = encodersTyped(p, p.at(p.allBlockAt(k)).first, t, 16);
        for (int j = 0; j < n && j < 16; j++) {
            if (!t[j].typed) continue;
            const int i = encoderOf(p, t[j].node);
            if (!gEncoders[i].turned && !gEncoders[i].ownStart) encoderLearn(i, encoderUse(p, t[j].node), t[j].value);
        }
    }
    memcpy(p.encoders, gEncoders, sizeof gEncoders);
    memcpy(encSent_, gEncoders, sizeof encSent_);
    memcpy(encText_, gEncoders, sizeof encText_);
    encNew_ = encCc_ = encAgain_ = 0;
    encSave_ = false;
    encSeq_++;
}

// Typed code (free typing), now in the tree at root: a value that isn't what
// the text had sets its encoder. t: what encodersTyped gave for the same tree.
void Editor::encodersFromText(uint16_t root, const EncoderTyped* t, int n) {
    Program& p = *prog_;
    EncoderTyped at[16];
    encodersTyped(p, root, at, 16);
    for (int j = 0; j < n && j < 16; j++) {
        if (!t[j].typed) continue;
        const int i = encoderOf(p, at[j].node);
        const EncoderUse u = encoderUse(p, at[j].node);
        const EncoderState now = gEncoders[i];
        gEncoders[i] = encText_[i];
        char a[20], b[20];
        encoderNumber(num(encoderValue(i, u.scale)), a, sizeof a), encoderNumber(t[j].value, b, sizeof b);
        gEncoders[i] = now;
        if (!strcmp(a, b)) continue;
        encoderLearn(i, u, t[j].value);
        encText_[i] = gEncoders[i];
        encoderMoved(i, encMs_);
    }
}

// Every pass. A turn is heard with the notes made again from 40 ms on, at most
// 20 times a second; a MIDI block's control messages go out at once, at most
// 33 times a second. Notes that were due within those 40 ms carried the old
// value: the new one is sent once more after them.
void Editor::pollEncoders(uint32_t ms) {
    if (!out_) return;
    const uint32_t pace = (uint32_t)out_->encoderPace();
    if (encCc_ && ms - encCcMs_ >= (pace > 60 ? pace / 2 : 30)) {
        out_->encoderControls(encCc_, encSent_);
        memcpy(encWas_, encSent_, sizeof encWas_);
        memcpy(encSent_, gEncoders, sizeof encSent_);
        encAgain_ = encCc_;
        encCc_ = 0;
        encCcMs_ = ms;
    } else if (encAgain_ && !encCc_ && ms - encCcMs_ >= 60) {
        out_->encoderControls(encAgain_, encWas_);
        encAgain_ = 0;
    }
    if (encNew_ && ms - encNewMs_ >= pace) {
        out_->encodersTurned(encNew_);
        encNew_ = 0;
        encNewMs_ = ms;
    }
    if (encSave_ && ms - encMs_ >= 1000) {  // saved with the project
        encSave_ = false;
        changes_++;
    }
}

}  // namespace tc
TC_COLD_END
