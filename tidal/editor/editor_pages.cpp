// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Pages (1.1, docs/tidal_pages.md): a project's code in several .tidal files
// sharing the lets (lets.tidal). One page is in the editor at a time; the
// output keeps the files (EditorOutput::readFile / writeFile). Holding
// Pattern turns the soft keys into the page names.
#include <ctype.h>

#include "editor_impl.h"
#include "cold.h"

TC_COLD_BEGIN
namespace tc {

// the names of pages.txt: one per line, blanks skipped, at most kMaxPages
int parsePageNames(const char* t, int len, char (*names)[kPageNameLen + 1]) {
    int n = 0;
    for (int i = 0; i < len && n < kMaxPages;) {
        int e = i;
        while (e < len && t[e] != '\n') e++;
        int a = i, b = e;
        while (a < b && (t[a] == ' ' || t[a] == '\t')) a++;
        while (b > a && (t[b - 1] == ' ' || t[b - 1] == '\t' || t[b - 1] == '\r')) b--;
        if (b > a) {
            int k = 0;
            for (int c = a; c < b && k < kPageNameLen; c++)
                if ((unsigned char)t[c] >= ' ') names[n][k++] = t[c];
            names[n][k] = 0;
            n++;
        }
        i = e + 1;
    }
    return n;
}

namespace {
void pageDefaultName(char* out, int n) { snprintf(out, kPageNameLen + 1, "page%d", n); }

}  // namespace

void Editor::resetPages() {
    pages_ = 1;
    page_ = pageScroll_ = 0;
    memset(pageBank_, 0, sizeof pageBank_);
    instrHeld_ = false;
    showBank(0);
    memset(pageNames_, 0, sizeof pageNames_);
    pageDefaultName(pageNames_[0], 1);
    for (int s = 0; s < kSlots; s++) playPage_[s] = -1;
    perfReset();
}

bool Editor::pagePlaying(int i) const {
    for (int s = 0; s < kSlots; s++)
        if (i == page_ ? playing_[s] != 0 : playPage_[s] == i) return true;
    return false;
}

// The lets, then page `page`'s code, into the program (cleared first: the
// string table starts again too).
bool Editor::readProgram(int page, Label& err) {
    prog_->clear();
    const char* text = nullptr;
    int len = 0;
    Label m;
    Error e;
    int line, col;
    if (out_->readFile(kLetsFile, text, len, m)) {
        if (!parseFile(*prog_, text, len, e)) {
            errorLineCol(text, e.pos, line, col);
            err.printf("lets.tidal %d:%d: %s", line, col, e.msg);
            return false;
        }
    } else if (!m.empty()) {
        err = m;
        return false;
    }
    if (out_->readFile(page, text, len, m)) {
        if (!parseFile(*prog_, text, len, e, true)) {
            errorLineCol(text, e.pos, line, col);
            err.printf("%s %d:%d: %s", pageName(page), line, col, e.msg);
            return false;
        }
    } else if (!m.empty()) {
        err = m;
        return false;
    }
    Error ce;
    if (!checkProgram(*prog_, ce)) {
        err.printf("%s: type error: %s", pageName(page), ce.msg);
        return false;
    }
    return true;
}

bool Editor::loadProject(Label& err) {
    if (!out_ || !out_->pageFiles()) return err = "no project files", false;
    abortEdit();
    for (auto& mc : menuCache_) mc.key = mc.used = 0, mc.count = 0;  // controls may differ (device parameters)
    resetPages();
    const char* text = nullptr;
    int len = 0;
    Label m;
    if (out_->readFile(kPageListFile, text, len, m)) {
        const int n = parsePageNames(text, len, pageNames_);
        if (n > 0) pages_ = n;
    }
    readBanks();
    showBank(pageBank_[0]);
    const bool ok = readProgram(0, err);
    if (!ok) prog_->clear();
    afterLoad();
    if (ok && pages_ > 1) {
        Label i;
        i.printf("loaded: %d pages (hold Pattern to see them)", pages_);
        info(i);
    } else if (ok) {
        info("loaded");
    }
    return ok;
}

bool Editor::writePages(Label& msg) {
    if (!out_ || !out_->pageFiles()) return true;  // one page, saved as the file
    if (!out_->writeFile(page_, prog_, nullptr, 0, msg) || !out_->writeFile(kLetsFile, prog_, nullptr, 0, msg))
        return false;
    char list[kMaxPages * (kPageNameLen + 1) + 1];
    int n = 0;
    for (int i = 0; i < pages_; i++) n += snprintf(list + n, sizeof list - n, "%s\n", pageNames_[i]);
    return out_->writeFile(kPageListFile, nullptr, list, n, msg) && writeBanks(msg);
}

void Editor::gotoPage(int i) {
    if (i < 0 || i >= pages_ || menuOpen_ || kbdOpen_ || !textLeave()) return;
    if (i == page_) return info(Text("page ") + pageNames_[i]);
    if (!out_ || !out_->pageFiles()) return error("pages need the project's files");
    abortEdit();
    dropEmptyBlocks();
    if (letsPage()) {
        prog_->setLetView(false);
        slot_ = codeSlot_;
    }
    cps_ = false;
    Label msg;
    if (!writePages(msg)) return error(msg);
    // what plays from this page, by its place among the page's blocks
    for (int s = 0; s < kSlots; s++) {
        if (!playing_[s]) continue;
        const int idx = prog_->blockIndex(playing_[s]);
        if (idx >= 0) {
            playPage_[s] = (int8_t)page_;
            playIdx_[s] = (uint8_t)idx;
        }
        playing_[s] = 0;
    }
    const int from = page_, slot = slot_;
    Label err;
    if (!readProgram(i, err)) {
        Label again;
        if (!readProgram(from, again)) prog_->clear();
        i = from;
    }
    page_ = i;
    instrHeld_ = false;
    showBank(pageBank_[i]);
    afterLoad();
    // the blocks of this page that play: theirs again (and their highlights)
    for (int s = 0; s < kSlots; s++) {
        if (playPage_[s] < 0) continue;
        state_[s] = SlotState::Playing;  // here or on another page: the slot plays
        if (playPage_[s] != page_) continue;
        const uint16_t b = playIdx_[s] < prog_->blockCount() ? prog_->blockAt(playIdx_[s]) : 0;
        if (!b || prog_->blockSlot(b) != s) continue;
        prog_->block[s] = b;
        playing_[s] = b;
        playPage_[s] = -1;
        if (out_) out_->relink(*prog_, s);
    }
    if (prog_->block[slot]) enterSlot(slot);
    else slot_ = slot, cursor_ = 0, emptyPos_ = -1;
    // the page's key in view (more than 8: Screen 2-7 show six of them)
    if (page_ < pageScroll_) pageScroll_ = page_;
    if (page_ >= pageScroll_ + 6) pageScroll_ = page_ - 5;
    if (!err.empty()) return error(err);
    Label m;
    info(m.printf("page %s (%d of %d)", pageNames_[page_], page_ + 1, pages_));
}

int Editor::pageKey(int k) const {
    const int total = pages_ + (pages_ < kMaxPages ? 1 : 0);  // the pages and "+ page"
    if (total <= 8) {
        if (k < pages_) return k;
        return k == pages_ && pages_ < kMaxPages ? kPageKeyNew : kPageKeyNone;
    }
    if (k == 0) return kPageKeyPrev;
    if (k == 7) return kPageKeyNext;
    const int e = pageScroll_ + k - 1;
    if (e >= total) return kPageKeyNone;
    return e < pages_ ? e : kPageKeyNew;
}

void Editor::pressPageKey(int key) {
    playUsed_ = true;  // releasing Pattern then does nothing
    const int total = pages_ + (pages_ < kMaxPages ? 1 : 0);
    if (key >= 0) return gotoPage(key);
    if (key == kPageKeyNew) return newPage();
    if (key == kPageKeyPrev || key == kPageKeyNext) {
        pageScroll_ += key == kPageKeyNext ? 6 : -6;
        if (pageScroll_ > total - 6) pageScroll_ = total - 6;
        if (pageScroll_ < 0) pageScroll_ = 0;
        Label m;
        return info(m.printf("pages %d-%d of %d", pageScroll_ + 1, std::min(pageScroll_ + 6, pages_), pages_));
    }
}

void Editor::newPage() {
    playUsed_ = true;
    if (pages_ >= kMaxPages) return error("pages full (" + tnum(kMaxPages) + ")");
    if (!out_ || !out_->pageFiles()) return error("pages need the project's files");
    char name[kPageNameLen + 1];
    for (int n = pages_ + 1;; n++) {  // the first free pageN
        pageDefaultName(name, n);
        bool used = false;
        for (int i = 0; i < pages_ && !used; i++) used = !strcmp(pageNames_[i], name);
        if (!used) break;
    }
    Label m;
    if (!out_->writeFile(pages_, nullptr, "", 0, m)) return error(m);  // empty (not a file left from before)
    memcpy(pageNames_[pages_], name, sizeof name);
    pageBank_[pages_] = (int8_t)bank_;
    pages_++;
    gotoPage(pages_ - 1);
    if (page_ == pages_ - 1) info(Text("new page ") + name + " (Pattern + Shift+Config renames it)");
}

// Pattern + Shift+Delete: the page goes if it has no code (later pages move up)
void Editor::deletePage() {
    playUsed_ = true;
    if (pages_ <= 1) return error("the only page");
    if (!out_ || !out_->pageFiles()) return error("pages need the project's files");
    abortEdit();
    for (int i = 0; i < prog_->allBlockCount(); i++) {
        const uint16_t b = prog_->allBlockAt(i);
        if (!prog_->isLet(b) && prog_->at(b).first) return error("delete the page's blocks first");
    }
    Label m;
    if (!out_->writeFile(kLetsFile, prog_, nullptr, 0, m)) return error(m);  // the lets stay
    for (int j = page_ + 1; j < pages_; j++) {  // page j's file becomes page j - 1's
        const char* text = nullptr;
        int len = 0;
        if (!out_->readFile(j, text, len, m) && !m.empty()) return error(m);
        if (!out_->writeFile(j - 1, nullptr, text ? text : "", text ? len : 0, m)) return error(m);
    }
    out_->writeFile(pages_ - 1, nullptr, "", 0, m);
    const Text gone = pageNames_[page_];
    for (int j = page_; j + 1 < pages_; j++) {
        memcpy(pageNames_[j], pageNames_[j + 1], sizeof pageNames_[j]);
        pageBank_[j] = pageBank_[j + 1];
    }
    pages_--;
    memset(pageNames_[pages_], 0, sizeof pageNames_[pages_]);
    for (int s = 0; s < kSlots; s++)
        if (playPage_[s] > page_) playPage_[s]--;
    const int to = page_ < pages_ ? page_ : pages_ - 1;
    Label err;
    if (!readProgram(to, err)) prog_->clear();
    page_ = to;
    showBank(pageBank_[to]);
    afterLoad();
    for (int s = 0; s < kSlots; s++) {
        if (playPage_[s] < 0) continue;
        state_[s] = SlotState::Playing;
        if (playPage_[s] != page_) continue;
        const uint16_t b = playIdx_[s] < prog_->blockCount() ? prog_->blockAt(playIdx_[s]) : 0;
        if (!b || prog_->blockSlot(b) != s) continue;
        prog_->block[s] = b;
        playing_[s] = b;
        playPage_[s] = -1;
        out_->relink(*prog_, s);
    }
    if (!writePages(m)) return error(m);
    if (pageScroll_ > 0 && pageScroll_ > pages_ - 5) pageScroll_ = std::max(0, pages_ - 5);
    if (!err.empty()) return error(err);
    info("page " + gone + " deleted");
}

// `from` -> `to` as a whole name in code (not in "..." or -- comments);
// the new length, -1 if it doesn't fit
static int renameIdent(const char* in, int len, const char* from, const char* to, char* out, int cap) {
    const int fl = (int)strlen(from), tl = (int)strlen(to);
    auto identChar = [](char c) { return isalnum((unsigned char)c) || c == '_' || c == '\''; };
    int n = 0;
    bool str = false, comment = false;
    for (int i = 0; i < len;) {
        const char c = in[i];
        if (comment) {
            comment = c != '\n';
        } else if (str) {
            str = c != '"';
        } else if (c == '"') {
            str = true;
        } else if (c == '-' && i + 1 < len && in[i + 1] == '-') {
            comment = true;
        } else if ((isalpha((unsigned char)c) || c == '_') && (i == 0 || (!identChar(in[i - 1]) && in[i - 1] != '.'))) {
            int e = i;
            while (e < len && identChar(in[e])) e++;
            const bool hit = e - i == fl && !memcmp(in + i, from, fl);
            const char* w = hit ? to : in + i;
            const int wl = hit ? tl : e - i;
            if (n + wl > cap) return -1;
            memcpy(out + n, w, wl);
            n += wl;
            i = e;
            continue;
        }
        if (n + 1 > cap) return -1;
        out[n++] = c;
        i++;
    }
    return n;
}

void Editor::renameInPages(const char* from, const char* to) {
    if (!out_ || !out_->pageFiles() || pages_ < 2) return;
    int cap = 0;
    char* buf = out_->scratch(cap);
    if (!buf) return;
    for (int i = 0; i < pages_; i++) {
        if (i == page_) continue;
        const char* text = nullptr;
        int len = 0;
        Label m;
        if (!out_->readFile(i, text, len, m)) continue;
        const int n = renameIdent(text, len, from, to, buf, cap);
        if (n >= 0 && (n != len || memcmp(buf, text, len))) out_->writeFile(i, nullptr, buf, n, m);
    }
}

void Editor::openPageKeyboard() {
    playUsed_ = true;
    kbdOpen_ = true;
    kbdPage_ = true;
    kbdRename_ = false;
    kbdBlock_ = page_;
    kbdText_ = pageNames_[page_];
    kbdPos_ = (int)kbdText_.size();
    kbdSel_ = 0;
    kbdCaps_ = false;
    kbdMax_ = kPageNameLen;
    menuOpen_ = false;
    kbdTitle_ = "rename page " + Text(pageNames_[page_]);
    info("keyboard: pads type, arrows + Screen 1 type the lit key, jog moves the cursor, Screen 8 OK, Screen 7 Cancel");
}

void Editor::renamePageTo(const Text& text) {
    kbdPage_ = false;
    Text t = text;
    while (!t.empty() && t.back() == ' ') t.pop_back();
    while (!t.empty() && t[0] == ' ') t = t.substr(1);
    if (t.empty()) return error("a page needs a name");
    if (t == pageNames_[page_]) return info("name unchanged");
    for (int i = 0; i < pages_; i++)
        if (i != page_ && t == pageNames_[i]) return error("a page of that name already exists");
    const Text old = pageNames_[page_];
    snprintf(pageNames_[page_], sizeof pageNames_[page_], "%s", t.c_str());
    Label m;
    if (!writePages(m)) return error(m);
    info("page " + old + " renamed to " + t);
}

}  // namespace tc
TC_COLD_END
