// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See tidal_editor.h.
#include "tidal_editor.h"
#ifndef PLATFORM_IMX
#include "tidal_box.h"
tc::BoxLink tidalBox;  // filled by the audio interrupt
#endif

#ifdef TIDAL_EDITOR
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <new>

#include "Platform.h"
#include "cr_section_macros.h"
#include "fileManager.h"
#include "core/interfaceDefs.h"
#include "mtAudioEngine.h"
#include "mtStructs.h"
#include "tidal_banks.h"
#include "tidal_config.h"
#include "tidal_midi.h"
#include "tidal_player.h"
#include "../../tidal/core/engine.h"
#include "../../tidal/core/mapping.h"
#include "../../tidal/core/library.h"
#include "../../tidal/core/midi_ident.h"
#include "../../tidal/core/sample_pool.h"
#include "../../tidal/core/split.h"
#include "../../tidal/core/scheduler.h"
#include "../../tidal/editor/editor.h"
#include "../../tidal/editor/layout.h"
#include "../../tidal/editor/usb_mirror.h"
#include "../../tidal/editor/templates.h"
#include "../../tidal/editor/typing.h"

namespace {
#ifdef PLATFORM_IMX
// how far the boot got, kept with a hard fault (platforms/imx/source/tc_fault.h)
extern "C" volatile uint8_t tcBootStage;
inline void tcBootStageSet(uint8_t st) { tcBootStage = st; }
bool gStagePass = false;  // stage 4 on the pass after the load
#endif

// SDRAM isn't up for static constructors: raw storage, built in update()
__NOINIT(EXTERNAL_RAM) unsigned char progRaw[sizeof(tc::Program)] __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) unsigned char cpRaw[sizeof(tc::Checkpoint)] __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) unsigned char edRaw[sizeof(tc::Editor)] __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) unsigned char scrRaw[sizeof(tc::CodeScreen)] __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) unsigned char scratchRaw[sizeof(tc::LayoutScratch)] __attribute__((aligned(8)));
__NOINIT(EXTERNAL_RAM) uint8_t undoArena[128 * 1024];
__NOINIT(EXTERNAL_RAM) char saveText[16384];
// highlighting: live program node -> the editor's node (set at evaluate:
// a block and its live copy list their steps in the same order)
__NOINIT(EXTERNAL_RAM) uint16_t gLiveToEd[tc::kMaxNodes];
constexpr int kMaxSteps = 640;  // steps and every, sometimes ...
__NOINIT(EXTERNAL_RAM) uint16_t gLiveSteps[kMaxSteps];
__NOINIT(EXTERNAL_RAM) uint16_t gEdSteps[kMaxSteps];
bool gLitDirty = false;

double nowSeconds();

// ---- stack painting -------------------------------------------------------
#ifndef PLATFORM_IMX
extern "C" char* __brkval;    // heap end (teensy core)
extern "C" unsigned long _estack;  // top of RAM
// the stack grows down from the top of RAM towards the heap
inline uintptr_t stackFloor() { return (uintptr_t)__brkval; }
inline uintptr_t stackTop() { return (uintptr_t)&_estack; }
#else
// IMX (Tracker Mini): the heap and the stack are fixed regions of SRAM_DTC
// (platforms/imx/linker/linkerScript.ld); the stack is [_vStackBase, _vStackTop)
extern "C" char _vStackBase[];
extern "C" char _vStackTop[];
inline uintptr_t stackFloor() { return (uintptr_t)_vStackBase; }
inline uintptr_t stackTop() { return (uintptr_t)_vStackTop; }
#endif
constexpr uint32_t kPaint = 0xC5A3C5A3u;
uint32_t* gPaintLo = nullptr;  // painted words: [gPaintLo, gPaintHi)
uint32_t* gPaintHi = nullptr;

__attribute__((noinline)) void paintStack() {
    volatile uint32_t here = 0;
    uintptr_t lo = (stackFloor() + 1024 + 3) & ~(uintptr_t)3;  // leave malloc some room
    uintptr_t hi = ((uintptr_t)&here - 512) & ~(uintptr_t)3;           // below this frame
    if (hi <= lo) return;
    gPaintLo = (uint32_t*)lo;
    gPaintHi = (uint32_t*)hi;
    for (uint32_t* w = gPaintLo; w < gPaintHi; w++) *w = kPaint;
}

uintptr_t deepestAddr() {
    if (!gPaintLo) return 0;
    uint32_t* w = gPaintLo;
    if (stackFloor() > (uintptr_t)w) w = (uint32_t*)((stackFloor() + 3) & ~(uintptr_t)3);
    while (w < gPaintHi && *w == kPaint) w++;
    return (uintptr_t)w;
}

Platform* gPlatform = nullptr;
int gJog = 0;  // jog detents not applied yet (tidalEditorJog)
bool gJogShift = false;
tc::TypingQueue gTyping;  // filled by the audio interrupt
tc::EncoderInput gEncoderIn;  // the same
tc::NoteQueue gNotesIn;       // the same
bool gShown = false;       // the editor is on the screen

bool gFindSound = false;
uint16_t gSlotLive[tc::kSlots];  // each slot's live root at its last evaluate

// live node -> editor node for slot's block (its live copy lists its steps
// in the same order)
void mapLive(const tc::Program& p, int slot, uint16_t liveRoot) {
    const tc::Program* live = tidalPlayerLive();
    if (!live || !liveRoot || slot < 0 || slot >= tc::kSlots || !p.block[slot]) return;
    const int nl = tc::atomOrder(*live, liveRoot, gLiveSteps, kMaxSteps);
    const uint16_t root = p.at(p.block[slot]).first;
    // a two-channel device's n1 / n2: the live copy is the two halves
    // (split.h). Not `usesN2(*live, ..)`: the split's second half keeps
    // its n2, so that took every split block as unsplit and lit the
    // wrong steps (RC7, the Mono Station)
    const int ne = tc::liveAtomOrder(p, root, gEdSteps, kMaxSteps);
    for (int k = 0; k < nl && k < ne; k++)
        if (gLiveSteps[k] < tc::kMaxNodes) gLiveToEd[gLiveSteps[k]] = gEdSteps[k];
}

#ifndef PLATFORM_IMX
// ---- the mirror: what plays and shows, to a computer over USB (docs/tidal_mirror.md) ----
constexpr int kMirrorBytes = 8192;
__NOINIT(EXTERNAL_RAM) uint8_t gMirrorBuf[kMirrorBytes];
__NOINIT(EXTERNAL_RAM) uint8_t gMirrorTmp[tc::Mirror::kScratch];
tc::Mirror gMirror;
uint32_t gListener = 0;  // Usb::serialListener() the mirror was started for, 0 = nobody listens
#endif
tc::CodeGeometry gGeometry{};  // of the last layout

// The editor's results go to the Tidal player.
class DeviceOutput : public tc::EditorOutput {
public:
    bool evaluate(const tc::Program& p, int slot, tc::Label& msg) override {
        char m[96];
        uint16_t liveRoot = 0;
        if (slot >= 0 && slot < tc::kSampleSlots && p.block[slot]) {  // grey: not yet
            const char* waits = nullptr;
            tc::forEachSound(p, p.block[slot], [](void* ctx, const tc::Program& p, uint16_t node) {
                const char* w = p.str((int)p.at(node).a);
                if (banks::stateOf(w) == banks::State::Loading) *static_cast<const char**>(ctx) = w;
            }, &waits);
            if (waits) return msg.printf("%s is still being loaded", waits), false;
        }
        const bool ok = tidalPlayerEvaluate(p, slot, m, sizeof m, &liveRoot);
#ifndef PLATFORM_IMX
        if (gListener) gMirror.eval(slot, ok);
#endif
        if (!ok) {
            msg = m;
            return false;
        }
        if (slot >= 0 && slot < tc::kSlots) gSlotLive[slot] = liveRoot;
        mapLive(p, slot, liveRoot);
        return true;
    }
    // pages: the slot's block was loaded again (new node ids), its live copy is as it was
    void relink(const tc::Program& p, int slot) override {
        if (slot >= 0 && slot < tc::kSlots && tidalPlayerSlotPlaying(slot)) mapLive(p, slot, gSlotLive[slot]);
    }
    bool pageFiles() const override { return true; }
    char* scratch(int& cap) override {  // free between writeFile calls (it renders a page into it)
        cap = (int)sizeof saveText;
        return saveText;
    }
    bool readFile(int id, const char*& text, int& len, tc::Label& msg) override;
    bool writeFile(int id, const tc::Program* p, const char* text, int len, tc::Label& msg) override;
    Sound sound(const char* name) override {
        switch (banks::stateOf(name)) {
            case banks::State::Loaded: return Sound::Ready;
            case banks::State::Loading: return Sound::Loading;
            case banks::State::NoRoom: return Sound::NoRoom;
            default: return Sound::Missing;
        }
    }
    bool canFindSounds() const override { return true; }
    void findSound(const char* name) override {
        banks::setWanted(name);
        gFindSound = true;
    }
    tc::Program* spareProgram() override { return tidalPlayerSpare(); }
    void betweenPages() override { tidalPlayerRefill(); }
    // Steps of the entries the scheduler played, on nowSeconds()' clock.
    int litSteps(Lit* out, int cap) override {
#if TC_EVENT_SRC
        tc::LitRecord recs[16];
        int want = cap / (tc::kLitSrc + tc::kLitFn);
        if (want > 16) want = 16;
        if (want < 1) return 0;
        int64_t nowSample = 0;
        const int n = tidalPlayerTakeLit(recs, want, nowSample);
        const double now = nowSeconds();
        int w = 0;
        for (int i = 0; i < n; i++) {
            const tc::LitRecord& r = recs[i];
            const int64_t at = (int64_t)r.block * tc::kBlockSamples + r.offset;
            const double on = now + (double)(at - nowSample) / kTidalSampleRate;
            const double off = on + (r.dur ? r.dur / kTidalSampleRate : 0.25);  // plays out: a short flash
            for (int k = 0; k < r.n && w < cap; k++) {
                const uint16_t live = r.src[k];
                const uint16_t ed = live < tc::kMaxNodes ? gLiveToEd[live] : 0;
                if (ed) out[w++] = Lit{(int)r.slot, ed, on, off};
            }
            // every, sometimes ...: by the event's own length (a sample that plays out has no end)
            const double end = on + (double)r.len * tc::kBlockSamples / kTidalSampleRate;
            for (int k = 0; k < r.nfn && w < cap; k++) {
                const uint16_t live = r.fn[k] & (uint16_t)~tc::kFnOn;
                const uint16_t ed = live < tc::kMaxNodes ? gLiveToEd[live] : 0;
                if (ed) out[w++] = Lit{(int)r.slot, ed, on, end, (r.fn[k] & tc::kFnOn) ? Lit::FnOn : Lit::FnOff};
            }
        }
        return w;
#else
        (void)out, (void)cap;
        return 0;
#endif
    }
    uint32_t punch(uint32_t slots, const char* code, int32_t from) override {
        slots = tidalPlayerPunch(slots, code, from, tidalEditorRelinkPunch);
#ifndef PLATFORM_IMX
        if (gListener && slots) gMirror.move(slots, from, code);
#endif
        return slots;
    }
    uint32_t punchFailed() override { return tidalPlayerPunchFailed(); }
    uint32_t notes(int slot, uint32_t hold) override { return tidalPlayerNotes(slot, hold); }
    void encodersTurned(uint32_t encoders) override {
        const uint32_t t0 = gPlatform->getTimer()->micros();
        tidalPlayerEncoders(encoders);
        encoderMs_ = (int)((gPlatform->getTimer()->micros() - t0) / 1000);
    }
    // heavy patterns: at most a quarter of the main loop goes into it
    int encoderPace() override { return encoderMs_ * 4 > 50 ? encoderMs_ * 4 : 50; }
    void encoderControls(uint32_t encoders, const tc::EncoderState* was) override { tidalPlayerEncoderControls(encoders, was); }
    void encoderFreeze(int i) override { tidalPlayerEncoderFreeze(i); }
    bool encoderPlays(int i, tc::EncoderUse& u) override { return tidalPlayerEncoderPlays(i, u); }
    int encoderMs_ = 0;  // how long the last turn took
    uint32_t requeue(uint32_t slots, Requeue how) override {
        if (how != Requeue::Done) slots = tidalPlayerRequeue(slots, how == Requeue::Now);
        if (how == Requeue::Cancel)  // its steps are the old code's again
            for (int s = 0; s < tc::kSlots; s++)
                if (slots >> s & 1) gSlotLive[s] = tidalPlayerPlainRoot(s);
        return slots;
    }
    bool clock(int32_t& cycle, float& part, float& cps) override { return tidalPlayerClock(cycle, part, cps); }
    void silence(int slot) override { tidalPlayerSilence(slot); }
    void hush() override { tidalPlayerHush(); }
    void mute(int slot, bool on) override { tidalPlayerMute(slot, on); }
    void unmuteAll() override { tidalPlayerUnmuteAll(); }
    void setCps(const tc::Program& p) override { tidalPlayerSetCps(p); }
    bool tempoFollows() override { return tidalPlayerFollows(); }
    bool waitsForStart() override { return tidalPlayerWaits(); }
    // Shift+File: the code into the project folder and the working copy
    // (instruments and settings save from the File screen, which writes the
    // code too: tidalProjectSaved)
    bool save(const tc::Program& p, tc::Label& msg) override;
};

// ---- project files (plan 4e) -----------------------------------------------------
constexpr const char* kWorkspaceTidal = "Workspace/project.tidal";
uint32_t gSavedChanges = 0;      // the editor's changes() when the working copy was written
uint32_t gChangedMs = 0;         // when changes() last moved
uint32_t gSeenChanges = 0;
bool gOpenPending = false, gNewPending = false;

// <project folder>/<project name>.tidal (UI notes, Editor14: named after the
// project), or with `legacy` the earlier <project folder>/project.tidal;
// false for a project never saved to a folder
bool projectTidalPath(char* buf, int cap, bool legacy = false) {
    if ((mtProject.values.projectNotSavedFlag & 2) || !newFileManager.getCurrentProjectName()[0]) return false;
    char dir[PATCH_SIZE];
    newFileManager.getCurrentProjectPathWithName(dir, sizeof dir);
    if (!newFileManager.projectExist(newFileManager.getCurrentProjectPath(), newFileManager.getCurrentProjectName()))
        return false;
    if (legacy) return snprintf(buf, cap, "%s/project.tidal", dir) < cap;
    return snprintf(buf, cap, "%s/%s.tidal", dir, newFileManager.getCurrentProjectName()) < cap;
}

DeviceOutput* gOut = nullptr;  // built with the rest (it has a vtable)
__NOINIT(EXTERNAL_RAM) unsigned char outRaw[sizeof(DeviceOutput)] __attribute__((aligned(8)));
tc::Editor* gEd = nullptr;

// ---- pages (1.1, docs/tidal_pages.md) ----
// The working copy in Workspace/: page 1 project.tidal, page N pageNN.tidal,
// lets.tidal, pages.txt (the names). The project folder (1.1 notes: files
// named after their pages, page 1 with the others): Pages/01-<name>.tidal,
// Pages/02-<name>.tidal ..., and lets.tidal; the names come from the file
// names. Opening reads the earlier layouts too (<project>.tidal or
// project.tidal as page 1, Pages/NN.tidal + pages.txt); the next save writes
// the new one and removes them. The editor reads and writes the workspace
// (EditorOutput::readFile / writeFile); a project's open copies its files
// in, a save copies them out.
void workspacePath(int id, char* buf, int cap) {
    if (id == tc::kLetsFile) snprintf(buf, cap, "Workspace/lets.tidal");
    else if (id == tc::kPageListFile) snprintf(buf, cap, "Workspace/pages.txt");
    else if (id == tc::kPageBanksFile) snprintf(buf, cap, "Workspace/banks.txt");
    else if (id == 0) snprintf(buf, cap, "%s", kWorkspaceTidal);
    else snprintf(buf, cap, "Workspace/page%02d.tidal", id + 1);
}
// <project folder>/<file>; false for a project never saved to a folder
bool projectFile(const char* file, char* buf, int cap) {
    char dir[PATCH_SIZE];
    if (!projectTidalPath(buf, cap)) return false;
    newFileManager.getCurrentProjectPathWithName(dir, sizeof dir);
    return snprintf(buf, cap, "%s/%s", dir, file) < cap;
}
// a page's file name: NN-<name>.tidal (names are typed on the naming
// keyboard: letters, digits, - + @ and spaces; anything else becomes -)
void pageFileName(int page, const char* name, char* buf, int cap) {
    char n[tc::kPageNameLen + 1];
    int k = 0;
    for (const char* c = name; *c && k < tc::kPageNameLen; c++)
        n[k++] = (isalnum((unsigned char)*c) || *c == '-' || *c == '+' || *c == '@' || *c == ' ') ? *c : '-';
    while (k && n[k - 1] == ' ') k--;
    n[k] = 0;
    snprintf(buf, cap, k ? "%02d-%s.tidal" : "%02d.tidal", page + 1, n);
}
// the project's Pages/*.tidal, sorted (the NN- prefix keeps their order)
constexpr int kPageFilesMax = tc::kMaxPages + 8, kPageFileNameMax = 47;
__NOINIT(EXTERNAL_RAM) char gPageNames[kPageFilesMax * (kPageFileNameMax + 2)];
__NOINIT(EXTERNAL_RAM) char* gPageList[kPageFilesMax];
bool isTidalFile(const char* f) {
    const size_t n = strlen(f);
    return n > 6 && strcasecmp(f + n - 6, ".tidal") == 0;
}
int listPageFiles(const char* dir) {
    FileSystem* fs = gPlatform->getFileSystem();
    if (!fs->exists(dir)) return 0;
    int n = kPageFilesMax;
    fs->listDirContents(dir, FileSystem::kFiles, [](const char* f) { return isTidalFile(f); }, gPageNames,
                        sizeof gPageNames, kPageFileNameMax, n, gPageList);
    for (int i = 0; i < n; i++)
        if (gPageList[i][0] == '/') gPageList[i]++;
    return n;
}
// the page name in a file name: "03-drums.tidal" -> "drums"; "" without one
void pageNameOf(const char* file, char* out, int cap) {
    const char* c = file;
    while (isdigit((unsigned char)*c)) c++;
    if (c != file && (*c == '-' || *c == ' ' || *c == '_')) c++;
    else if (c != file) c = file + strlen(file);  // "02.tidal": no name
    int k = 0;
    const char* end = file + strlen(file) - 6;  // ".tidal"
    for (; c < end && k < cap - 1; c++) out[k++] = *c;
    out[k] = 0;
}
// what each workspace file holds (FNV of the text, 0 = unknown): an
// unchanged file isn't written again (the autosave writes three)
constexpr int kFileIds = tc::kMaxPages + 3;
uint32_t gWritten[kFileIds];
int fileSlot(int id) { return id - tc::kPageBanksFile; }  // -3 .. page 31
uint32_t textHash(const char* t, int n) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) h = (h ^ (uint8_t)t[i]) * 16777619u;
    return h ? h : 1;
}
void forgetWritten() { memset(gWritten, 0, sizeof gWritten); }

// copy a file (false if `from` isn't there)
bool copyText(const char* from, const char* to) {
    const char* text = nullptr;
    int len = 0;
    char m[96];
    if (!gPlatform || !gPlatform->getFileSystem()->exists(from)) return false;
    return tidalPlayerReadText(from, text, len, m, sizeof m) && tidalPlayerWriteText(to, text, len, m, sizeof m);
}

// Workspace -> project folder: every page as Pages/NN-<name>.tidal, the
// lets; other .tidal files in Pages/ (renamed or deleted pages) and the
// earlier layout's files go
bool copyPagesOut(char* m, int mCap) {
    char from[64], to[PATCH_SIZE + 64], dir[PATCH_SIZE + 16];
    if (!projectFile("Pages", dir, sizeof dir)) return false;
    FileSystem* fs = gPlatform->getFileSystem();
    const int pages = gEd ? gEd->pageCount() : 1;
    if (!fs->exists(dir)) fs->mkdir(0, dir);
    char written[tc::kMaxPages][48];
    for (int id = 0; id < pages; id++) {
        workspacePath(id, from, sizeof from);
        pageFileName(id, gEd ? gEd->pageName(id) : "", written[id], sizeof written[id]);
        if (snprintf(to, sizeof to, "%s/%s", dir, written[id]) >= (int)sizeof to) continue;
        if (!copyText(from, to) && fs->exists(from)) return snprintf(m, mCap, "can't write %s", to), false;
    }
    workspacePath(tc::kLetsFile, from, sizeof from);
    if (projectFile("lets.tidal", to, sizeof to)) {
        if (fs->exists(from)) {
            if (!copyText(from, to)) return snprintf(m, mCap, "can't write %s", to), false;
        } else if (fs->exists(to)) {
            fs->remove(to);
        }
    }
    workspacePath(tc::kPageBanksFile, from, sizeof from);  // the pages' banks
    if (projectFile("banks.txt", to, sizeof to) && !copyText(from, to) && fs->exists(from))
        return snprintf(m, mCap, "can't write %s", to), false;
    const int n = listPageFiles(dir);
    for (int i = 0; i < n; i++) {
        bool keep = false;
        for (int id = 0; id < pages && !keep; id++) keep = strcasecmp(gPageList[i], written[id]) == 0;
        if (!keep && snprintf(to, sizeof to, "%s/%s", dir, gPageList[i]) < (int)sizeof to) fs->remove(to);
    }
    // the earlier layout: page 1 in <name>.tidal (or project.tidal), the names in pages.txt
    if (projectTidalPath(to, sizeof to) && fs->exists(to)) fs->remove(to);
    if (projectTidalPath(to, sizeof to, true) && fs->exists(to)) fs->remove(to);
    if (projectFile("pages.txt", to, sizeof to) && fs->exists(to)) fs->remove(to);
    if (pages > 1) snprintf(m, mCap, "saved %d pages", pages);
    else snprintf(m, mCap, "saved");
    return true;
}

// Page 1 of the earlier layout is named after the project, so it no longer
// matches once the folder is renamed or copied (the file manager, a
// computer): then it is the one .tidal file in the folder that isn't
// lets.tidal, unless Pages/ has a first page of its own.
bool strayPageOne(char* path, int cap) {
    char dir[PATCH_SIZE + 16];
    if (!projectFile("Pages", dir, sizeof dir)) return false;
    for (int i = listPageFiles(dir); i > 0; i--)
        if (atoi(gPageList[i - 1]) == 1) return false;
    *strrchr(dir, '/') = 0;  // the project folder
    const char* found = nullptr;
    for (int i = listPageFiles(dir); i > 0; i--) {
        if (strcasecmp(gPageList[i - 1], "lets.tidal") == 0) continue;
        if (found) return false;  // more than one: don't guess
        found = gPageList[i - 1];
    }
    return found && snprintf(path, cap, "%s/%s", dir, found) < cap;
}

// Project folder -> workspace (a project was opened): its pages in file
// order, the lets, the names into Workspace/pages.txt. Returns the pages.
int copyPagesIn() {
    FileSystem* fs = gPlatform->getFileSystem();
    char path[PATCH_SIZE + 64], ws[64], dir[PATCH_SIZE + 16];
    char names[tc::kMaxPages][tc::kPageNameLen + 1];
    int pages = 0;
    const char* text = nullptr;
    int len = 0;
    char m[96];
    // the earlier layout's names (pages.txt), for files without one
    char old[tc::kMaxPages][tc::kPageNameLen + 1] = {};
    int olds = 0;
    if (projectFile("pages.txt", path, sizeof path) && fs->exists(path) &&
        tidalPlayerReadText(path, text, len, m, sizeof m))
        olds = tc::parsePageNames(text, len, old);
    // page 1 of the earlier layout
    if ((projectTidalPath(path, sizeof path) && fs->exists(path)) ||
        (projectTidalPath(path, sizeof path, true) && fs->exists(path)) || strayPageOne(path, sizeof path)) {
        workspacePath(0, ws, sizeof ws);
        if (copyText(path, ws)) {
            snprintf(names[0], sizeof names[0], "%s", olds > 0 ? old[0] : "");
            pages = 1;
        }
    }
    const int n = projectFile("Pages", dir, sizeof dir) ? listPageFiles(dir) : 0;
    for (int i = 0; i < n && pages < tc::kMaxPages; i++) {
        if (snprintf(path, sizeof path, "%s/%s", dir, gPageList[i]) >= (int)sizeof path) continue;
        workspacePath(pages, ws, sizeof ws);
        if (!copyText(path, ws)) continue;
        pageNameOf(gPageList[i], names[pages], sizeof names[pages]);
        if (!names[pages][0] && pages < olds) snprintf(names[pages], sizeof names[pages], "%s", old[pages]);
        pages++;
    }
    // workspace pages past the last go; no page: an empty project
    for (int id = pages; id < tc::kMaxPages; id++) {
        workspacePath(id, ws, sizeof ws);
        if (fs->exists(ws)) fs->remove(ws);
    }
    workspacePath(tc::kLetsFile, ws, sizeof ws);
    if (!(projectFile("lets.tidal", path, sizeof path) && copyText(path, ws)) && fs->exists(ws)) fs->remove(ws);
    workspacePath(tc::kPageBanksFile, ws, sizeof ws);  // none: every page has bank A
    if (!(projectFile("banks.txt", path, sizeof path) && copyText(path, ws)) && fs->exists(ws)) fs->remove(ws);
    // the names (an unnamed page gets the default name)
    char list[tc::kMaxPages * (tc::kPageNameLen + 2) + 1];
    int l = 0;
    for (int i = 0; i < pages; i++)
        l += names[i][0] ? snprintf(list + l, sizeof list - l, "%s\n", names[i])
                        : snprintf(list + l, sizeof list - l, "page%d\n", i + 1);
    workspacePath(tc::kPageListFile, ws, sizeof ws);
    if (pages > 0) tidalPlayerWriteText(ws, list, l, m, sizeof m);
    else if (fs->exists(ws)) fs->remove(ws);
    return pages;
}

// The editor's page, lets and names into the workspace
bool writeWorkspace(char* m, int mCap) {
    if (!gEd) return false;
    tc::Label msg;
    const bool ok = gEd->writePages(msg);
    snprintf(m, mCap, "%s", msg.c_str());
    return ok;
}

bool gLoaded = false, gDirty = true;
char gStatus[96] = "waiting for the project";

// micros() wraps every ~71 min: keep a 64-bit running count (main loop only)
double nowSeconds() {
    static uint32_t last = 0;
    static uint64_t us = 0;
    if (!gPlatform) return 0;
    const uint32_t m = gPlatform->getTimer()->micros();
    us += (uint32_t)(m - last);
    last = m;
    return (double)us * 1e-6;
}

// The project's instruments, by the names `s` uses (the player matches names the same way).
// Returns true if a name changed (a sample loaded / removed since).
bool setInstrumentNames() {
    bool changed = false;
    for (int id = 0; id < tc::kBankSounds; id++) {
        const char* name = banks::name(id);
        if (strcmp(gEd->bankSound(id), name)) {
            gEd->setInstrument(id, name);
            changed = true;
        }
    }
    return changed;
}
uint32_t gBanksSeen = 0;  // banks::version()

// Load the editor from a .tidal file; false if it isn't there (or unreadable).
// The MIDI identities: the shared rig (/Tidal/Midi/*.txt) and the project's
// own (<project folder>/Midi/*.txt, replacing shared ones of the same name;
// only the shared ones for a project never saved to a folder). A file that doesn't load is reported on
// the message line (the status screen lists them all).
// raw storage + placement-new: SDRAM isn't up when static constructors run
__NOINIT(EXTERNAL_RAM) unsigned char gTplRaw[sizeof(tc::TemplateSet)] __attribute__((aligned(8)));
#ifndef PLATFORM_IMX
__NOINIT(EXTERNAL_RAM) unsigned char gMovesRaw[sizeof(tc::MoveSet)] __attribute__((aligned(8)));
#endif
tc::TemplateSet* gTpl = nullptr;
tc::TemplateSet& templates() {
    if (!gTpl) {
        gTpl = new (gTplRaw) tc::TemplateSet();
        gTpl->clear();
    }
    return *gTpl;
}

void loadIdentities() {
    char dir[PATCH_SIZE];
    const bool saved = !(mtProject.values.projectNotSavedFlag & 2) && newFileManager.getCurrentProjectName()[0] &&
                       newFileManager.projectExist(newFileManager.getCurrentProjectPath(),
                                                   newFileManager.getCurrentProjectName());
    if (saved) newFileManager.getCurrentProjectPathWithName(dir, sizeof dir);
    char msg[128];
    tidalIdentitiesLoad(gPlatform, saved ? dir : nullptr, msg, sizeof msg);
    const tc::IdentitySet& ids = tidalIdentities();
    const int dropped = ids.registerParams();  // parameter names -> controls (before the code is parsed)
    if (dropped && !msg[0]) snprintf(msg, sizeof msg, "MIDI: %d parameter names past the limit of %d", dropped, tc::kMaxUserControls);
    tidalPlayerSetIdentities(&ids);
    gEd->setIdentities(&ids);
    for (int i = 0; i < tc::kInstrumentSlots; i++) gEd->setMidiIdentity(i, i < ids.count() ? ids.at(i).name : "");
    // block templates and perform mode's moves: /Tidal/Templates.txt, /Tidal/Moves.txt,
    // then the project's own (a name / a pad in both: the project's)
    tc::TemplateSet& tpl = templates();
    tpl.clear();
#ifndef PLATFORM_IMX  // (the Mini has no perform mode yet)
    constexpr int kFiles = 4;
    tc::MoveSet& moves = *reinterpret_cast<tc::MoveSet*>(gMovesRaw);
    moves.clear();
    gEd->setMoves(&moves);
#else
    constexpr int kFiles = 2;
#endif
    for (int i = 0; i < kFiles; i++) {
        const bool project = i & 1;
        const char* const name = i < 2 ? "Templates.txt" : "Moves.txt";
        char path[PATCH_SIZE + 16];
        if (project && !saved) continue;
        snprintf(path, sizeof path, "%s/%s", project ? dir : "/Tidal", name);
        const char* text = nullptr;
        int len = 0;
        char rmsg[96];
        if (!gPlatform->getFileSystem()->exists(path)) continue;
        tc::TemplateError te;
        if (!tidalPlayerReadText(path, text, len, rmsg, sizeof rmsg)) {
            if (!msg[0]) snprintf(msg, sizeof msg, "%s", rmsg);
            continue;
        }
#ifndef PLATFORM_IMX
        const bool ok = i < 2 ? tpl.load(text, len, te, project) : moves.load(text, len, te, tidalPlayerScratch());
#else
        const bool ok = tpl.load(text, len, te, project);
#endif
        if (!ok && !msg[0]) snprintf(msg, sizeof msg, "%s:%d: %s", project ? name : path, te.line, te.msg);
    }
    gEd->setTemplates(&tpl);
    if (msg[0]) gEd->showMessage(tc::Label(msg), true);
}

bool loadFile(const char* path) {
    const char* text = nullptr;
    int len = 0;
    char msg[96];
#ifdef PLATFORM_IMX
    tcBootStageSet(1);
#endif
    if (!tidalPlayerReadText(path, text, len, msg, sizeof msg)) return false;
    tc::Label err;
    // the status line (right of the cursor info) stays short; a load error
    // goes on the message line below it, which has the whole width
    const char* base = strrchr(path, '/');
    base = base ? base + 1 : path;
#ifdef PLATFORM_IMX
    tcBootStageSet(2);
#endif
    const bool loaded = gEd->loadText(text, len, err);
#ifdef PLATFORM_IMX
    tcBootStageSet(3);
#endif
    if (loaded) {
        snprintf(gStatus, sizeof gStatus, "%s loaded", base);
    } else {
        snprintf(gStatus, sizeof gStatus, "%s: not loaded", base);
        tc::Label m;
        m.printf("%s: %s", path, err.c_str());
        gEd->showMessage(m, true);
    }
    return true;
}

// The working copy as a project (its pages, lets and names); false if there
// is no Workspace/project.tidal
bool loadWorkspace() {
    if (!gPlatform->getFileSystem()->exists(kWorkspaceTidal)) return false;
    forgetWritten();
    tc::Label err;
    if (gEd->loadProject(err)) {
        snprintf(gStatus, sizeof gStatus, "project.tidal loaded");
    } else {
        snprintf(gStatus, sizeof gStatus, "project.tidal: not loaded");
        gEd->showMessage(err, true);
    }
    return true;
}

#ifdef PLATFORM_IMX
// ---- boot diagnostics (Tracker Mini RC3) ----------------------------------------
// A crash or hang while the code loads froze the Mini at the start screen's
// 100% on every boot. Now a hard fault leaves its registers in tcFault
// (platforms/imx/source/tc_fault.c) and resets; a marker file is on the card
// from before the code loads until 3 s after: found at boot, the last boot
// didn't get through, and the code is set aside (Workspace/crash.tidal) so
// the editor starts empty. Both go into Workspace/tidal_fault.txt.
// layout: platforms/imx/source/tc_fault.h
struct TcFaultRecord {
    uint32_t magic, pc, lr, psr, cfsr, hfsr, mmfar, bfar, sp, check;
};
extern "C" volatile TcFaultRecord tcFault;
extern "C" uint32_t tcFaultSum(const volatile TcFaultRecord* r);
extern "C" int tcSnvsRead(uint32_t* pc, uint32_t* lr, uint32_t* cfsr, uint8_t* stage);
constexpr uint32_t kTcFaultMagic = 0x7C0FA017u;
const char* const kStageName[] = {"before the code", "reading the code", "parsing / checking the code",
                                  "after the load (first frames)", "after the first frame", "after the boot"};
const char* stageName(uint8_t s) { return s < 6 ? kStageName[s] : "?"; }
constexpr const char* kBootMark = "Workspace/tidal_boot.txt";
constexpr const char* kCrashCode = "Workspace/crash.tidal";
constexpr const char* kFaultLog = "Workspace/tidal_fault.txt";
bool gBootMarked = false;
uint32_t gBootMarkMs = 0;
tc::Label gBootMsg;  // shown once the code has loaded

// true: the last boot didn't get past loading the code; it is set aside
// and the editor starts empty
bool bootCheck() {
    FileSystem* fs = gPlatform->getFileSystem();
    const bool faulted = tcFault.magic == kTcFaultMagic && tcFault.check == tcFaultSum(&tcFault);
    // RC4 device: the reset after a fault powers the Mini off and the SRAM
    // record is gone; the SNVS copy (pc, lr, cfsr, stage) stays
    uint32_t spc = 0, slr = 0, scfsr = 0;
    uint8_t sstage = 0;
    const bool snvs = tcSnvsRead(&spc, &slr, &scfsr, &sstage) != 0;
    const bool stuck = fs->exists(kBootMark);
    char m[96];
    tc::Label msg;
    if (faulted || snvs || stuck) {
        char log[400];
        int n = 0;
        if (faulted)
            n = snprintf(log, sizeof log,
                         "hard fault\npc %08lx\nlr %08lx\npsr %08lx\ncfsr %08lx\nhfsr %08lx\nmmfar %08lx\nbfar %08lx\nsp %08lx\n",
                         (unsigned long)tcFault.pc, (unsigned long)tcFault.lr, (unsigned long)tcFault.psr,
                         (unsigned long)tcFault.cfsr, (unsigned long)tcFault.hfsr, (unsigned long)tcFault.mmfar,
                         (unsigned long)tcFault.bfar, (unsigned long)tcFault.sp);
        else if (!snvs)
            n = snprintf(log, sizeof log, "no fault recorded (a hang, or a power cycle during the load)\n");
        if (snvs && n >= 0 && n < (int)sizeof log)
            n += snprintf(log + n, sizeof log - n, "hard fault (SNVS copy)\npc %08lx\nlr %08lx\ncfsr %08lx\nstage %u: %s\n",
                          (unsigned long)spc, (unsigned long)slr, (unsigned long)scfsr, (unsigned)sstage,
                          stageName(sstage));
        if (n > 0 && n < (int)sizeof log)
            n += snprintf(log + n, sizeof log - n, "%s\n",
                          stuck ? "the code load didn't finish: Workspace/project.tidal -> crash.tidal"
                                : "after the code had loaded");
        if (n > (int)sizeof log - 1) n = (int)sizeof log - 1;
        tidalPlayerWriteText(kFaultLog, log, n, m, sizeof m);
        tcFault.magic = 0;
        if (faulted) msg.printf("last boot: fault at pc %08lx lr %08lx (Workspace/tidal_fault.txt)",
                                (unsigned long)tcFault.pc, (unsigned long)tcFault.lr);
        else if (snvs) msg.printf("last boot: fault at pc %08lx lr %08lx, %s (Workspace/tidal_fault.txt)",
                                  (unsigned long)spc, (unsigned long)slr, stageName(sstage));
        else msg = "last boot: stuck loading the code (Workspace/tidal_fault.txt)";
    }
    if (stuck) {
        const char* text = nullptr;
        int len = 0;
        if (tidalPlayerReadText(kWorkspaceTidal, text, len, m, sizeof m))
            tidalPlayerWriteText(kCrashCode, text, len, m, sizeof m);
        fs->remove(kWorkspaceTidal);
        fs->remove(kBootMark);
        tc::Label err;
        gEd->loadText("", 0, err);
        gEd->showMessage(msg, true);
        snprintf(gStatus, sizeof gStatus, "code set aside: crash.tidal");
        return true;
    }
    if (faulted || snvs) gBootMsg = msg;
    gBootMarked = tidalPlayerWriteText(kBootMark, "loading the code\n", 17, m, sizeof m);
    gBootMarkMs = gPlatform->getTimer()->millis();
    return false;
}

// the load got through and the main loop kept running: the marker goes
void bootMarkUpdate() {
    if (!gBootMarked || gPlatform->getTimer()->millis() - gBootMarkMs < 3000 ||
        newFileManager.getCurrentOperation() != fmNoOperation)
        return;
    gBootMarked = false;
    gPlatform->getFileSystem()->remove(kBootMark);
    tcBootStage = 5;
}
#endif

}  // namespace

bool DeviceOutput::save(const tc::Program& p, tc::Label& msg) {
    (void)p;  // the editor wrote its page, the lets and the names to the workspace
    char m[128];
    gSavedChanges = gEd ? gEd->changes() : 0;
    char path[PATCH_SIZE + 48];
    if (!projectTidalPath(path, sizeof path)) {
        msg = "kept in the workspace: name the project once with File > Save As";
        return true;
    }
    const bool ok = copyPagesOut(m, sizeof m);
    msg = m;
    return ok;
}

bool DeviceOutput::readFile(int id, const char*& text, int& len, tc::Label& msg) {
    char path[64], m[96];
    workspacePath(id, path, sizeof path);
    msg = "";
    if (!gPlatform || !gPlatform->getFileSystem()->exists(path)) return false;
    if (!tidalPlayerReadText(path, text, len, m, sizeof m)) return msg = m, false;
    if (id >= tc::kPageBanksFile && id < tc::kMaxPages) gWritten[fileSlot(id)] = textHash(text, len);
    return true;
}

bool DeviceOutput::writeFile(int id, const tc::Program* p, const char* text, int len, tc::Label& msg) {
    char path[64], m[96];
    workspacePath(id, path, sizeof path);
    if (p) {
        tc::Renderer r(saveText, sizeof saveText);
        saveText[0] = 0;
        len = r.file(*p, id == tc::kLetsFile ? tc::Renderer::FilePart::Lets : tc::Renderer::FilePart::Code);
        if (r.overflow()) {
            snprintf(m, sizeof m, "%s over %u bytes: not saved", path, (unsigned)sizeof saveText);
            return msg = m, false;
        }
        text = saveText;
    }
    const bool known = id >= tc::kPageBanksFile && id < tc::kMaxPages;
    const uint32_t h = textHash(text, len);
    if (known && gWritten[fileSlot(id)] == h) return true;  // as it is on the card
    if (!tidalPlayerWriteText(path, text, len, m, sizeof m)) return msg = m, false;
    if (known) gWritten[fileSlot(id)] = h;
    return true;
}

tc::Editor* tidalEditorModel() { return gEd; }
void tidalEditorPageSounds(void (*fn)(void* ctx, const tc::Program& p, uint16_t node), void* ctx) {
    if (!gEd) return;
    const tc::Program& p = gEd->prog();
    for (int i = 0; i < p.allBlockCount(); i++) {  // the other blocks of a dN too; the lets while they are shown
        const uint16_t b = p.allBlockAt(i);
        if (p.isLet(b) ? gEd->letsPage() : p.blockSlot(b) < tc::kSampleSlots) tc::forEachSound(p, b, fn, ctx);
    }
}
uint32_t tidalEditorLaunchPages() { return gEd ? gEd->launchPages() : 0; }
bool tidalEditorAllSounds(void (*fn)(void* ctx, int page, const char* name), void* ctx) {
    return gEd && gEd->pageSounds(fn, ctx);
}
uint32_t tidalEditorChanges() { return gEd ? gEd->changes() : 0; }
const char* tidalEditorPageName(int page) { return gEd ? gEd->pageName(page) : ""; }
void tidalEditorRenameSound(const char* from, const char* to) {
    if (!gEd) return;
    if (!gEd->renameSound(from, to)) gEd->showMessage(tc::Label("a page still says ") + from + " (it couldn't be changed)", true);
}
bool tidalEditorTakeFindSound() {
    const bool f = gFindSound;
    gFindSound = false;
    return f;
}
void tidalEditorJog(int detents, bool shift) {
    if (shift != gJogShift) gJog = 0;  // a new direction of steps
    gJogShift = shift;
    gJog += detents;
    if (gJog > 64) gJog = 64;
    if (gJog < -64) gJog = -64;
}
bool tidalTypingMidi(uint8_t channel, uint8_t cc, uint8_t value) {
    return gTyping.receive(channel, cc, value) || gEncoderIn.receive(channel, cc, value);
}
void tidalNoteMidi(uint8_t note, bool on) { gNotesIn.receive(note, on); }
void tidalEditorSetShown(bool shown) { gShown = shown; }
#ifdef TIDAL_PUNCH_TEST
bool tidalEditorShown() { return gShown; }
#endif
void tidalEditorRelinkPunch(int slot, uint16_t from, uint16_t to) {
    const tc::Program* live = tidalPlayerLive();
    if (!live) return;
    if (const uint16_t root = tidalPlayerPunchRoot(slot))  // the moves' own steps light nothing
        for (int k = tc::atomOrder(*live, root, gLiveSteps, kMaxSteps); k > 0; k--) gLiveToEd[gLiveSteps[k - 1]] = 0;
    const int n = tc::atomOrder(*live, from, gLiveSteps, kMaxSteps);
    const int m = tc::atomOrder(*live, to, gEdSteps, kMaxSteps);
    for (int k = 0; k < n && k < m; k++) gLiveToEd[gEdSteps[k]] = gLiveToEd[gLiveSteps[k]];
    gSlotLive[slot] = to;
}
bool tidalEditorTakeDirty() {
    const bool d = gDirty;
    gDirty = false;
    return d;
}
void tidalEditorSetDirty() { gDirty = true; }
static uint32_t gLitQueuedMs = 0;
void tidalEditorLitQueued(uint32_t ms) { gLitQueuedMs = ms; }
bool tidalEditorTakeLitDirty() {
    const bool d = gLitDirty;
    gLitDirty = false;
    return d;
}
const char* tidalEditorStatus() { return gStatus; }

void tidalProjectOpened() {
    // the project's pages, lets and names -> the working copy (none: an
    // empty project)
    if (gPlatform) copyPagesIn();
    forgetWritten();
    gOpenPending = true;  // the editor reloads once the file manager is idle
}

void tidalProjectSaved() {
    // the code into the project folder (and the working copy)
    if (!gEd) return;
    char m[96];
    if (!writeWorkspace(m, sizeof m)) return;
    copyPagesOut(m, sizeof m);
    gSavedChanges = gEd->changes();
}

void tidalProjectNew() { gNewPending = true; }

// Building a Beat Slice instrument (Sample Loader) runs on this main loop too:
// a step only while the scheduler is comfortably ahead, so it costs no notes.
bool tidalLoadingAllowed() { return tidalPlayerAheadSeconds() >= 0.15f; }

bool tidalStorageModeEnter() {
    // Beat Slice instrument being built: its SD writes can't stop half way
    if (newFileManager.getCurrentOperation() == fmImportBeatSlices) return false;
    tidalPlayerHush();
    if (gEd && gLoaded && gEd->changes() != gSavedChanges) {  // the autosave, now
        char m[96];
        if (writeWorkspace(m, sizeof m)) gSavedChanges = gEd->changes();
    }
    tidalPlayerSetCardSuspended(true);
    snprintf(gStatus, sizeof gStatus, "USB storage mode: hushed, the card is the computer's");
    gDirty = true;
    return true;
}

void tidalStorageModeExit() {
    tidalPlayerSetCardSuspended(false);
    forgetWritten();  // the computer may have changed the files
    snprintf(gStatus, sizeof gStatus, "USB storage mode ended");
    gDirty = true;
}

int tidalStackDeepest() {
    const uintptr_t a = deepestAddr();
    return a ? (int)(stackTop() - a) : 0;
}
int tidalHeapGap() {
    const uintptr_t a = deepestAddr();
    return a ? (int)(a - stackFloor()) : 0;
}

namespace {
bool gStatusOpen = false;
__NOINIT(EXTERNAL_RAM) char gStatusText[1536];
}  // namespace

bool tidalEditorStatusOpen() { return gStatusOpen; }

const char* tidalEditorStatusLines() {
    tidalEditorStatusText(gStatusText, sizeof gStatusText);
    return gStatusText;
}

int tidalEditorStatusText(char* buf, int cap) {
    int n = 0;
    auto add = [&](const char* fmt, auto... a) {
        if (n < cap - 1) n += snprintf(buf + n, cap - n, fmt, a...);
        if (n > cap - 1) n = cap - 1;
    };
    if (!tidalPlayerStarted()) {
        add("waiting for the project\n");
    } else {
        const float cps = tidalPlayerCps();
        add("cps %d.%03d (%d BPM)   audio %d %%   voices %d / %d\n", (int)cps, (int)(cps * 1000.0f + 0.5f) % 1000,
            (int)(cps * 240.0f + 0.5f), tidalPlayerAudioLoad(), tidalPlayerSounding(), tidalPlayerCap());
    }
    const int deep = tidalStackDeepest(), gap = tidalHeapGap();
    if (deep) add("stack: deepest %d.%d KB below the top of RAM, %d.%d KB to spare above the heap\n", deep / 1024,
                  deep % 1024 * 10 / 1024, gap / 1024, gap % 1024 * 10 / 1024);
    else add("stack: not measured\n");
#ifndef PLATFORM_IMX
    add("heap end %d B below the top of RAM\n", (int)(stackTop() - stackFloor()));
#else
    add("stack region %d B\n", (int)(stackTop() - stackFloor()));
#endif
    add("%s\n", gStatus);
    {
        char ids[320];
        tidalIdentitiesStatus(ids, sizeof ids);
        add("%s\n", ids);
    }
    int quiet = 0;
    for (int s = 0; s < tc::kSlots; s++) {
        char warn[64];
        const char* err = tidalPlayerSlotError(s);
        const char* w = tidalPlayerSlotWarning(s, warn, sizeof warn);
        if (err) add("%c%d  error: %s\n", tc::slotPrefix(s), tc::slotNumber(s), err);
        else if (tidalPlayerSlotPlaying(s))
            add("%c%d  playing%s%s\n", tc::slotPrefix(s), tc::slotNumber(s), w ? "  - " : "", w ? w : "");
        else quiet++;
    }
    if (quiet == tc::kSlots) add("nothing playing\n");
    return n;
}

int tidalEditorStatusSummary(char* buf, int cap) {
    int n = 0;
    auto add = [&](const char* fmt, auto... a) {
        if (n < cap - 1) n += snprintf(buf + n, cap - n, fmt, a...);
        if (n > cap - 1) n = cap - 1;
    };
    if (!tidalPlayerStarted()) {
        add("waiting for the project");
        return n;
    }
    const float cps = tidalPlayerCps();
    add("cps %d.%03d (%d BPM)   audio %d %%   voices %d/%d", (int)cps, (int)(cps * 1000.0f + 0.5f) % 1000,
        (int)(cps * 240.0f + 0.5f), tidalPlayerAudioLoad(), tidalPlayerSounding(), tidalPlayerCap());
    const int gap = tidalHeapGap();
    if (tidalStackDeepest()) add("   stack %d.%d KB spare", gap / 1024, gap % 1024 * 10 / 1024);
    if (gEd)  // the editor's program pools (a full one refuses edits)
        add("   nodes %d/%d words %d/%d", gEd->prog().liveNodes(), tc::kMaxNodes - 1, gEd->prog().stringCount(),
            tc::kMaxStrings);
    for (int s = 0; s < tc::kSlots; s++)  // the first problem, if any
        if (const char* err = tidalPlayerSlotError(s)) {
            add("   d%d: %s", s + 1, err);
            break;
        }
    return n;
}

void tidalEditorToggleStatus() {
    gStatusOpen = !gStatusOpen;
    gDirty = true;
    if (gStatusOpen && tidalPlayerStarted()) {  // a copy on the card, for the record
        const int n = tidalEditorStatusText(gStatusText, sizeof gStatusText);
        char msg[64];
        tidalPlayerWriteText("/tidal_status.txt", gStatusText, n, msg, sizeof msg);
    }
}

const tc::CodeScreen& tidalEditorLayout(const tc::CodeGeometry& g) {
    tc::CodeScreen& scr = *reinterpret_cast<tc::CodeScreen*>(scrRaw);
    gGeometry = g;
#ifndef PLATFORM_IMX
    gMirror.screenChanged();
#endif
    if (gEd) gEd->setWrapCols(g.cols);  // cursor mode's Up / Down by the rows on screen
    if (gEd) gEd->textSync();  // free typing: the text follows edits made on the Tracker
    if (gEd) tc::layoutCode(*gEd, nowSeconds(), g, scr, *reinterpret_cast<tc::LayoutScratch*>(scratchRaw));
    else scr.n = 0, scr.box.on = false;
    return scr;
}

// Typed keys: one edit per pass, paced like the jog wheel's. Repeats of a
// jog key collect into one edit, and what they changed goes in before the
// key after them.
static void updateTyping() {
    if (tidalPlayerAheadSeconds() < 0.15f) return;
    tc::TypedKey k;
    while (gTyping.peek(k)) {
        tc::typingStart(*gEd);  // from the first key on, they type code
        const tc::TypedAction a = tc::typedAction(*gEd, k);
        // a letter filters a menu: once its items are checked
        if (a.type == tc::TypedAction::Text && gEd->menuOpen() && gEd->checkMenu(0) > 0) return;
        // nothing found yet in the menu of what fits: only typing and Esc make sense
        if (gEd->menuSearching() && gEd->offersPending() && a.type != tc::TypedAction::Text && a.type != tc::TypedAction::Back && k.value != 27) return;
        if (a.type == tc::TypedAction::Press && (a.ctl == tc::Control::JogUp || a.ctl == tc::Control::JogDown)) {
            if (gJog && a.shift != gJogShift) return;
            tidalEditorJog(a.ctl == tc::Control::JogUp ? 1 : -1, a.shift);
            gTyping.pop();
            continue;
        }
        if (gJog) return;  // next pass, after the jog
        gTyping.pop();
        if (a.type == tc::TypedAction::None) continue;
        tc::runTyped(*gEd, a);
        gDirty = true;
        return;
    }
}

// A MIDI keyboard's keys: one edit per pass, like typed ones. Not on other
// screens, where only the keys let go count.
static void updateNotes() {
    const bool here = gShown && gLoaded;
    uint8_t note;
    bool on;
    while (!here || (!gJog && tidalPlayerAheadSeconds() >= 0.15f)) {
        if (!gNotesIn.take(note, on)) {
            if (gNotesIn.lost() && gEd) gEd->noteKeysUp();
            return;
        }
        if (!gEd) continue;
        if (!on) {
            gEd->noteKeyUp(note);
        } else if (here) {
            gEd->noteKeyDown(note);
            gDirty = true;
            return;
        }
    }
}

// The box's encoders, on any screen
static void updateEncoders() {
    const uint32_t ms = gPlatform->getTimer()->millis();
    for (int i = 0; i < tc::kEncoders; i++) {
        tc::EncoderInput::Moved m;
        if (!gEncoderIn.take(i, m) || !gLoaded) continue;
        gEd->turnEncoder(i, m.clicks, false, ms);
        gEd->turnEncoder(i, m.fine, true, ms);
        const bool shift = (gTyping.mods() & tc::kModShift) ||
                           gPlatform->getButtons()->isButtonPressed(interfaceButtonShift);
        if (m.pushes & 1) gEd->pushEncoder(i, shift, ms, gShown);
        gDirty = true;
    }
    if (gLoaded) gEd->pollEncoders(ms);
}

#ifndef PLATFORM_IMX
void tidalMirrorKey(uint8_t control, bool shift, int n) {
    if (gListener) gMirror.key(control, shift, n);
}

// Notes and the clock always; what is shown only while the music is well
// ahead, a quarter of a millisecond of it per pass.
static void updateMirror() {
    Usb* usb = gPlatform->getUsb();
    const uint32_t ms = gPlatform->getTimer()->millis(), listener = usb->serialListener();
    static uint32_t clockMs = 0, checkMs = 0, layoutMs = 0;
    const bool start = listener != gListener;
    gListener = listener;
    if (!listener) return;
    if (start) gMirror.start(0, (float)kTidalSampleRate), gMirror.moves(*gEd);
    const bool clock = start || ms - clockMs >= 40;
    if (clock) clockMs = ms;
    tidalPlayerMirror(gMirror, gLiveToEd, start, clock);
    if (tidalPlayerAheadSeconds() >= 0.15f && gGeometry.cols) {
        if (ms - checkMs >= 2000) checkMs = ms, gMirror.recheck();
        // another screen is up, or perform mode: nobody else lays the code out
        if ((!gShown || gEd->performOpen()) && ms - layoutMs >= 100) layoutMs = ms, tidalEditorLayout(gGeometry);
        const uint32_t t0 = gPlatform->getTimer()->micros();
        while (gMirror.step(*gEd, *reinterpret_cast<tc::CodeScreen*>(scrRaw), gGeometry,
                            [](int i, uint8_t& volume) -> const char* {
                                const auto& in = mtProject.instrument[i];
                                volume = in.volume;
                                return in.isActive ? in.sample.file_name : "";
                            }) &&
               gPlatform->getTimer()->micros() - t0 < 250) {}
    }
    static uint8_t packet[63];
    static int left = 0;  // of a packet that found no room
    if (start) left = 0;
    for (int k = 0; k < 4; k++) {
        if (!left) left = gMirror.take(packet, sizeof packet);
        if (!left || !usb->serialSend(packet, left)) break;
        left = 0;
    }
}
#endif

void tidalEditorUpdate(Platform* platform) {
    gPlatform = platform;
    if (!gEd) {
        tc::Program* p = new (progRaw) tc::Program();
        tc::Checkpoint* cp = new (cpRaw) tc::Checkpoint();
        gOut = new (outRaw) DeviceOutput();
        gEd = new (edRaw) tc::Editor(*p, *cp, undoArena, (int)sizeof undoArena);
        gEd->setOutput(gOut);
#ifndef PLATFORM_IMX
        gEd->setPerfKeys(mtConfig.general.perfKeys);
#endif
        tc::betweenWork = [] { engine.updateSdStream(); };
        gEd->setLazyMenus(true);  // menu items checked a few per pass (editor bench v1)
        gEd->setCursorMode(true);  // cursor mode at boot (UI v3 D, user); Rec switches
        memset(gLiveToEd, 0, sizeof gLiveToEd);
#ifndef PLATFORM_IMX
        gMirror.init(gMirrorBuf, kMirrorBytes, gMirrorTmp);
#endif
        gDirty = true;
        paintStack();
    }
    if (!gLoaded && tidalPlayerStarted()) {
        gLoaded = true;
        setInstrumentNames();
#ifdef PLATFORM_IMX
        if (bootCheck()) gSavedChanges = gEd->changes();
        else
#endif
        // the working copy; before plan 4e the code lived in /project.tidal
        loadIdentities();  // first: its parameter names are controls the code may use
        if (!loadWorkspace() && loadFile(kTidalPlayerFile)) gSavedChanges = gEd->changes() - 1;
        gDirty = true;
#ifdef PLATFORM_IMX
        tcBootStageSet(3);
        gStagePass = true;  // the next pass: the screen has had a frame
#endif
    }
#ifdef PLATFORM_IMX
    if (gStagePass) {
        gStagePass = false;
        tcBootStageSet(4);
    }
#endif
#ifdef PLATFORM_IMX
    if (gLoaded && gBootMsg.c_str()[0]) {
        gEd->showMessage(gBootMsg, true);
        gBootMsg = "";
        gDirty = true;
    }
    if (gLoaded) bootMarkUpdate();
#endif
    if (gLoaded && gOpenPending && newFileManager.getCurrentOperation() == fmNoOperation) {
        gOpenPending = false;  // a project was opened: its code (copied to the workspace) replaces ours
        tidalPlayerHush();
        loadIdentities();  // first: its parameter names are controls the code may use
        if (!loadWorkspace()) {
            tc::Label err;
            gEd->loadText("", 0, err);
            snprintf(gStatus, sizeof gStatus, "%s: no code yet", newFileManager.getCurrentProjectName());
        }
        gSavedChanges = gEd->changes();
        gDirty = true;
    }
    if (gLoaded && gNewPending) {
        gNewPending = false;  // a new project: empty
        tidalPlayerHush();
        tc::Label err;
        loadIdentities();  // none yet: the project has no folder
        char tempo[24];
        const int bpm = mtConfig.general.newTempo;  // (Config; Tidal's own needs no line)
        gEd->loadText(tempo, bpm == 138 ? 0 : snprintf(tempo, sizeof tempo, "setcps (%d/60/4)", bpm), err);
        for (int id = tc::kPageBanksFile; id < tc::kMaxPages; id++) {  // the last project's pages and lets go
            char ws[64];
            workspacePath(id, ws, sizeof ws);
            if (id != 0 && gPlatform->getFileSystem()->exists(ws)) gPlatform->getFileSystem()->remove(ws);
        }
        forgetWritten();
        gSavedChanges = gEd->changes();
        snprintf(gStatus, sizeof gStatus, "new project");
        gDirty = true;
    }
    // the working copy follows the edits (~2 s after the last one)
    {
        const uint32_t now = platform->getTimer()->millis();
        if (gEd->changes() != gSeenChanges) {
            gSeenChanges = gEd->changes();
            gChangedMs = now;
        }
        // the SD write (open, write, close) blocks the main loop: only while
        // the scheduler has 0.2 s queued, so it can't cost notes (it waits
        // otherwise; nothing playing counts as ahead)
        if (gLoaded && !tidalPlayerCardSuspended() && newFileManager.getCurrentOperation() == fmNoOperation &&
            tidalPlayerAheadSeconds() >= 0.2f) {
            char m[96];
            if (!tidalDeviceChannelsUpdate(platform, m, sizeof m)) {
                gEd->showMessage(m, true);
                gDirty = true;
            } else if (gEd->changes() != gSavedChanges && now - gChangedMs >= 2000) {
                writeWorkspace(m, sizeof m);
                gSavedChanges = gEd->changes();  // also on a failure: don't retry every pass; Shift+File reports problems
            }
        }
    }
    // samples loaded on the Tracker's sample screens since: their names
    // (Editor7: a new sample didn't show up in the editor)
    // (and what is loaded: grey code)
    if (gLoaded) banks::setPageBank(gEd->bank());
    if (gLoaded && banks::version() != gBanksSeen) {
        gBanksSeen = banks::version();
        setInstrumentNames();
        gDirty = true;
    }
    // jog detents collected since the last pass: one edit, and only while the
    // scheduler is comfortably ahead (it queries on this main loop)
    tc::pauseWork();
    if (gJog && tidalPlayerAheadSeconds() >= 0.15f) {
        const int n = gJog;
        gJog = 0;
        gEd->jog(n, gJogShift);
        gDirty = true;
    }
    if (!gShown || !gLoaded) gTyping.clear();
    else updateTyping();
    updateNotes();
    updateEncoders();
    // lazily checked menus fill in: a redraw only when checking made progress
    // (RC3: ">= 0" was always true, so an open menu asked for a full redraw
    // every pass; with patterns playing the display never caught up and
    // froze)
    // RC6: checking ran 3 items per pass right away and stalled the screen
    // while a menu opened; now the menu is drawn first (checking waits
    // 150 ms), then items are checked ~3 ms per pass (at least one)
    {
        static bool wasOpen = false;
        static uint32_t openedMs = 0;
        static int lastLeft = -1, lastSize = -1;
        const uint32_t now = platform->getTimer()->millis();
        const bool open = gEd->menuOpen();
        if (open && !wasOpen) openedMs = now;
        wasOpen = open;
        // nothing playing: ~3 ms of checking per pass; playing: one item at
        // a time, 15 ms apart, and only while the scheduler is >= 200 ms
        // ahead (UI v3 A3: the screen and highlights keep their share)
        static uint32_t lastCheckMs = 0, lastProgressMs = 0;
        static bool offersNew = false;
        const float ahead = tidalPlayerAheadSeconds();
        // highlights first (RC10 user: "when the highlights stop it feels
        // like a crash"): no check in a pass whose highlight redraw is still
        // waiting for the display, unless checking has waited 120 ms
        if (gEd->pollHighlights(nowSeconds())) gLitDirty = true;
        // (or was queued < 40 ms ago: the display draws it a frame later)
        const bool litWaiting = (gLitDirty || now - gLitQueuedMs < 40) && now - lastCheckMs < 120;
        if (open && now - openedMs >= 150 && !litWaiting) {
            if (ahead > 100.0f) {
                const uint32_t t0 = platform->getTimer()->micros();
                int left;
                do left = gEd->checkMenu(1);
                while (left > 0 && gEd->menuOpen() && platform->getTimer()->micros() - t0 < 3000);
                lastCheckMs = now;
            } else if (ahead >= 0.2f && now - lastCheckMs >= 15) {
                gEd->checkMenu(1);
                lastCheckMs = now;
            }
        }
        if (gEd->menuOpen()) {
            // the "checking k of N" progress redraws the menu and info box
            // (several display steps): at most every 300 ms, and at the end
            const int left = gEd->checkMenu(0), size = gEd->menu().size();
            if ((left != lastLeft || size != lastSize) && (left == 0 || lastLeft < 0 || now - lastProgressMs >= 300)) {
                gDirty = true;
                lastProgressMs = now;
                lastLeft = left;
                lastSize = size;
            }
        } else {
            if (open) gDirty = true;  // closed by its checking (one item left: applied)
            lastLeft = lastSize = -1;
        }
        // free typing: the names that fit at the text cursor, searched in the
        // same small pieces (a name is a few trial edits); the first is shown
        // at once, the others a few times a second
        if (gEd->offersPending()) {
            static uint32_t lastShownMs = 0;
            const int had = gEd->menu().size();
            if (ahead > 100.0f) {
                const uint32_t t0 = platform->getTimer()->micros();
                while (gEd->offerMore(1) && platform->getTimer()->micros() - t0 < 3000) {}
                lastCheckMs = now;
            } else if (ahead >= 0.2f && now - lastCheckMs >= 15 && !litWaiting) {
                gEd->offerMore(1);
                lastCheckMs = now;
            }
            const int has = gEd->menu().size();
            if (!gEd->offersPending()) gDirty = true;  // (or found nothing: its message)
            if (has != had) offersNew = true;
            if (offersNew && (had == 0 || !gEd->offersPending() || now - lastShownMs >= 200)) {
                gDirty = true;
                offersNew = false;
                lastShownMs = now;
            }
        }
    }
    if (gEd->pollHighlights(nowSeconds())) gLitDirty = true;  // the code view alone, at a lower rate
    static uint32_t perfShown = 0;
    if (gEd->perfShown() != perfShown) {  // Perform mode: the bar, a drop
        perfShown = gEd->perfShown();
        gDirty = true;
    }
#ifndef PLATFORM_IMX
    updateMirror();
#endif
}
#endif
