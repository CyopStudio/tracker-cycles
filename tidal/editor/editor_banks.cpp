// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Instrument banks in the editor (1.2, docs/tidal_instruments.md): each page
// has a bank (A to H) that its pads, menus and templates use. Holding
// Instrument turns Screen 1-8 into the banks and the pads into the shown
// bank's slots. Also the sounds every page names, and renaming one there.
#include "editor_impl.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {

void Editor::setInstrument(int id, const char* name) {
    if (id < 0 || id >= kBankSounds) return;
    snprintf(banks_[bankOf(id)][bankSlot(id)], sizeof banks_[0][0], "%s", name ? name : "");
}

int Editor::bankUsed(int b) const {
    int n = 0;
    for (int i = 0; b >= 0 && b < kBanks && i < kBankSlots; i++) n += banks_[b][i][0] != 0;
    return n;
}

int Editor::findSound(const char* name) const {
    for (int k = 0; k <= kBanks; k++) {  // the bank shown, then A to H
        const int b = k ? k - 1 : bank_;
        for (int i = 0; i < kBankSlots; i++)
            if (banks_[b][i][0] == name[0] && name[0] && !strcmp(banks_[b][i], name)) return soundId(b, i);
    }
    return -1;
}

void Editor::showBank(int b) {
    if (b < 0 || b >= kBanks) return;
    bank_ = b;
    samples_ = banks_[b];
}

void Editor::setPageBank(int b) {
    if (b < 0 || b >= kBanks) return;
    showBank(b);
    if (pageBank_[page_] == b) return;
    pageBank_[page_] = (int8_t)b;
    changes_++;  // saved with the page
}

void Editor::bankMessage() {
    Label m;
    info(m.printf("bank %c: %d of %d slots used", bankLetter(bank_), bankUsed(bank_), kBankSlots));
}

void Editor::stepBank(int d) {
    setPageBank((bank_ + d + kBanks) % kBanks);
    bankMessage();
}

void Editor::instrDown() {
    instrHeld_ = true;
    instrUsed_ = instrPad_ = false;
}

void Editor::instrUp() {
    if (!instrHeld_) return;
    instrHeld_ = false;
    if (instrPad_) showBank(pageBank_[page_]);  // it borrowed a sound: the page keeps its bank
    else if (instrUsed_) setPageBank(bank_);
    else act(cursorOnSample() ? Action::MenuSamples : Action::JumpSamples);  // a short press
}

void Editor::instrCancel() {
    if (instrHeld_) showBank(pageBank_[page_]);
    instrHeld_ = false;
}

void Editor::pressBankKey(int b) {
    instrUsed_ = true;
    showBank(b);
    bankMessage();
}

// A pad pressed while Instrument is held: that sound, from anywhere in the block.
void Editor::borrowInstrument(int slot) {
    instrUsed_ = true;
    if (slot < 0 || slot >= kInstrumentSlots) return;
    const char* name = midiSlot() ? midiNames_[slot] : samples_[slot];
    if (!name[0]) return enterInstrument(slot);  // says that it's empty
    instrPad_ = true;
    if (!padInstruments()) act(Action::JumpSamples);
    if (padInstruments()) enterInstrument(slot);
}

// ---- pages.txt's neighbour banks.txt: a letter per page --------------------
bool Editor::writeBanks(Label& msg) {
    char t[kMaxPages + 1];
    for (int i = 0; i < pages_; i++) t[i] = bankLetter(pageBank_[i]);
    t[pages_] = '\n';
    return out_->writeFile(kPageBanksFile, nullptr, t, pages_ + 1, msg);
}

void Editor::readBanks() {
    const char* t = nullptr;
    int len = 0;
    Label m;
    memset(pageBank_, 0, sizeof pageBank_);
    if (out_->readFile(kPageBanksFile, t, len, m))
        for (int i = 0; i < len && i < pages_ && t[i] >= 'A' && t[i] < 'A' + kBanks; i++) pageBank_[i] = (int8_t)(t[i] - 'A');
}

// ---- the sounds the pages name ---------------------------------------------
namespace {
struct SoundVisit {
    Program* p;
    int page;
    PageSoundFn fn;
    void* ctx;
    // renaming
    const char* from;
    int to;
    int changed;
    uint16_t lets[8];  // lets it was renamed in, by the pages' blocks
    int nlets;
};

bool sameSound(const char* a, const char* b) {  // as the player matches names: any case
    auto low = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; };
    while (*a && low(*a) == low(*b)) a++, b++;
    return !*a && !*b;
}

void visitSound(void* ctx, const Program& p, uint16_t node) {
    SoundVisit& v = *static_cast<SoundVisit*>(ctx);
    const char* w = p.str((int)p.at(node).a);
    if (v.fn) return v.fn(v.ctx, v.page, w);
    if (!sameSound(w, v.from)) return;
    v.p->at(node).a = (uint32_t)v.to;
    v.changed++;
    uint16_t b = node;
    while (p.parentOf(b)) b = p.parentOf(b);
    if (!p.isLet(b)) return;
    for (int i = 0; i < v.nlets; i++)
        if (v.lets[i] == b) return;
    if (v.nlets < 8) v.lets[v.nlets++] = b;
}

// The sample blocks of p (`lets`: only its lets)
void visitProgram(SoundVisit& v, bool lets) {
    const Program& p = *v.p;
    for (int i = 0; i < p.allBlockCount(); i++) {
        const uint16_t b = p.allBlockAt(i);
        if (p.isLet(b) != lets || (!lets && p.blockSlot(b) >= kSampleSlots)) continue;
        forEachSound(p, b, visitSound, &v);
    }
}

void renameWords(Program& p, uint16_t n, const char* from, int to) {
    for (; n; n = p.at(n).next) {
        if (p.at(n).kind == Kind::MWord && sameSound(p.str((int)p.at(n).a), from)) p.at(n).a = (uint32_t)to;
        renameWords(p, p.at(n).first, from, to);
    }
}
}  // namespace

// Page i's code with the lets, as in its files
bool Editor::readSpare(Program& p, int i) {
    p.clear();
    Error e;
    for (int id : {kLetsFile, i}) {
        const char* t = nullptr;
        int len = 0;
        Label m;
        if (!out_->readFile(id, t, len, m)) {
            if (m.empty()) continue;  // no such file: nothing in it
            return false;
        }
        if (!parseFile(p, t, len, e, id == i)) return false;
    }
    return true;
}

bool Editor::pageSounds(PageSoundFn fn, void* ctx) {
    SoundVisit v{};
    v.p = prog_;
    v.page = page_;
    v.fn = fn;
    v.ctx = ctx;
    visitProgram(v, false);
    v.page = kLetsFile;
    visitProgram(v, true);
    if (pages_ < 2) return true;
    Program* sp = out_ && out_->pageFiles() ? out_->spareProgram() : nullptr;
    if (!sp) return false;
    bool all = true;
    v.p = sp;
    for (int i = 0; i < pages_; i++) {
        if (i == page_) continue;
        v.page = i;
        if (readSpare(*sp, i)) visitProgram(v, false);
        else all = false;
        out_->betweenPages();
    }
    return all;
}

bool Editor::renameSound(const char* from, const char* to) {
    abortEdit();
    menuOpen_ = false;
    const bool others = pages_ > 1 && out_ && out_->pageFiles();
    Program* sp = others ? out_->spareProgram() : nullptr;
    SoundVisit v{};
    v.p = prog_;
    v.from = from;
    v.to = prog_->intern(to, (int)strlen(to));
    if (v.to < 0) return false;
    visitProgram(v, false);
    visitProgram(v, true);
    int changed = v.changed;
    bool all = !others || sp;
    Label m;
    const int cur = v.to;
    for (int i = 0; sp && i < pages_; i++) {
        if (i == page_) continue;
        if (!readSpare(*sp, i) || (v.to = sp->intern(to, (int)strlen(to))) < 0) {
            all = false;
            continue;
        }
        v.p = sp;
        v.changed = v.nlets = 0;
        visitProgram(v, false);
        // a let that only this page uses as sounds (`s x`): ours is the one that is kept
        for (int k = 0; k < v.nlets; k++) {
            const char* name = sp->letName(v.lets[k]);
            const int id = prog_->findString(name, (int)strlen(name));
            const uint16_t let = id >= 0 ? prog_->letByName(id) : 0;
            if (let) renameWords(*prog_, prog_->at(let).first, from, cur);
        }
        if (v.changed && !out_->writeFile(i, sp, nullptr, 0, m)) all = false;
        changed += v.changed;
        out_->betweenPages();
    }
    if (!changed) return all;
    changes_++;
    if (others && !writePages(m)) all = false;
    return all;
}

}  // namespace tc
TC_COLD_END
