// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Structured editor model (plan 4d): the prototype's editor, portable and
// without heap so the device editor runs the same code. Operates on the
// shared code tree (tidal/core); everything typed, every edit re-checked.
// The caller provides the big storage (Program, Checkpoint, undo arena: put
// them in SDRAM on the device) and an EditorOutput (where evaluated blocks,
// mutes, tempo and saves go).
#pragma once
#include <stdint.h>

#include "fixed.h"
#include "perform.h"
#include "../core/encoders.h"
#include "../core/tree.h"
#include "../core/render.h"
#include "../core/sound_banks.h"

// Free typing (editor_text.cpp, editor_fields.cpp: ~28 KB of flash).
// -DTC_FREE_TYPING=0 leaves it out.
#ifndef TC_FREE_TYPING
#define TC_FREE_TYPING 1
#endif

namespace tc {
class IdentitySet;  // core/midi_ident.h
struct Identity;

// What the host wants done every few ms while the editor works (nullptr:
// nothing). The Tracker reads the samples that stream from the SD card here:
// a slice beyond a sample's start is silent until its first read is done.
// It mustn't touch the editor.
extern void (*betweenWork)();
inline void pauseWork() {
    if (betweenWork) betweenWork();
}
class TemplateSet;  // templates.h


// Where the editor's results go: the prototype sends Tidal statements to a
// backend (text), the device calls the scheduler directly.
class EditorOutput {
public:
    virtual ~EditorOutput() {}
    // The slot's selected block (type-checked, Tracker-checked) is to play;
    // false + msg to refuse.
    virtual bool evaluate(const Program& p, int slot, Label& msg) = 0;
    virtual void silence(int slot) = 0;
    virtual void hush() = 0;
    virtual void mute(int slot, bool on) = 0;
    virtual void unmuteAll() = 0;
    virtual void setCps(const Program& p) = 0;  // p.cpsExpr, checked
    // An outside clock sets the tempo (setCps does nothing) / has stopped the
    // music: what is evaluated plays from its next Start on.
    virtual bool tempoFollows() { return false; }
    virtual bool waitsForStart() { return false; }
    // Save the program (File); msg says where or what went wrong.
    virtual bool save(const Program& p, Label& msg) = 0;
    // Steps of evaluated blocks sounding since the last call (node ids of the
    // Program that was evaluated); returns how many were written.
    struct Lit {
        int slot;
        uint16_t node;
        double on, off;  // seconds, the output's clock
        // a function mark (engine.h): the Fn node of an `every`, `sometimes`
        // ... that this event went through, applied or not
        enum Mark : uint8_t { Step, FnOff, FnOn } mark = Step;
    };
    virtual int litSteps(Lit* out, int cap) {
        (void)out, (void)cap;
        return 0;
    }
    // Pages: the project's files by id: page 0.. (its code), kLetsFile,
    // kPageListFile. readFile: text valid until the next call; false with
    // msg empty = no such file (an empty page). writeFile: p's code (a page)
    // or lets (kLetsFile) rendered, or else `text`.
    virtual bool readFile(int id, const char*& text, int& len, Label& msg) {
        (void)id;
        text = "";
        len = 0;
        msg = "";
        return false;
    }
    virtual bool writeFile(int id, const Program* p, const char* text, int len, Label& msg) {
        (void)id, (void)p, (void)text, (void)len;
        msg = "no page files here";
        return false;
    }
    // slot's playing block was loaded again (a page switch: new node ids):
    // map its sounding steps to p.block[slot]
    virtual void relink(const Program& p, int slot) { (void)p, (void)slot; }
    virtual bool pageFiles() const { return false; }  // readFile / writeFile work (else: one page)
    // Perform mode (docs/tidal_perform.md): the slots of the mask play `code`
    // from now on, with what they play in its `silence`'s place; "": back to
    // their own code. Not before cycle `from` (0: at once). Returns the
    // slots that took it; the editor tries the others again.
    virtual uint32_t punch(uint32_t slots, const char* code, int32_t from) {
        (void)code, (void)from;
        return slots;
    }
    // the slots (since the last call) whose `code` was too much for the
    // player: they play their own code until the next punch
    virtual uint32_t punchFailed() { return 0; }
    // where the music is, in cycles; false: not known
    virtual bool clock(int32_t& cycle, float& part, float& cps) {
        (void)cycle, (void)part, (void)cps;
        return false;
    }
    // Time (docs/tidal_time.md): where notes of the slot started in the bar
    // that went by last, a bit per 1/32 of a cycle; 0: not known. The slots of
    // `hold` keep what they have (what they play now isn't their own bar).
    virtual uint32_t notes(int slot, uint32_t hold) { return (void)slot, (void)hold, 0; }
    // a buffer the editor may fill between readFile and writeFile (a let
    // renamed in the other pages' files); nullptr: none
    virtual char* scratch(int& cap) {
        cap = 0;
        return nullptr;
    }
    // ---- instruments (1.2, docs/tidal_instruments.md) ----
    // The sound code calls `name`: a block that names one still loading is
    // grey, missing ones (and ones with no room) are red.
    enum class Sound : uint8_t { Ready, Loading, NoRoom, Missing };
    virtual Sound sound(const char* name) {
        (void)name;
        return Sound::Ready;
    }
    // Look for a missing sound among files ("Find kick..."); false: can't here
    virtual bool canFindSounds() const { return false; }
    virtual void findSound(const char* name) { (void)name; }
    // room for another page's code (Editor::pageSounds / renameSound), nullptr: none
    virtual Program* spareProgram() { return nullptr; }
    // Launch (docs/tidal_launch.md): the switches of the mask's slots that are
    // still to come (a block evaluated with jumpMod) don't, or do now. Returns
    // the slots it worked for (not: the notes are already on their way).
    // Done: they have happened (nothing to do for most outputs).
    enum class Requeue : uint8_t { Cancel, Now, Done };
    virtual uint32_t requeue(uint32_t slots, Requeue how) { return (void)how, slots; }
    // Encoders (docs/tidal_encoders.md): those of `encoders` (bits) moved; the
    // tracks that use them play on with the new values (gEncoders)
    virtual void encodersTurned(uint32_t encoders) { (void)encoders; }
    virtual int encoderPace() { return 50; }  // ms between two of those
    // the MIDI blocks that use them send the control messages that differ from
    // those with the positions `was`, now
    virtual void encoderControls(uint32_t encoders, const EncoderState* was) { (void)encoders, (void)was; }
    // where what plays uses encoder i; false: nowhere, or not known
    // encoder i goes elsewhere: what plays keeps its value there as a number
    virtual void encoderFreeze(int i) { (void)i; }
    virtual bool encoderPlays(int i, EncoderUse& u) { return (void)i, (void)u, false; }
    virtual void betweenPages() {}  // between two pages of those: the music goes on
};

constexpr int kInstrumentSlots = kBankSlots;
// Pages (1.1, docs/tidal_pages.md): a project's code in several .tidal files
// that share the lets (lets.tidal) and the instruments
constexpr int kMaxPages = 32;
constexpr int kPageNameLen = 15;
// the names of a pages.txt (one per line, blanks skipped, at most kMaxPages); returns how many
int parsePageNames(const char* t, int len, char (*names)[kPageNameLen + 1]);
constexpr int kLetsFile = -1;      // EditorOutput::readFile / writeFile ids: the lets
constexpr int kPageListFile = -2;  // the page names, one per line (pages.txt)
constexpr int kPageBanksFile = -3;  // the pages' banks, a letter each (banks.txt)
// a sound named on page `page` (kLetsFile: in a let)
using PageSoundFn = void (*)(void* ctx, int page, const char* name);
constexpr int kMenuMax = 176;
using NodeList = FixVec<uint16_t, 512>;

enum class Action {
    Left, Right, Up, Down,             // navigate siblings / parent / child
    WheelUp, WheelDown,                // change value (or menu selection)
    WheelUpFast, WheelDownFast,        // bigger steps / sample index
    Replace, Wrap, Insert, Delete, Unwrap,
    Undo, Evaluate, Hush, NextSlot, PrevSlot,
    Confirm, Cancel, Save, ToggleTrackerMode,
    Copy, Paste, Home,                 // clipboard, jump to the block's top
    MenuNotes, MenuSamples,            // filtered replace menus
    MenuChords,                        // Shift+Note: chord names on the note at the cursor
    MenuFunctions, MenuControls,       // filtered wrap menus
    Quick1, Quick2, Quick3, Quick4,    // context buttons: brackets / operators
    MenuLaunch,                        // dN / jumpMod / jumpIn for the block
    // v2 (docs/tidal_ui_v2.md): Screen 1-8 structure menus, FX1 / FX2 lists
    Struct1, Struct2, Struct3, Struct4, Struct5, Struct6, Struct7, Struct8,
    MenuModifiers, MenuFx,
    JumpNotes, JumpSamples,            // Note / Instrument: the block's n / s pattern
    NextSounds,                        // Shift+Instrument: the block's next s / drum pattern (stack voices)
    PlayCancel,                        // Delete while Play is held
    SelLeft, SelRight,                 // Shift+Left / Right inside "...": select a run of steps
    JumpCps,                           // Shift+Song: to `setcps` (created if missing) and back
    EditComment,                       // Shift+Config: the block's comment on the keyboard screen
    KbdType, KbdOk, KbdCancel, KbdClear,  // keyboard screen (Screen 1 / 8 / 7 / 2)
    SilenceSlot,                       // Shift+Pattern: the current dN stops (its code stays)
    BlockUp, BlockDown,                // Shift+Up / Down: the previous / next block (its top)
    LineBreak,                         // Shift+Screen 7 (\n) outside "...": a line break before the argument / operator (toggle)
    QuickGain, QuickRoom, QuickDelay,  // Shift+Screen 1-3 (UI v3): # gain 0.9 / # room 0.3 / # delay 0.3
    ToggleCursorMode,                  // Rec (UI v3 D): cursor mode <-> tree mode
    Backspace,                         // Shift+Delete in cursor mode: the token to the left
    QuickShape,                        // Shift+Screen 4 (RC14): # shape 0.3
    StepRepeat, StepWeight,            // Shift+Screen 3 / 4 (RC19): the step at the cursor as x!2 / x@2
    StepFast, StepSlow,                // Shift+Screen 1 / 2 (RC19): x*2 / x/2
    StepStack,                         // Shift+Screen 5 (RC19): , a layer (chord, polyrhythm)
    ToPattern,                         // Shift+Screen 6 (RC19): "" a number as a pattern
    Shift7,                            // Shift+Screen 7 (RC19): \n, or ? on a step, .. at a gap
    UnmuteAll,                         // Pattern held + Screen 8 (RC17 notes)
    MenuTemplates,                     // Shift+Instrument on an empty slot: block templates (templates.h)
    LetsPage,                          // Shift+FX2: the lets page <-> the code (editor_lets.cpp)
    PageNew,                           // Pattern held: the soft key after the last page
    PageRename,                        // Pattern + Shift+Config: the page's name
    PageDelete,                        // Pattern + Shift+Delete: an empty page goes
    PagePrev, PageNext,                // Pattern held, > 8 pages: Screen 1 / 8 scroll the page keys
    MenuLets,                          // Shift+FX1: the lets that fit at the cursor
};
const char* actionName(Action a);
int jogFitTrials();  // trial checks the last function / operator jog list took
bool actionFromName(const char* s, Action& out);

// How many notes the code under node n layers at once, 1 to kMaxVoices (jux,
// off, stack, chords...): what `# voices` should be. editor.cpp
int voicesNeeded(const Program& p, uint16_t n);

enum class SlotState { Empty, Edited, Playing, Error };

// One edit, as data: what a menu item does when it is applied. The editor
// edits its Program in place (docs/tidal_device_editor.md 4b): a menu item is
// tried (applied, type-checked, rolled back) when the menu is built and
// applied again when chosen; the rollback restores the free list, so the
// second time gives the same node ids.
enum class EditKind : uint8_t {
    Replace,     // target := code (mini: mini-notation)
    WrapApp,     // target := code $ target (code = function head)
    WrapList,    // target := code [target, copy]
    WrapOp,      // target := target op code (left) / code op target
    InsertGap,   // a one-step mini code into the "..." gap (seq, pos)
    InsertList,  // an expression into the list gap (seq, pos)
    Launch,      // block target: launch mode / cycles
    ReplaceRun,  // steps pos .. pos+count-1 of "..." seq := the one-step mini code ("" = remove them)
    SetOp,       // operator node target: another operator (library id in launch)
};
struct EditSpec {
    EditKind kind = EditKind::Replace;
    bool mini = false;
    bool left = false;
    uint16_t target = 0;
    uint16_t seq = 0;
    int pos = 0;
    int launch = 0;
    uint32_t cycles = 0;
    Text code;
    Str<4> op;
};

constexpr const char* kFindSoundLabel = "Find ";  // + the name and "..."
constexpr const char* kDrumVoiceLabel = "+ drum voice (stack)";

struct MenuItem {
    Label label;
    EditSpec spec;          // what choosing it does
    uint16_t cursor = 0;    // the cursor afterwards (node ids repeat, see EditSpec)
    bool checked = false;   // tried and type-checked (unchecked items may still go)
    uint16_t order = 0;     // its place in the unfiltered menu
};
using MenuList = FixVec<MenuItem, kMenuMax>;

class Editor {
public:
    // Storage: the Program and the Checkpoint (~74 + ~41 KB) and an undo
    // arena (bytes; a few KB per step). All must outlive the editor.
    Editor(Program& prog, Checkpoint& cp, uint8_t* undoArena, int undoBytes);
    bool loadText(const char* text, int len, Label& err);
    int fileText(char* buf, int cap) const;  // the .tidal file; returns its length
    // Counts every change to the program (edits, undo, comments, loads): the
    // device saves its working copy when it moves (plan 4e).
    uint32_t changes() const { return changes_; }
    int encoderAtCursor() const { return cursor_ && !cps_ ? encoderOf(*prog_, cursor_) : -1; }  // -1: none
    uint32_t encodersMoved() const { return encSeq_; }  // E1(4): the code shows where they stand
    // Encoders in code (editor_encoders.cpp): `clicks` (signed) of encoder i
    // (0-7), `fine` = turned while pushed. A push with the cursor on a number
    // (`code`: the code is on screen) assigns the encoder to it, anywhere else
    // it is the start value and back. pollEncoders: every pass. ms: a clock.
    void turnEncoder(int i, int clicks, bool fine, uint32_t ms);
    void pushEncoder(int i, bool shift, uint32_t ms, bool code = true);
    void pollEncoders(uint32_t ms);
    void setOutput(EditorOutput* o) { out_ = o; }

    void act(Action a);
    // Free typing (1.2, editor_text.cpp): the current block as text with a
    // text cursor; the tree is its last valid version, so the code is valid
    // after every key. Only in text mode (the desktop app; with the keys as
    // pads, and on the Tracker, the cursor stops on tokens: cursor.cpp).
    void setTextMode(bool on);
    bool textMode() const { return textMode_ && cursorMode_; }
    bool typeText(char c);  // false: not a place to type. In a menu: filters it
    bool offerMore(int n);  // lazy menus: looks for n more names that fit; false: done
    bool menuSearching() const { return menuOpen_ && menu_.empty(); }  // nothing to choose yet
    bool offersPending() const { return run_.on; }
    bool typeTab();         // Tab: the selected suggestion (false: none)
    void openHere();        // Ctrl+Space: a menu of all that fits at the text cursor
    bool menuFilterBack();  // Backspace in a filtered menu (false: no filter)
    bool textCutOut();      // Ctrl+X (false: nothing selected)
    enum class TextJump : uint8_t { Home, End, PrevItem, NextItem, All };
    void textJump(TextJump to, bool select);
    void textSync();        // before drawing: the text follows edits made outside act()
    bool textBusy() const;  // Enter / Esc belong to what is being typed
    // for the view: the text shows instead of the block's own rendering
    bool textShown() const { return textMode() && !textLong_ && (textOpen_ || (textKey_ && textKey_ == textKeyNow())); }
    bool textTyping() const { return textShown() && textOpen_; }  // it differs from the tree's
    bool textValid() const { return textOk_; }
    bool textRefused() const { return textBad_; }  // a key was refused because it isn't valid
    uint32_t textVersion() const { return textOpen_ ? textVer_ : 0; }
    const Label& textPrefix() const { return textPre_; }
    const char* text() const { return text_; }
    int textSize() const { return textN_; }
    int textCaret() const { return caret_; }
    int textAnchor() const { return anchor_; }
    bool textAtHead() const { return head_; }  // on the block's own $ (what is typed goes in front)
    bool textHeld(int& held, int& partner) const {  // the bracket the cursor holds
        if (!hold_) return false;
        held = holdLeft_ ? holdOpen_ : holdClose_;
        partner = holdLeft_ ? holdClose_ : holdOpen_;
        return true;
    }
    // the placeholders not taken yet (editor_fields.cpp)
    int textFields() const { return fieldN_; }
    void textField(int i, int& a, int& b) const { a = fields_[i].a, b = fields_[i].b; }
    int partnerOf(int at) const;       // of the bracket at this character (-1: none)
    int typeOffers(int& from) const;   // suggestions (menu(), menuSel()), and where they start
    const Str<24>& menuFilterText() const { return menuWord_; }
    void selectMenu(int i);   // jump to a menu entry (scripted use)
    // Menus are built by trial: every item is applied, type-checked and
    // rolled back. Lazy (the device): openMenu() shows the menu at once and
    // checkMenu() checks up to n more items per main-loop pass, dropping the
    // ones that don't fit; returns how many are still unchecked. Otherwise
    // (the prototype) all items are checked when the menu opens.
    void setLazyMenus(bool on) { lazyMenus_ = on; }
    int checkMenu(int n);
    void gotoSlot(int s);     // select d(s+1) (Shift + pad on the Tracker)
    // Pad number entry: active anywhere in a numeric pattern (Time / Double /
    // Int / Note: a step, a group, the quotes) or on a number argument.
    bool padNumeric() const;
    bool padBool() const;  // in a Bool pattern (acc, slid, time, struct ...): pads 1 / 2 = 0 / 1, pad 48 = ~
    // Entry pads held down (number / instrument pads, by pad index): a pad
    // entered while another is still held adds to a chord, the step before
    // the gap becomes "[a,b,...]" (and the block gets `# voices 3`).
    void entryPadDown(int pad);
    void entryPadUp(int pad);
    // A key of a MIDI keyboard (docs/tidal_typing.md): in the "..." of a note
    // pattern its name goes in where a pad's number would (60 = c5), inside
    // `scale` its step. Anywhere else nothing
    // changes. Held keys make a chord, as held pads do.
    void noteKeyDown(int note);
    void noteKeyUp(int note);
    void noteKeysUp();
    bool cursorInt(int& v) const;  // current value, if a whole number / note
    bool cursorRest() const;
    // Replace the value at the cursor (rest: ~), then select the next step's
    // value, or append a copy at the end of the sequence (Delete removes it).
    void enterNumber(int v, bool rest = false);
    // Instrument mode: in an s / sound pattern the 48 pads are instrument
    // slots (samples_), entered the same way.
    bool padInstruments() const;
    int cursorInstrument() const;  // slot of the sample at the cursor, or -1
    bool cursorOnSample() const;   // on a name in an s pattern (Instrument: the sample menu)
    // Insert would arm a new block (the cursor on a block's top), and armed:
    // the next slot pad adds a block for that dN above this one
    bool insertAddsBlock() const;
    bool newBlockArmed() const { return newBlockArmed_; }
    void enterInstrument(int slot);
    // instrument slot names (48 of the bank shown, "" = empty), for pads and menus
    const char* instrument(int i) const { return i >= 0 && i < kInstrumentSlots ? samples_[i] : ""; }
    void setInstrument(int id, const char* name);  // id: bank * 48 + slot
    // ---- instrument banks (editor_banks.cpp) ----
    int bank() const { return bank_; }  // the bank shown (the page's, unless Instrument is held)
    int bankUsed(int b) const;
    const char* bankSound(int id) const { return banks_[bankOf(id)][bankSlot(id)]; }  // id 0 .. 383
    const char* cursorSound() const { return cursorOnSample() && !midiSlot() ? prog_->str((int)prog_->at(cursor_).a) : nullptr; }
    int findSound(const char* name) const;  // its id, the bank shown first; -1
    void setPageBank(int b);
    void stepBank(int d);  // the next / previous bank for the page
    // Instrument is a modifier while held: Screen 1-8 = the banks (the page's
    // from then on), a pad = that slot's sound into the code (the page keeps
    // its bank). A short press acts on release, as before 1.2 on press.
    void instrDown();
    void instrUp();
    void instrCancel();                      // the screen is left meanwhile
    void instrLooked() { instrUsed_ = true; }  // held a while: no short press any more
    bool instrHeld() const { return instrHeld_; }
    void pressBankKey(int b);
    void borrowInstrument(int slot);
    // Every page's sample blocks and the lets: the names given to s / sound
    // (a name used twice comes twice). False: a page couldn't be read.
    bool pageSounds(PageSoundFn fn, void* ctx);
    // `from` is now called `to`, in the code of every page; false: not in all of it
    bool renameSound(const char* from, const char* to);
    EditorOutput::Sound soundState(const char* name) const { return out_ ? out_->sound(name) : EditorOutput::Sound::Ready; }
    // MIDI identity names (docs/tidal_midi_identities.md): on MIDI blocks the
    // s pattern names a device, so pads / menus / jog offer these instead
    void setMidiIdentity(int i, const char* name);
    const char* midiName(int i) const { return i >= 0 && i < kInstrumentSlots ? midiNames_[i] : ""; }
    // The identities themselves (their parameters' ranges and which device
    // has which, for the # / FX2 menus on MIDI blocks); nullptr = none.
    void setIdentities(const IdentitySet* ids) { ids_ = ids; drumValid_ = false; encoderIdentities(ids); }
    // Block templates (Templates.txt, templates.h); nullptr = none
    void setTemplates(const TemplateSet* t) { tpl_ = t; }
    // the cursor is on an empty slot / the new-block placeholder (Shift+Instrument: templates)
    bool onEmptySlot() const { return !cps_ && slot_ != kLetSlot && emptyRowIndex() >= 0; }
    // the lets page (Shift+FX2): the code view shows the lets, slot() is kLetSlot
    bool letsPage() const { return slot_ == kLetSlot; }
    int bareLetPads() const;  // in a bare "..." let: pads enter 1 numbers, 2 instruments; 0 not in one
    // ---- pages (editor_pages.cpp) ----
    int pageCount() const { return pages_; }
    int page() const { return page_; }
    const char* pageName(int i) const { return i >= 0 && i < pages_ ? pageNames_[i] : ""; }
    bool pagePlaying(int i) const;  // a block of page i plays (Pattern held: the soft keys, the tabs)
    // slot s plays a block of another page (its blocks here aren't the playing one)
    bool playsElsewhere(int s) const { return s >= 0 && s < kSlots && playPage_[s] >= 0 && playPage_[s] != page_; }
    // the project through the output's files: the page names, the lets, page 1
    bool loadProject(Label& err);
    void gotoPage(int i);  // this page's code (and the lets) written, page i loaded
    bool writePages(Label& msg);  // this page, the lets and the names to the output's files
    // Pattern held: soft key k (0-7) -> a page (>= 0), kPageKeyNew, kPageKeyPrev / Next, or kPageKeyNone
    static constexpr int kPageKeyNone = -1, kPageKeyNew = -2, kPageKeyPrev = -3, kPageKeyNext = -4;
    int pageKey(int k) const;
    void pressPageKey(int key);  // a pageKey() value
    // the current block is a MIDI track's (mN; the lets count as sample code)
    bool midiSlot() const { return slot_ >= kSampleSlots && slot_ < kSlots; }
    // the setcps line, when the view shows it (not on the lets page)
    uint16_t cpsRoot() const { return slot_ == kLetSlot ? 0 : prog_->cpsExpr; }
    // pad i's name in the current block's s pattern (an instrument, or on a
    // MIDI block an identity)
    // the cursor onto the block's k-th s / sound / drum pattern (-1: the
    // last drum pattern), its first step
    void cursorToSoundPattern(int k);
    const char* padSound(int i) const { return i >= 0 && i < kInstrumentSlots ? sounds()[i] : ""; }

    // ---- perform mode (perform.h, editor_perform.cpp) ----
    bool performOpen() const { return perfOpen_; }
    void perfKey(int key, bool shift);  // kPerfPad0 ...
    void perfRelease(int pad);
    void perfWheel(int n);
    bool perfIn(int s) const { return perfIn_ >> s & 1; }
    const PerfMove* perfMoves() const { return perfOn_; }     // by column
    const PerfMove* perfPrepared() const { return perfNext_; }
    int perfWhen() const { return launchOpen() ? launchWhen_ : timeOpen() ? timeWhen_ : perfWhen_; }
    bool perfMuting() const { return perfMute_; }  // Rec: the Screen keys mute
    void setMoves(const MoveSet* m);  // the user's own (nullptr: none); every editor's
    int perfBar() const { return perfBar_; }  // 0-3, -1 not known
    bool perfDropping() const { return perfDrop_ > 0; }
    // its other page, Launch (editor_launch.cpp)
    bool launchOpen() const { return perfOpen_ && perfPage_ == PerfPage::Launch; }
    LaunchCell launchCell(int pad, Str<24>& name) const;
    int launchWait(int& queued) const;  // bars to the next switch, how many tracks
    uint32_t launchPages() const;  // the pages it shows (bits), 0: not open: their sounds are loaded
    bool launchMidi() const { return launchOpen() && launchMidi_; }  // the columns are m1-m8
    bool launchSaving() const { return launchSave_; }
    // and Time (editor_time.cpp)
    bool timeOpen() const { return perfOpen_ && perfPage_ == PerfPage::Time; }
    int timeRow(int row) const { return timeRow_[row]; }  // its track, -1 none
    const TimePart& timeOf(int slot) const { return time_[slot]; }
    uint32_t timeNotes(int row) const { return timeNotes_[row]; }  // a bit per 1/32 of the bar
    int timeHead(int row) const { return timeHead_[row]; }         // where the track is, in 1/32, -1 not known
    bool timeLit(int pad) const;
    int timeRoll(int when) const { return timeRoll_[when]; }  // 1/64; 0 loop, 255 jump
    int launchBars(int when) const { return kLaunchBars[perfKeys_[when]]; }
    void setPerfKeys(const uint8_t* k) { perfKeys_ = k; }  // kPerfKeys settings, kept by the caller
    uint32_t perfShown() const { return perfShown_; }  // counts what its screen shows

    // state for the view
    const Program& prog() const { return *prog_; }
    int slot() const { return slot_; }
    uint16_t cursor() const { return cursor_; }
    bool menuOpen() const { return menuOpen_; }
    const Label& menuTitle() const { return menuTitle_; }
    const MenuList& menu() const { return menu_; }
    int menuSel() const { return menuSel_; }
    const Label& message() const { return message_; }
    // n jog detents at once (the device folds a fast spin into one call per
    // main-loop pass): a number moves n steps in ONE edit; lists (samples,
    // functions, menus ...) move n places (at most 8 per call)
    void jog(int n, bool fast);
    // The empty placeholder ("dN (empty ...)": a slot with no block, a new
    // dN block not started yet, a block whose code was deleted): its row in
    // the block list (it goes before block i), or -1 when the cursor isn't on one.
    int emptyRowIndex() const;
    bool messageIsError() const { return messageError_; }
    // A message from outside the model (a file that didn't load ...).
    void showMessage(const Label& m, bool isError) { message_ = m; messageError_ = isError; }
    SlotState slotState(int s) const { return state_[s]; }
    // Play is a modifier (v2, docs/tidal_ui_v2.md): pads pressed while it is
    // held mute / unmute their dN (Shift+Play: solo); released with no pad
    // pressed: unmute all (Shift+Play: hush); Delete while held cancels.
    void playDown(bool shift);
    void playUp();
    void unmuteAll();
    bool playHeld() const { return playHeld_; }
    void mutePad(int slot);
    bool muted(int s) const { return muted_[s]; }
    // Gap cursor (v2 step 5): between the steps of a "..." sequence; 0 = on
    // a node (cursor()). gapPos 0 = before the first step, count = after the last.
    uint16_t gapSeq() const { return gapSeq_; }
    // A run of steps selected with Shift+Left / Right (Shift+arrows inside
    // "..."): from selFirst() to selLast(), siblings in one sequence; 0 = none.
    uint16_t selFirst() const;
    uint16_t selLast() const;
    bool canSelect() const;  // the cursor (or the gap) is on a step of a "..." sequence
    // The cursor is on an operator's symbol (`#`, `|+` ...: Left / Right stop
    // there between its operands); jog / Replace change the operator.
    bool onOperator() const {
        if (!onOp_ || !cursor_) return false;
        const Node& n = prog_->at(cursor_);
        return n.kind == Kind::Op || (n.kind == Kind::App && (n.flags & kDollar));
    }
    // The operands either side of the symbol at the cursor: an operator's two,
    // or the last argument before `$` and the pattern after it (UI v3: `$` is
    // selectable like `#`). False if the cursor isn't on a symbol.
    bool operatorSides(uint16_t& l, uint16_t& r) const;
    // Several blocks per dN (v2 step 6): the block dN last evaluated (0 = none)
    uint16_t playingBlock(int s) const { return playing_[s]; }
    Text perfCodeOf(int s, bool voices) const;  // everything around track s, `silence` in its place; "": nothing
    // Per-event highlighting: steps of playing blocks lit while their
    // events sound (backends that report them: engine). pollHighlights()
    // drains the backend; true if what is lit may have changed.
    struct LitStep {
        int slot;
        uint16_t node;
        double on, off;  // steadySeconds()
    };
    bool pollHighlights(double now);
    // Functions that do something only sometimes (engine.h, condFn), by the
    // marks on the notes: every, whenmod, within ... are on from the first
    // note they changed to the next one they passed as it was (Lit / Dim: the
    // change itself is dimmed); sometimes ... light with each note they
    // changed and fade out. None: nothing known yet, or not such a function.
    enum class FnShow : uint8_t { None, Dim, Fade, Lit };
    static constexpr double kFnFade = 0.2;  // seconds
    struct FnLit {
        uint16_t node;
        uint8_t slot;
        bool perNote;
        bool on;         // !perNote: the last mark that counted
        double off;      // the end of the last changed note
    };
    const FixVec<FnLit, 64>& fnLits() const { return fnLit_; }
    FnShow fnShow(int slot, uint16_t node, double now) const;  // slot kLetSlot: whichever slot plays it
    uint32_t fnDims() const { return fnDims_; }  // counts the changes of what is dimmed (the text's colours)
    // The evaluate flash (UI v3 C): the block flashed (green: accepted, red:
    // refused) and whether it shows at `now` (pollHighlights times it).
    static constexpr double kFlashSeconds = 0.15;
    uint16_t flashBlock() const { return flashBlk_; }
    bool flashOk() const { return flashOk_; }
    bool flashOn(double now) const { return flashBlk_ && flashStart_ >= 0 && now - flashStart_ < kFlashSeconds; }
    const FixVec<LitStep, 512>& litSteps() const { return lit_; }
    // every step lit since the last clearLitSeen() (headless reports)
    const FixVec<LitStep, 1024>& litSeen() const { return litSeen_; }
    void clearLitSeen() { litSeen_.clear(); }
    int gapPos() const { return gapPos_; }
    // `setcps` (Shift+Song): the cursor is in its expression; jog / Replace
    // edit it, Play sends it, Shift+Song or a slot pad goes back.
    bool onCps() const { return cps_; }
    bool cpsSent() const;  // the setcps shown is the one last sent
    // Keyboard screen (the Tracker's naming keyboard, keyboard.h): editing
    // the last comment line above the current block.
    bool keyboardOpen() const { return kbdOpen_; }
    const Label& kbdText() const { return kbdText_; }
    int kbdPos() const { return kbdPos_; }     // text cursor
    int kbdSel() const { return kbdSel_; }     // highlighted key
    bool kbdCaps() const { return kbdCaps_; }
    bool kbdKeyOk(int key) const;  // the key types something allowed here (a let name: letters / digits)
    const Label& kbdTitle() const { return kbdTitle_; }
    void kbdKey(int key);                      // a key's pad pressed
    bool trackerMode() const { return trackerMode_; }
    Label cursorInfo() const;
    // Context buttons (Screen 5..8): inside "..." brackets [ ] < > { }%4 (3,8),
    // on a pattern # <last control>, |+, |*, <~. Empty label: nothing here.
    Label quickLabel(int i) const;
    Label shift7Label() const;  // Shift+Screen 7 by context: "?" / ".." / "\\n"
    // Cursor mode (UI v3 D, Rec toggles; on at boot): Left / Right go token
    // by token through the block's text, Up / Down by line and column (past
    // the first / last line: the blocks around), Delete / Shift+Delete the
    // token under the cursor / to its left, Insert by position ($ in front
    // of a function name or the block's start, # behind anything else).
    // Edits are the tree mode's (cursor.cpp).
    bool cursorMode() const { return cursorMode_; }
    // the code view's columns: cursor mode's Up / Down go by the rows it
    // wraps a block into (wrap.h); 0 = by line breaks only
    void setWrapCols(int cols) { wrapCols_ = cols > 0 ? cols : 0; }
    void setCursorMode(bool on);
    // the bar before the block's pattern (cursor mode; Insert: a $ function in front)
    bool headGap() const { return headGap_; }
    // cursor mode: the character a bar cursor stands before (the start of
    // the pattern, or an operator / `$`); false: no bar of that kind
    bool cursorBarChar(int& at) const;
    // Cursor mode, on a bracket / quote / modifier symbol / the dN: just
    // that token's characters [a, b) are the cursor, and its partner (the
    // other bracket or quote; pa == pb: none) is marked (RC13 user). False:
    // the cursor is the whole node. Characters of the rendered block.
    bool cursorTokenChars(int& a, int& b, int& pa, int& pb) const;

private:
    // ---- cursor mode (cursor.cpp) ----
    bool cursorMode_ = false;
    enum : uint8_t { kTokNode, kTokSym, kTokTop, kTokGap, kTokHead, kTokPre };
    struct Tok {
        uint16_t start, end;  // characters of the rendered block
        uint16_t node;
        uint16_t line, col;   // hard line (line breaks) and column of start
        uint16_t pos;         // kTokGap: the gap's position in its sequence (node)
        uint8_t kind;         // kTokNode: select node; kTokSym: its operator symbol; kTokTop: the block's
                              // top; kTokGap: a gap between steps of "..." (node = the sequence);
                              // kTokHead: the bar before the expression (node = its root);
                              // kTokPre: the bar before an operator / `$` (node = it)
    };
    static constexpr int kTokText = 4096, kTokMax = 1024;
    // scratch (SDRAM on the device, with the editor): the current block
    // rendered with spans, each character's deepest node, the tokens
    mutable Span tokSpans_[kMaxNodes];
    mutable char tokText_[kTokText + 1];
    mutable uint16_t tokOwner_[kTokText];
    mutable Tok toks_[kTokMax];
    struct Gap {
        uint16_t at, seq, pos;  // the character it stands before
    };
    static constexpr int kGapMax = 512;
    mutable Gap gaps_[kGapMax];
    mutable int gapN_ = 0;
    void tokGaps(uint16_t n) const;
    bool headGap_ = false;  // cursor mode: the bar before the block's expression (cursor_ = its root)
    bool preSym_ = false;   // cursor mode: the bar before an operator / `$` (cursor_ = that node; RC17 notes)
    mutable int tokN_ = 0, tokLines_ = 0;  // tokens' line / col: screen rows (wrapCols_)
    int wrapCols_ = 0;
    // kept while the code / block don't change (layout asks every frame);
    // only the spans the last render wrote are cleared (no 16 KB memset)
    mutable bool tokValid_ = false;
    mutable uint32_t tokKey_ = 0;
    mutable uint16_t tokUsed_[kMaxNodes];
    mutable int tokUsedN_ = 0;
    void tokRecord(uint16_t n) const;
    uint16_t tokAt_ = 0xFFFF;  // the current token's first character (tells '[' from ']')
    int buildTokens() const;   // the current block's tokens (0: none)
    void tokOwners(uint16_t n, int len) const;
    int tokenIndex() const;    // the token the cursor is on (-1: none)
    void setToken(int i);
    int tokenNear(int line, int col) const;
    void cursorMove(int dir);  // Left / Right
    void cursorLine(int dir);  // Up / Down
    void cursorSettle();       // after an action: onto a token
    void cursorDelete(bool back);
    void cursorInsert();
    bool spliceGroup();
    void stepSuffix(char op);  // step marks: x*2 x/2 x!2 x@2 x?0.5 (Shift+Screen 1-4, 7)
    void stepStack();          // Shift+Screen 5: , (a layer: chord / polyrhythm)
    void toPattern();          // Shift+Screen 6: "" (a number as a pattern)
    void shift7();             // Shift+Screen 7: \n / ? on a step / .. at a gap
    uint16_t keyStep() const;  // the step the step keys act on (0: none)
    uint16_t headOf(uint16_t n) const;  // n is a function name: the application it heads (else 0)
    uint16_t controlTarget() const;     // where `# ...` goes (the top of the operator chain)
    uint16_t controlAfter(uint16_t n) const;  // Screen 2 / FX2: what a new `# ...` wraps (after the control at n)
    uint16_t blockEnd() const;          // the pattern at the end of the current block (past its `$`s)
    void pasteOperator();               // paste a copied `# gain 0.9` (clipOp_)

    void info(const Label& m) { message_ = m; messageError_ = false; }
    void error(const Label& m) { message_ = m; messageError_ = true; }
    // In-place edits: beginEdit() opens a checkpoint around the current block
    // and setcps; the edit then changes *prog_ directly; endEdit() type-checks
    // and keeps it as one undo step (a packed checkpoint), or rolls it back
    // and reports the error. abortEdit() rolls back silently.
    bool beginEdit();
    bool endEdit(uint16_t cursor, bool check = true);
    void abortEdit();
    uint16_t applySpec(const EditSpec& s);           // inside an open edit; 0 = doesn't apply
    bool trySpec(const EditSpec& s, uint16_t& nn);   // apply, check, roll back
    bool openSpec(const EditSpec& s, uint16_t& nn);  // apply, check, leave open (endEdit later)
    bool doSpec(const EditSpec& s, uint16_t& nn);    // apply, check, keep
    bool recheck(Program& p, Text& err) const;
    bool trackerBefore_ = true;  // Tracker mode held before the open edit
    uint16_t exprRoot() const;
    void enterSlot(int s);
    void gotoSlotTree(int s);

    void navigate(Action a);
    bool chordHere() const;
    bool entryDone(uint16_t seq0, int pos0);  // after a pad entry: start a chord there
    void chordAdd(const Text& code, const Label& label);
    void ensureVoices();
    int voicesBefore_ = 1;  // what the block's code needed when the open edit began
    int voicesAdded_ = 0;   // an edit raised / added `voices` to this (the message says so)
    void raiseVoices();
    void noteVoices() {
        if (!voicesAdded_ || messageError_) return;
        Label m;
        m.printf("  (+ # voices %d: overlapping notes)", voicesAdded_);
        message_ += m;
        voicesAdded_ = 0;
    }
    void openChords();
    bool flow(bool right, uint16_t from);  // Left / Right past the end of a leaf / sequence
    void flowInto(bool right, uint16_t n);
    void wheel(int dir, bool fast);
    void openReplace();
    enum class WrapMode { All, Functions, Controls, Dollar, Modifiers, Fx, Ops };
    void openStruct(int i);   // Screen 1-8: $ # [] <> {} () | |+
    void openMini(int k);     // [] <> {} () | around the step(s)
    void wrapMini(int k);     // [] <> {} (): at once, no menu (RC19 notes)
    void jumpControl(bool notes);  // to the block's n / s pattern (adds it if missing)
    void nextSoundPattern();       // Shift+Instrument: the next s / sound / drum pattern of the block
    // "+ drum voice (stack)": the edit that adds a drum voice after the one at
    // the cursor (a stack of them); false if not in a drum pattern
    bool drumVoiceSpec(EditSpec& out) const;
    void openWrap(WrapMode mode);
    void openNotes();
    void openLaunch();
    void openSamples();
    void openTemplates();
    void addReplaceItems(MenuList& items, const Label& label, const Text& code,
                         bool mini);
    void ensureBlock();
    void dropEmptyBlocks();
    int emptyPos_ = -1;     // where the empty placeholder row sits (block list index; -1: slot order)
    int padAgain_ = -1;     // the slot pad pressed last, if nothing else came after it
    void blockStep(int dir);
    void duplicateBlock();
    void toggleBreak();
    void quickControl(const char* rhs);
    uint16_t addedValue(const EditSpec& s, uint16_t nn) const;
    int jogMul_ = 1;  // jog(): detents folded into one numeric step
    bool tryUnwrap();
    Text joinSteps(uint16_t seq, int pos, int n, const char* sep) const;
    void actOne(Action a);  // blocks with no code once no menu needs them (Cancel, Undo)
    void doCopy();
    void quick(int i);
    void doPaste();
    void doDelete();
    void doInsert();
    void enterStep(const Text& miniCode, const Text& exprCode, const Label& label);
    void deleteNode();  // remove / hole the cursor node (Delete outside "...")
    void doUnwrap();
    void evaluate();
    MenuList& menuBuild();  // clears the menu storage for a new menu; items are only collected
    void sortMenu(MenuList& items, int from = 0);  // alphabetical (function / control menus)
    MenuItem menuTmp_;
    bool openMenu(const Label& title);  // checks (or starts checking) and opens; false if empty
    bool buildOnly_ = false;            // while building: try* fill the spec without trying it
    bool lazyMenus_ = false;
    int menuNext_ = 0;                  // first item not checked yet
    void wheelFn(int dir);
    // the functions / operators that fit at the jog's spot (wheelFn / wheelOp)
    void jogFits(bool op);
    FixVec<int16_t, 256> fits_;
    bool fitValid_ = false, fitOp_ = false;
    uint16_t fitNode_ = 0;
    uint32_t fitChanges_ = 0;

    // candidate helpers: build a copy with the cursor node replaced by parsed
    // code (expression or mini-notation). Returns null if it doesn't check.
    // (filling `spec` with the edit when it fits)
    bool tryReplace(const Text& code, bool mini, uint16_t& newNode, EditSpec* spec = nullptr);
    bool tryWrapApp(const Text& head, uint16_t& newNode, EditSpec* spec = nullptr);
    // x -> `fn [x, x]` (stack / cat / fastcat), cursor on the copy
    bool tryWrapList(const char* fn, uint16_t& newNode, EditSpec* spec = nullptr);
    bool tryWrapOp(const char* op, const Text& rhs, bool xOnLeft, uint16_t& newNode,
                   EditSpec* spec = nullptr);
    Text renderNode(const Program& p, uint16_t n) const;
    bool isTransparent(const Program& p, uint16_t n) const;

    // ---- free typing (editor_text.cpp) ----
    static constexpr int kTextMax = 2047, kOffers = 16;
    char text_[kTextMax + 1] = {};      // what is shown
    char textAlt_[kTextMax + 1] = {};   // scratch: a trial, the text before
    char textFill_[kTextMax + 1] = {};  // scratch: with the missing steps as ~
    int textN_ = 0, caret_ = 0, anchor_ = 0;  // selected: between caret and anchor
    Label textPre_;                     // "d1 $ "
    Label textErr_;                     // why it isn't valid
    uint32_t textKey_ = 0, textChg_ = 0, textVer_ = 0;  // the code textLoad() read; typed changes
    bool head_ = false;                 // the stop left of the pattern (caret 0)
    int textCol_ = -1;                  // the column Up / Down keep
    int textVoices_ = 1;                // voices the block needed before the typing
#if TC_FREE_TYPING
    bool textMode_ = false;
#else
    static constexpr bool textMode_ = false;  // the compiler drops the code behind it
#endif
    bool textOpen_ = false;   // typed text that isn't settled yet
    bool textNew_ = false;    // it isn't in the tree yet
    bool textOk_ = true, textBad_ = false, textLong_ = false;
    bool wordOpen_ = false, opOpen_ = false;  // the item at the cursor is still being typed
    bool autoSp_ = false, autoDollar_ = false, typedSp_ = false;  // what was added with it
    bool selShift_ = false;   // selected with Shift (else: the item the arrows are on)
    bool selNew_ = false;     // the selection is an example value just inserted
    bool offers_ = false, picked_ = false;
    bool hold_ = false, holdLeft_ = false;    // a bracket held by the cursor
    int holdOpen_ = 0, holdClose_ = 0;
    bool menuText_ = false;   // the open menu is openHere()'s
    int menuTotal_ = 0;       // items of the filtered menu (0: not filtered yet)
    Str<24> menuWord_;
    // placeholders (editor_fields.cpp): arguments that still hold a suggestion
    static constexpr int kFields = 12;
    static constexpr int kArgName = -1;  // Field::arg: the control's name in `# crush 4` (id: the control)
    struct Field {
        int16_t a, b;  // characters of text_
        int16_t id;    // the function
        int8_t arg;
    };
    Field fields_[kFields] = {};
    int fieldN_ = 0;
    Field cur_ = {};         // the placeholder being typed over: what stands there now
    bool curOn_ = false;
    bool fieldPop_ = false;  // the suggestions are a field's choices
    bool holesOk_ = false;   // textTry: ?? may stand for an argument
    static int fnArgs(int id);
    static const char* fieldTypeName(int id, int arg);
    bool fieldChoice(int id, int arg, int at, int i, Text& out, Label& note) const;
    bool fieldFirst(int id, int arg, Text& out) const;
    bool controlUsual(int id, const Text& op, Text& out) const;
    Text fieldOp(int at, bool name) const;
    static Label fieldLabel(const Text& code, const Label& note);
    void fieldAdd(int id, int arg, int a, int b);
    void fieldDrop(int i);
    void fieldNest(int a, int b);
    bool fieldNeedsMore() const;
    void fieldClose();
    bool fieldFits(int a, int b, const Text& code);
    void fieldsFill(int a, int b, int id);
    void fieldsShift(int at, int n);
    int fieldAt(int a, int b) const;
    void fieldGo(int i);
    bool fieldNext();
    void fieldDone(int b);
    void fieldTake(const Text& code, int a, int b);
    void fieldsMap(const char* old, int oldN, bool fromEnd);
    bool offerFn(int a, int b, const char* form, int id, int args);
    void textWrapFn(const EditSpec& s);
    bool clipText_ = false;   // clip_ was copied from the text
    struct TextWas {
        uint32_t key, changes;
        uint16_t cursor, gap;
        int gapPos;
        bool menu;
    };
    TextWas textWas() const;
    uint32_t textKeyNow() const;
    void textLoad();
    void textFromCursor(bool changed);
    void textToCursor(bool gap);
    void textStop();
    void textClose();
    void textStopSpans();
    bool inString(int at) const;
    bool textPut(int at, const char* s);
    void textCut(int a, int b);
    void textTouched();
    int textFilled(const char* t, int n, char* out) const;
    bool textTry(const char* t, int n, bool keep);
    void textChanged();
    bool textSettle(bool voices = true);
    bool textLeave(bool gap = true);  // before a key from outside act(); false: the text isn't valid
    int textMap(const char* from, int at) const;
    int slotAfter(int b) const;
    bool itemAfter(int at, int& a, int& b) const;
    bool itemBefore(int at, int& a, int& b) const;
    void textMove(int dir, bool select, bool word);
    void textRow(int at, int& row, int& col, int& rows);
    int textPlace(int row, int col);
    void textLine(int dir);
    void textCaretInfo();
    int stepEnd(int i) const;
    void holdStart(int open, int close, bool left);
    void holdInfo();
    void holdMove(int dir);
    bool textReady();
    bool textStart();
    void typeKey(char c);
    bool typeOver(char c);
    void typeStep(char c, bool word, bool sp);
    void typeCode(char c, bool word, bool op, bool sp);
    void textErase(int a, int b);
    void textDelete(bool back);
    bool offer(int a, int b, const Text& code, bool trial);
    Label stringOwner() const;
    void offerNames(int a, int b, int most, bool pin = false);
    void offerFits(int a, const Str<24>& f);
    // a search for the names that fit, a step at a time
    static constexpr int kSigs = 40;
    struct {
        bool on = false;
        bool pin = false, pins = false;  // the wheel's names stand first; so in this menu
        bool menu = false;  // for openHere()'s menu, in its order (else suggestions)
        int16_t a = 0, b = 0, n = 0, most = 0;  // the word [a, b), n typed characters of it
        int16_t len = 0, id = 0;   // suggestions: the next name
        int16_t exact = -1;        // the menu: the name typed, found first
        int16_t last = -1;         // the menu: the last one, by name
        uint8_t level = 0;
        Str<24> filter, good;  // good: the last one with a name that fits
        uint32_t ver = 0;
        struct {
            const char* sig;
            uint8_t kind;
            int8_t form;  // the form that fitted, -1 none
        } sig[kSigs] = {};
        int sigN = 0;
    } run_;
    void offerStart(int a, int b, int most, bool pin = false);
    bool offerStep();
    int offerNext(int last) const;
    template <class F>
    bool offerForms(const char* sig, int kind, int count, bool control, F&& form);
    bool offerPlace(Text& lead, Text& tail) const;
    void offerName(const char* sig, int kind, const Text& name, const Text& arg, bool control);
    void offerLet(const char* name);
    void offerLib(int id);
    void offersInfo();
    void menuSearch(int a, int b);
    void menuNothing();
    int callEnd(uint16_t fn, int b);
    void menuOpened(const char* title);
    void suggest();
    void offersClose();
    void offerTake(int i);
    bool menuShow(const Str<24>& f);
    void menuFilter(char c);
    bool textAct(Action a);
    void typePaste();
    void textDrop();
    void textDiff();
    void textAfter(const TextWas& was, Action a);
    int blockVoices() const;

    Program* prog_;
    Checkpoint* cp_;  // the open edit's checkpoint
    // undo steps, newest last: 'C' + a packed checkpoint, or 'M' + block
    // index (4 B) + the comment before (comments aren't in checkpoints)
    // a ring in the caller's arena: each step = 4-byte length + bytes
    uint8_t* undoArena_;
    int undoCap_, undoHead_ = 0, undoBytes_ = 0, undoCount_ = 0;
    uint8_t* reserveUndo(uint8_t tag, int payload);  // room for a new step (null: too big)
    bool popUndo(uint8_t& tag, const uint8_t*& data, int& len);
    int slot_ = 0;
    uint16_t cursor_ = 0;
    bool menuOpen_ = false;
    Label menuTitle_;
    bool menuVoices_ = false;  // applying the menu's item also adds `# voices 3`
    uint64_t heldPads_ = 0;    // entry pads held down
    uint32_t heldKeys_[4] = {};  // and a MIDI keyboard's keys
    bool entryHeld() const { return heldPads_ || heldKeys_[0] || heldKeys_[1] || heldKeys_[2] || heldKeys_[3]; }
    void enterValue(const Text& mini, const Text& expr);
    FixVec<Str<24>, 8> chord_;  // the held chord's steps, in order
    uint16_t chordSeq_ = 0;    // the gap after the chord step
    int chordPos_ = 0;
    MenuList menu_;
    int menuSel_ = 0;
    bool menuTouched_ = false;  // a key reached the open menu
    bool menuChecking_ = false; // a lazily checked menu has unchecked items (message says so)
    // The last fully checked lazy menu (UI v3 A3): reopened at the same place
    // with no edit in between, its surviving items need no checking again.
    // Checked menus remembered by type context (user's idea after RC13,
    // done after RC23): the same menu where the target and its surroundings
    // have the same types is instant, in any block; applying still checks.
    static constexpr int kMenuCache = 8;
    struct MenuCache {
        uint32_t key;
        uint32_t used;  // last use (replace the oldest)
        int count;
        uint32_t label[kMenuMax];  // survivors' label hashes
    };
    MenuCache menuCache_[kMenuCache] = {};
    uint32_t menuUse_ = 0;
    uint32_t menuKey_ = 0;
    uint32_t menuKeyNow() const;
    void applyMenuItem(int i, bool wasOnOp);
    Label message_;
    bool messageError_ = false;
    EncoderUse encoderUseOf(int i);
    Label encoderInfo(int i, const EncoderUse& u) const;
    void encoderMoved(int i, uint32_t ms);
    uint16_t encoderPlace(float& value) const;
    void encoderHere(int i, uint16_t n, float value, bool move, uint32_t ms);
    void encoderAway(int i, uint16_t n);
    void encoderUndo(const uint8_t* step);
    void encodersLoaded();
    void encodersFromText(uint16_t root, const EncoderTyped* t, int n);
    EncoderState encSent_[kEncoders] = {}, encWas_[kEncoders] = {};  // what the last control messages were made with, and those before
    int encStep_ = -1;  // the next undo step keeps this encoder's position too
    uint32_t encSeq_ = 0, textSeq_ = 0;
    EncoderState encText_[kEncoders] = {};  // where they stood in the typed text
    uint32_t encNew_ = 0, encCc_ = 0, encAgain_ = 0;       // encoders: to requeue, to send, to send once more
    uint32_t encNewMs_ = 0, encCcMs_ = 0, encMs_ = 0;
    bool encSave_ = false;
    SlotState state_[kAllSlots];
    bool muted_[kAllSlots] = {};
    uint16_t playing_[kAllSlots] = {};
    FixVec<LitStep, 512> lit_;  // up to kLitSrc steps per note (UI notes 2026-11-22: every pattern lights)
    double litPolled_ = 0;  // the last pollHighlights() time
    struct FnMark {
        uint16_t node;
        uint8_t slot;
        bool on;
        double at, off;
    };
    FixVec<FnMark, 128> fnMarks_;  // not due yet (a backend may tell ahead), in time order per slot
    FixVec<FnLit, 64> fnLit_;
    uint32_t fnDims_ = 0;
    bool applyFnMark(const FnMark& m);
    void clearFnLits(int slot);  // -1: all
    uint16_t flashBlk_ = 0;
    bool flashOk_ = true, flashPending_ = false, flashShown_ = false;
    double flashStart_ = -1;
    void flash(uint16_t blk, bool ok) {
        flashBlk_ = blk;
        flashOk_ = ok;
        flashPending_ = true;
    }
    bool cps_ = false;
    uint32_t changes_ = 0;
    void jumpCps();
    bool kbdOpen_ = false, kbdCaps_ = false;
    Label kbdText_, kbdTitle_;
    int kbdPos_ = 0, kbdSel_ = 0, kbdBlock_ = -1, kbdMax_ = 0;
    void openCommentKeyboard();
    bool kbdRename_ = false;  // the keyboard renames a let (not a comment)
    bool kbdPage_ = false;    // the keyboard renames the page
    // pages
    char pageNames_[kMaxPages][kPageNameLen + 1] = {};
    int pages_ = 1, page_ = 0, pageScroll_ = 0;
    int8_t playPage_[kSlots] = {};  // the page of the block slot s plays when that isn't page_ (-1: none)
    uint8_t playIdx_[kSlots] = {};  // that block's place among the page's code blocks
    void resetPages();
    bool readProgram(int page, Label& err);  // the lets + page `page` into the program
    void afterLoad();
    void newPage();
    void deletePage();
    void openPageKeyboard();
    void renamePageTo(const Text& name);
    void renameInPages(const char* from, const char* to);
    // lets page: an empty let starts as a bare "..." (Note, Instrument, "", [ ] < > { }); true if it did
    bool startBareLet(const Text& code);
    void forgetPlaying(int s) { playing_[s] = 0, playPage_[s] = -1, perfForget(s); }
    bool slotPlays(int s) const { return playing_[s] || playPage_[s] >= 0; }
    // ---- perform mode ----
    struct PerfHeld {
        int8_t row;      // the pad that is down
        uint32_t at;     // ms
        PerfMove under;  // what a held pad gives back
    };
    bool perfOpen_, perfLastNext_, perfLeft_, perfSoon_, perfMute_;  // (set by perfReset)
    uint8_t perfWhen_;
    int8_t perfLast_, perfBar_;
    uint16_t perfOrder_, perfVer_ = 1;
    uint32_t perfIn_, perfShown_ = 0;
    PerfMove perfOn_[kPerfCols], perfNext_[kPerfCols];
    PerfHeld perfHeld_[kPerfCols];
    uint16_t perfApplied_[kSlots];  // the perfVer_ each slot plays (0: its own code)
    uint32_t perfNow_ = 0, perfSynced_ = 0;  // ms
    int32_t perfDrop_, perfFrom_;  // cycles, 0 none: the drop to come; the punches not before
    bool perfAny(const PerfMove* mv) const;
    void perfSync();
    void perfChanged();
    void perfForget(int s);
    void perfReset();
    void perfToggle(PerfPage page);
    void perfClose();
    void perfPad(int pad, bool shift);
    void perfTrack(int s);
    void perfOff(bool prepared);
    void perfSwap(int32_t at);
    void perfKeep();
    bool perfPoll(double now);
    // ---- Launch ----
    static constexpr int kLaunchRows = 64;
    enum : int8_t { kClipKeep = -1, kClipStop = -2 };
    struct Clip {
        int8_t page;
        uint8_t idx;  // its place among the page's blocks
        bool operator==(const Clip& o) const { return page == o.page && (page < 0 || idx == o.idx); }
    };
    struct LaunchRow {
        int8_t page;
        uint8_t version;        // 0: the page's first row
        uint8_t block[kSlots];  // Clip::idx + 1, 0 none
        char name[kSlots][16];
    };
    struct LaunchSnap {
        Clip clip[kSlots];
        uint16_t muted, in;
        bool used;
        PerfMove on[kPerfCols];
    };
    PerfPage perfPage_;  // (set by perfReset)
    bool launchMidi_, launchSave_;
    uint8_t launchWhen_;
    int8_t snapOn_, snapNext_;
    int launchRows_, launchTop_;
    int32_t launchCycle_, snapAt_;
    int32_t launchAt_[kSlots];  // the cycle its switch is at, 0: none to come
    Clip launchNext_[kSlots];
    LaunchSnap launchSnap_[12];
    LaunchRow launchRow_[kLaunchRows];
    Clip playingClip(int s) const;
    void linkPlaying(int s);
    bool launchScan();
    void launchScroll(int n);
    bool launch(const Clip* c);
    void launchDone(int s);
    void launchPoll(bool clock, int32_t cycle);
    bool tempoFollows();
    void launchRequeue(EditorOutput::Requeue how);
    void launchSnapKey(int i);
    void launchPad(int pad, bool shift);
    void launchKey(int key, bool shift);
    // ---- Time ----
    TimePart time_[kSlots];
    uint16_t timeVer_ = 0;
    uint8_t timeWhen_, timeRoll_[kPerfWhens], timeSet_[kPerfWhens];  // timeSet_: the settings timeRoll_ is from
    const uint8_t* perfKeys_ = kPerfKeyDefault;
    int8_t timeLast_;
    int timeTop_;
    int8_t timeRow_[kPerfRows], timeHead_[kPerfRows];
    uint32_t timeNotes_[kPerfRows];
    uint32_t timeMask() const;
    void timeChanged(int s);
    void timeRows();
    void timePoll(bool clock, int32_t cycle, float part);
    void timeDrop(bool all);
    void timePad(int pad, bool shift);
    void timeRelease(int pad);
    void timeTell(int s);
    void timeWheel(int n);
    void timeKey(int key, bool shift);
    // ---- lets (editor_lets.cpp) ----
    int codeSlot_ = 0;  // the slot to go back to from the lets page
    void toggleLets();
    void openLets();
    void evaluateLet();
    bool evaluateBlock(int s, uint16_t b, Label& err);  // check + play block b on slot s (re-evaluating a let's users)
    void openRenameKeyboard();
    void renameLetTo(const Text& name);
    void renameLet(uint16_t b, int from, int to);  // the let and every use of it
    int newLetName();  // the string id of the first free letN
    bool checkLetUsers(Program& p, uint16_t let, Text& err) const;
    Text letInUse(uint16_t let) const;  // why the let can't go ("" = it can)
    void kbdAction(Action a);
    FixVec<LitStep, 1024> litSeen_;
    bool newBlockArmed_ = false;  // Insert at a block's top: the next slot pad adds a block
    void selectBlock(uint16_t b);  // make b its slot's selected block, cursor on its top
    void newBlockAbove(int slot);
    uint16_t gapSeq_ = 0;
    int gapPos_ = 0;
    uint16_t selA_ = 0, selB_ = 0;  // selection: anchor / moving end (steps of selSeq_)
    uint16_t selSeq_ = 0;
    bool onOp_ = false;  // see onOperator()
    void wheelOp(int dir);
    void openOps();      // Replace on an operator: the operators that fit
    void selectMove(int dir);
    int selRange(int& pos) const;  // steps selected (0 = none), pos = the first one's index
    Text selText() const;          // the selected steps as mini-notation, "0 3 5"
    void leaveGap();
    // a copy of the program with the one-step mini `code` inserted at the
    // gap (nullptr if it doesn't parse / type-check)
    bool tryInsertAtGap(const Text& code, uint16_t& newStep, EditSpec* spec = nullptr);
    void insertAtGap(const Text& code, const Label& label);
    void deleteAtGap();
    // gaps in a Haskell list (`stack [a, b]`): elements, not steps
    bool listGap() const;
    bool linkAtGap(Program& p, uint16_t node, uint16_t seq, int pos) const;  // put node into a gap
    bool tryInsertListAt(const Text& code, uint16_t& newEl, EditSpec* spec = nullptr);
    void insertListCopy();
    bool playHeld_ = false, playShift_ = false, playUsed_ = false;
    void setMuted(int s, bool on);
    bool trackerMode_ = true;
    EditorOutput* out_ = nullptr;
    char banks_[kBanks][kInstrumentSlots][16];
    char (*samples_)[16] = banks_[0];  // the bank shown
    int bank_ = 0;
    int8_t pageBank_[kMaxPages] = {};
    bool instrHeld_ = false, instrUsed_ = false, instrPad_ = false;
    void showBank(int b);
    void bankMessage();
    bool writeBanks(Label& msg);
    void readBanks();
    bool readSpare(Program& p, int page);
    char midiNames_[kInstrumentSlots][16];
    // the names an s pattern takes in the current block
    const char (*sounds() const)[16];  // editor_pads.cpp (a drum pattern: the device's drum sounds)
    const char* cursorPatternControl() const;
    const char* cursorNumberControl() const;  // any pattern's control (n1 / n2 ...)
    mutable char drumNames_[kInstrumentSlots][16];
    // sounds(): the drum names stand while the code / block don't change (the
    // pad lights ask 48 times a frame: 1.1 notes, stalls on MIDI blocks)
    mutable const Identity* drumIdent_ = nullptr;
    mutable uint32_t drumKey_ = 0;
    mutable bool drumValid_ = false;
    // cursorPatternControl(): kept while the code and cursor stand (parentOf walks)
    mutable const char* patCtl_ = nullptr;
    mutable uint32_t patCtlKey_ = 0;
    mutable bool patCtlValid_ = false;
    const char* findPatternControl() const;
    // A control's default argument in this block (controlDefault, but `s` /
    // `sound` on a MIDI block name its first identity); false: leave the
    // control out of menus here (s on a MIDI block without identities)
    bool controlArg(const char* name, Text& out) const;
    // The identity the current MIDI block's s pattern names first (nullptr:
    // none, or not a MIDI block)
    const Identity* blockIdentity() const;
    // May the # / FX2 menus offer control libId here? (device parameters
    // only on a MIDI block whose s names a device that has them)
    bool controlFits(int libId) const;
    const IdentitySet* ids_ = nullptr;
    const TemplateSet* tpl_ = nullptr;
    Text lastCps_;  // the setcps expression last sent (rendered)
    Text clip_;     // copied code (rendered text)
    bool clipMini_ = false;  // clip_ is mini-notation (a step inside "...")
    Label clipOp_;  // clip_ is an operator's right side: `# gain 0.9` = "#" + "gain 0.9" (UI notes 2026-11-22)
    bool keyOnOp_ = false;  // this key was pressed on an operator (its symbol / the bar before it)
    Label lastControl_ = "gain 1";  // for the # context button
    uint16_t pending_ = 0;  // step appended by pad entry; Delete removes it
};

}  // namespace tc
