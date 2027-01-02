// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Instrument banks in the editor (tidal/editor/editor_banks.cpp): the page's
// bank, Instrument held, the names every page uses, yellow and red names.
#include <stdio.h>
#include <string.h>

#include <map>
#include <set>
#include <string>

#include "controls.h"
#include "editor.h"
#include "layout.h"
#include "mini.h"
#include "typing.h"

using namespace tc;

#define EXPECT(cond, ...)                          \
    do {                                           \
        if (cond) {                                \
            pass++;                                \
        } else {                                   \
            fail++;                                \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                   \
            printf("\n");                          \
        }                                          \
    } while (0)

namespace {

Program gSpare;

struct BankOutput : EditorOutput {
    std::map<int, std::string> files;
    std::map<std::string, Sound> sounds;  // others are Ready
    std::string found;
    bool evaluate(const Program&, int, Label&) override { return true; }
    void silence(int) override {}
    void hush() override {}
    void mute(int, bool) override {}
    void unmuteAll() override {}
    void setCps(const Program&) override {}
    bool save(const Program&, Label&) override { return true; }
    bool pageFiles() const override { return true; }
    bool readFile(int id, const char*& t, int& len, Label& msg) override {
        msg = "";
        if (!files.count(id)) return false;
        t = files[id].c_str(), len = (int)files[id].size();
        return true;
    }
    bool writeFile(int id, const Program* p, const char* t, int len, Label&) override {
        static char buf[16384];
        if (p) {
            Renderer r(buf, sizeof buf);
            buf[0] = 0;
            len = r.file(*p, id == kLetsFile ? Renderer::FilePart::Lets : Renderer::FilePart::Code);
            t = buf;
        }
        files[id] = std::string(t, len);
        return true;
    }
    Sound sound(const char* n) override { return sounds.count(n) ? sounds[n] : Sound::Ready; }
    bool canFindSounds() const override { return true; }
    void findSound(const char* n) override { found = n; }
    Program* spareProgram() override { return &gSpare; }
};

Program gProg;
Checkpoint gCp;
uint8_t gUndo[64 * 1024];

void tapCtl(Editor& e, Control c, bool shift = false) {
    press(e, c, shift);
    release(e, c);
}
std::string page(Editor& e) {
    static char buf[16384];
    e.fileText(buf, sizeof buf);
    return buf;
}
bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

// the style of the first cell of `word` in block line `line`, and the line's dim
const CodeLine* lineWith(const Editor& e, const char* word, CodeStyle& st) {
    static CodeScreen scr;
    static LayoutScratch s;
    layoutCode(e, 0, CodeGeometry{100, 16, 8, 400}, scr, s);
    for (int i = 0; i < scr.n; i++) {
        std::string t;
        for (int k = 0; k < scr.line[i].n; k++) t += scr.line[i].cell[k].ch;
        const size_t at = t.find(word);
        if (at == std::string::npos) continue;
        st = scr.line[i].cell[at].style;
        return &scr.line[i];
    }
    return nullptr;
}
}  // namespace

void testEditorBanks(int& pass, int& fail) {
    static Editor e(gProg, gCp, gUndo, sizeof gUndo);
    BankOutput out;
    e.setOutput(&out);
    for (int i = 0; i < kBankSounds; i++) e.setInstrument(i, "");
    e.setInstrument(0, "kick");
    e.setInstrument(1, "snare");
    e.setInstrument(soundId(1, 0), "kick2");
    e.setInstrument(soundId(1, 5), "break1");
    e.setInstrument(soundId(7, 47), "last");
    EXPECT(e.bankUsed(0) == 2 && e.bankUsed(1) == 2 && e.bankUsed(7) == 1 && e.bankUsed(3) == 0, "slots used");
    EXPECT(e.findSound("break1") == soundId(1, 5) && e.findSound("last") == 383 && e.findSound("no") == -1 && e.findSound("") == -1, "find");

    out.files[kLetsFile] = "let beat = \"kick snare\"\n\nlet deep = s \"last\"\n";
    out.files[kPageListFile] = "one\ntwo\nthree\n";
    out.files[kPageBanksFile] = "AB\n";  // page 3: none, so A
    out.files[0] = "d1 $ s \"kick(3,8) snare\"\n";
    out.files[1] = "d1 $ s beat\n\nd2 $ n \"0\" # s \"break1\"\n\nm1 $ s \"kick\"\n";
    out.files[2] = "d1 $ s \"Kick break1:2\"\n";
    Label err;
    EXPECT(e.loadProject(err), "load: %s", err.c_str());
    EXPECT(e.bank() == 0, "page 1 has bank A");

    // Instrument held: the banks on the screen keys, acting on release
    press(e, Control::Instr, false);
    EXPECT(e.instrHeld() && !e.menuOpen(), "nothing yet");
    EXPECT(controlCommand(e, Control::Screen0, false).label == "[Bank A] 2", "%s", controlCommand(e, Control::Screen0, false).label.c_str());
    EXPECT(controlCommand(e, Control::Screen1, false).label == "Bank B 2", "bank B");
    EXPECT(controlCommand(e, Control::Screen3, false).label == "Bank D", "empty bank");
    EXPECT(controlCommand(e, padCtl(0), false).label == "kick", "pad names");
    tapCtl(e, Control::Screen1);
    EXPECT(e.bank() == 1 && controlCommand(e, padCtl(5), false).label == "break1", "bank B's names");
    release(e, Control::Instr);
    EXPECT(!e.instrHeld() && !e.menuOpen() && e.bank() == 1, "the page uses bank B");
    // a pad while held: its sound goes in, the page keeps its bank
    const std::string start = page(e);
    press(e, Control::Instr, false);
    tapCtl(e, Control::Screen7);
    tapCtl(e, padCtl(47));
    release(e, Control::Instr);
    EXPECT(e.bank() == 1 && page(e) != start, "borrowed: %s", page(e).c_str());
    e.act(Action::Undo);
    EXPECT(page(e) == start, "undone: %s", page(e).c_str());
    // empty slot: nothing changes
    const std::string before = page(e);
    press(e, Control::Instr, false);
    tapCtl(e, padCtl(30));
    EXPECT(e.messageIsError(), "empty slot said");
    release(e, Control::Instr);
    EXPECT(page(e) == before, "unchanged");
    // looked at for long: no menu
    e.cursorToSoundPattern(0);
    press(e, Control::Instr, false);
    e.instrLooked();
    release(e, Control::Instr);
    EXPECT(!e.menuOpen(), "no menu after a long look");
    // the screen left while it is held: as if never pressed
    press(e, Control::Instr, false);
    tapCtl(e, Control::Screen3);
    e.instrCancel();
    release(e, Control::Instr);
    EXPECT(e.bank() == 1 && !e.menuOpen(), "cancelled");
    // the wheel on a sound: on through every bank, whatever the page's is
    e.cursorToSoundPattern(0);
    const char* order[] = {"snare", "kick2", "break1", "last", "kick"};
    for (const char* w : order) {
        e.jog(1, false);
        EXPECT(e.cursorSound() && !strcmp(e.cursorSound(), w), "wheel: %s, not %s", e.cursorSound(), w);
        EXPECT(has(e.message().c_str(), "bank") == (bankOf(e.findSound(w)) != e.bank()), "%s", e.message().c_str());
    }
    e.jog(-1, false);
    EXPECT(!strcmp(e.cursorSound(), "last") && e.bank() == 1, "wheel back round: %s", e.cursorSound());
    e.act(Action::Undo);
    for (int i = 0; i < 8 && page(e) != before; i++) e.act(Action::Undo);
    EXPECT(page(e) == before, "undone: %s", page(e).c_str());
    // round all 384 of a full project
    char nm[16];
    for (int i = 0; i < kBankSounds; i++)
        if (!e.bankSound(i)[0]) snprintf(nm, sizeof nm, "sound%dlong", i), e.setInstrument(i, nm);
    e.cursorToSoundPattern(0);
    const std::string whole = page(e);
    for (int i = 0; i < 2 * kBankSounds; i++) {
        e.jog(1, false);
        if (e.messageIsError()) break;
        if (i == kBankSounds / 2) EXPECT(e.cursorSound() && !strncmp(e.cursorSound(), "sound", 5), "half way");
    }
    EXPECT(e.prog().stringCount() < 256, "words");
    EXPECT(page(e) == whole && !e.messageIsError(), "round all: %s, %s", page(e).c_str(), e.message().c_str());
    for (int i = 0; i < kBankSounds; i++)
        if (!strncmp(e.bankSound(i), "sound", 5)) e.setInstrument(i, "");
    // a short press on a sound: the menu, from the page's bank
    e.cursorToSoundPattern(0);
    EXPECT(e.cursorOnSample() && has(e.cursorInfo().c_str(), "kick: bank A, slot 1"), "%s", e.cursorInfo().c_str());
    tapCtl(e, Control::Instr);
    bool b1 = false, kick = false;
    for (const MenuItem& m : e.menu()) b1 = b1 || m.label == "break1", kick = kick || m.label == "kick";
    EXPECT(e.menuOpen() && b1 && !kick, "the page's bank in the menu");
    e.act(Action::Cancel);

    // the pages keep their banks
    e.gotoPage(1);
    EXPECT(e.bank() == 1, "page 2: B");
    e.setPageBank(2);
    e.gotoPage(2);
    EXPECT(e.bank() == 0, "page 3: A");
    EXPECT(out.files[kPageBanksFile] == "BCA\n", "saved: %s", out.files[kPageBanksFile].c_str());
    TypedKey k;  // Ctrl + numpad *
    k.cc = kTypingCcNav, k.value = kNavPadStar, k.mods = kModCtrl;
    EXPECT(runTyped(e, typedAction(e, k)) && e.bank() == 1, "Ctrl+*");
    k.value = kNavPadSlash;
    runTyped(e, typedAction(e, k));
    EXPECT(runTyped(e, typedAction(e, k)) && e.bank() == 7, "Ctrl+/ goes round");
    e.setPageBank(0);
    e.gotoPage(0);

    // the names every page uses (m1's kick is a MIDI device)
    std::multiset<std::string> names;
    EXPECT(e.pageSounds([](void* c, int p, const char* n) {
        static_cast<std::multiset<std::string>*>(c)->insert(std::to_string(p) + ":" + n);
    }, &names), "all pages read");
    EXPECT(names.count("0:kick") == 1 && names.count("0:snare") == 1 && names.count("1:kick") == 1 && names.count("1:break1") == 1 &&
               names.count("2:Kick") == 1 && names.count("2:break1") == 1 && names.count("-1:last") == 1,
           "%d names", (int)names.size());

    // a new name goes into every page and the lets
    EXPECT(e.renameSound("kick", "boom"), "renamed");
    EXPECT(has(page(e), "\"boom(3,8) snare\""), "page 1: %s", page(e).c_str());
    EXPECT(has(out.files[2], "\"boom break1:2\""), "page 3: %s", out.files[2].c_str());
    EXPECT(has(out.files[kLetsFile], "\"boom snare\""), "lets: %s", out.files[kLetsFile].c_str());
    EXPECT(has(out.files[1], "m1 $ s \"kick\""), "a MIDI block keeps its device: %s", out.files[1].c_str());
    e.gotoPage(1);
    EXPECT(e.page() == 1 && has(page(e), "boom snare"), "page 2 loads");
    e.gotoPage(0);

    // yellow and red
    CodeStyle st = CodeStyle::Text;
    out.sounds["boom"] = EditorOutput::Sound::Loading;
    const CodeLine* l = lineWith(e, "boom", st);
    EXPECT(l && !l->dim && st == CodeStyle::SlotEdit, "yellow while it loads");
    out.sounds["snare"] = EditorOutput::Sound::Missing;
    l = lineWith(e, "snare", st);
    EXPECT(l && !l->dim && st == CodeStyle::SlotErr, "the missing name is red all the same");
    out.sounds.erase("boom");
    l = lineWith(e, "boom", st);
    EXPECT(l && !l->dim && st == CodeStyle::Word, "loaded");
    // Find snare... on the missing name
    e.gotoSlot(0);
    e.setCursorMode(true);
    e.cursorToSoundPattern(0);
    for (int i = 0; i < 12 && !has(e.cursorInfo().c_str(), "snare"); i++) e.act(Action::Right);
    EXPECT(has(e.cursorInfo().c_str(), "snare: not in the project"), "%s", e.cursorInfo().c_str());
    tapCtl(e, Control::Instr);
    int find = -1;
    for (int i = 0; i < e.menu().size(); i++)
        if (e.menu()[i].label == "Find snare...") find = i;
    EXPECT(find >= 0, "offered");
    const std::string code = page(e);
    if (find >= 0) e.selectMenu(find), e.act(Action::Confirm);
    EXPECT(out.found == "snare" && !e.menuOpen() && page(e) == code, "asked for %s", out.found.c_str());

    // the Mini: Instrument held shows the banks on the screen keys
    MiniInput m;
    m.setNoteEntry(true);
    press(e, Control::Instr, false);
    EXPECT(m.screenControl(e, 2, false) == Control::Screen2, "Mini");
    tapCtl(e, Control::Screen2);
    release(e, Control::Instr);
    EXPECT(e.bank() == 2, "bank C");
    e.setOutput(nullptr);
}
