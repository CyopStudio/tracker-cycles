// See polix_screen.h. Firmware-only: the editing rules live in core/polix/edit (host-tested).
#include "polix_screen.h"

#include <new>
#include <stdio.h>
#include <string.h>

#include "FT812.h"
#include "core/interface.h"
#include "core/interfaceDefs.h"
#include "display.h"
#include "mtConfig.h"
#include "mtPadsBacklight.h"
#include "mtStructs.h"

#include "../edit/polix_edit.h"
#include "../edit/polix_modedit.h"
#include "../edit/polix_perform.h"
#include "../edit/polix_scaleedit.h"
#include "../store/polix_store.h"
#include "../edit/polix_params.h"
#include "../engine/polix_engine.h"
#include "../host/polix_host.h"

cPolixScreen polixScreen;

using namespace polix;

namespace
{

// ------------------------------------------------------------------------------- state

enum class Screen : uint8_t
{
    Stages,
    Track,
    Mod,
    Global,
    Presets, // LOAD / SAVE (function pad PRESETS)
    Chain,   // preset chain (Shift + PRESETS)
    Scale,   // scale / user-scale editor (function pad SCALE)
};

uint8_t s_track = 0;       // selected note track (EDIT lanes, Track page, playhead on pads)
uint8_t s_stage = 0;       // selected stage (jog without a held pad, Stages page)
Lane s_lane = Lane::Slide; // EDIT lane on pad row 4
Screen s_screen = Screen::Stages;
uint8_t s_modLane = 0;     // MOD page: selected lane
int16_t s_row[6] = {};     // selected row: Track / Global / MOD / Presets / Scale page, chain link
int16_t s_top[6] = {};     // first visible row
constexpr int kChainList = 5; // s_row / s_top index of the chain link list
int8_t s_lastChainTap = 0; // preset tapped last on the Chain page (slot + 1, 0 none): again = repeat
uint8_t s_nextMutes = 0;   // Chain page "new link" row: mutes for the next appended link
uint8_t s_chainConfirm = 0; // Shift + chain slot on a used slot: press again (slot + 1)
uint8_t s_scaleCopyTo = 0; // Scale page: user slot the Copy button copies into
uint8_t s_chainSlotHeld = 0; // Chain page: chain slot pads held (load on release unless Delete)
bool s_chainSlotDeleted = false;
Screen s_prevScreen = Screen::Stages; // PRESETS pad toggles back to it
uint8_t s_bankGroup = 0;   // Presets page: pads show banks 1-4 (0) or 5-8 (1)
uint64_t s_presetHeld = 0; // Presets page: pads held (load on release unless Delete was used)
bool s_presetDeleted = false;
uint8_t s_confirm = 0;     // Shift + pad on a used slot: press again to overwrite (slot + 1, 0 none)
char s_msg[48] = "";       // short message in the footer
uint8_t s_msgTicks = 0;    // update() ticks (30 ms) left to show it
uint8_t s_blinkTicks = 0;
bool s_blink = false;
constexpr int kPadRows = 4, kPadCols = 12;
constexpr int kListRows = 13;
constexpr int kModListRows = 9;
constexpr int kPresetListRows = 2;
constexpr int kScaleListRows = 3;
// Pads in rows 3-4, columns 9-12: SCALE page toggle (row 3, column 9) on most pages; the 8
// chain slots on the Chain page.
constexpr int kScalePad = 2 * 12 + 8;

// Function pads: pad row 1, columns 9-12 (plan §5.2).
constexpr int kFnCol = kStages;
enum FnPad : uint8_t
{
    FnLoopy,   // Loopy mode on / latch (press while holding a loop) / unlatch / off
    FnMute1,   // mute TRK 1 (on the next pulse)
    FnMute2,   // mute TRK 2
    FnMuteMod, // mute / unmute all MOD lanes
    FnCount
};
// Function pads row 2: randomize / morph / undo the current page (manual p.179).
enum FnPad2 : uint8_t
{
    FnRand,
    FnMorph,
    FnUndo,
    FnPresets, // Presets page on / off
    Fn2Count
};

// Loopy (manual p.39-45): in Loopy mode pad row 1 holds loops while running and plays stages
// (Stage Player) while stopped.
bool s_loopyMode = false;
bool s_loopyLatched = false;
// Randomize: RNG and the undo buffer. Raw zero-initialized storage, constructed on the first
// start() (UndoBuf has default member initializers, which would land in .data).
Rng s_rng;
alignas(UndoBuf) uint8_t s_undoBytes[sizeof(UndoBuf)];
#define s_undo (*reinterpret_cast<UndoBuf*>(s_undoBytes))

// Copy / paste (hold Copy): source pad (row, column) or source track, -1 none. Pads used by a
// copy gesture don't do their normal release action.
int8_t s_copyRow, s_copyCol, s_copyTrack;
uint64_t s_copyPads;

// Loop stages (held or latched), -1 none. Zero-initialized storage (MK66: no new .data in the
// nearly full lower SRAM bank); set to -1 on the first start().
int8_t s_loopA, s_loopB;
bool s_loopInit;
uint8_t s_heldLoop = 0;            // row-1 pads held for the loop (bit per stage)
uint8_t s_auditionMask[kStages] = {}; // Stage Player: tracks sounding per pad
const Lane kRowLane[3] = { Lane::Slider, Lane::PulseCount, Lane::GateType };

Lane laneOfRow(int row)
{
    return row < 3 ? kRowLane[row] : s_lane;
}

Page pageOf(Screen s)
{
    switch (s)
    {
        case Screen::Global: return Page::Global;
        case Screen::Mod: return Page::Mod;
        case Screen::Presets: return Page::Presets;
        case Screen::Scale: return Page::Scale;
        default: return Page::Track;
    }
}

int listIndex(Screen s)
{
    switch (s)
    {
        case Screen::Global: return 1;
        case Screen::Mod: return 2;
        case Screen::Presets: return 3;
        case Screen::Scale: return 4;
        case Screen::Chain: return kChainList;
        default: return 0;
    }
}

int visibleRows(Screen s)
{
    switch (s)
    {
        case Screen::Mod: return kModListRows;
        case Screen::Presets: return kPresetListRows;
        case Screen::Scale: return kScaleListRows;
        default: return kListRows;
    }
}


void message(const char* text)
{
    snprintf(s_msg, sizeof s_msg, "%s", text);
    s_msgTicks = 70; // ~2 s
}

// Track index for the parameter functions: the lane on the MOD page.
int paramTarget()
{
    return s_screen == Screen::Mod ? s_modLane : s_track;
}

// ------------------------------------------------------------------------------- view

// What the view draws: prepared in the main loop, the control only emits commands.
struct ViewModel
{
    uint8_t screen;
    char header[96];
    // Stages page
    char note[2][kStages][8];
    char info[2][kStages][12];
    char lane[2][kStages][8];
    int8_t playing[2];
    uint8_t skip[2];   // bit per stage
    uint8_t inPool[2]; // bit per stage: inside LEN (from the offset)
    uint8_t selTrack;
    uint8_t selStage;
    // MOD page: the selected lane's stages
    char mod[kStages][8];
    int8_t modPlaying;
    uint8_t modRamp;
    uint8_t modPool;
    // Presets page
    uint64_t presetUsed;
    int8_t presetCur, presetQueued;
    uint8_t bankGroup;
    bool blink, storageReady;
    int8_t playRow; // list row drawn in the play colour (chain link playing), -1 none
    // Scale page
    uint16_t scaleMask;
    uint8_t scaleRoot;
    // footer: CTRL knobs and AUX inputs
    char footer[128];
    // Track / Global / MOD pages
    char group[kListRows][8];
    char name[kListRows][20];
    char value[kListRows][20];
    uint8_t rows;
    int8_t selRow; // within the visible rows
    uint8_t scrollPos, scrollSize, scrollTotal;
};
ViewModel s_vm;

namespace col
{
constexpr uint32_t box = 0x24282F;
constexpr uint32_t boxDim = 0x1A1D22;
constexpr uint32_t play = 0xFF9F1C;
constexpr uint32_t select = 0x79B8FF;
constexpr uint32_t text = 0xD8DCE2;
constexpr uint32_t dim = 0x6E7580;
constexpr uint32_t dark = 0x101215;
constexpr uint32_t rowSel = 0x22426E;
} // namespace col

constexpr int kBoxX = 52, kBoxW = 86, kBoxGap = 7;
constexpr int kRowY[2] = { 72, 226 };
constexpr int kBoxH = 140;
constexpr int kListY = 72, kListH = 24;
constexpr int kModBoxY = 66, kModBoxH = 70, kModListY = 150;
constexpr int kFooterY = 396;
constexpr int kPresetY = 64, kPresetH = 30, kPresetStep = 34, kPresetListY = 346;
constexpr int kKeysY = 70, kKeyW = 70, kKeysX = 150, kScaleListY = 300;

void rect(int x, int y, int w, int h, uint32_t c)
{
    API_COLOR(c);
    API_BEGIN(RECTS);
    API_VERTEX2F(x, y);
    API_VERTEX2F(x + w, y + h);
    API_END();
}

class PolixView : public cDisplayControl
{
  public:
    explicit PolixView(strControlProperties* p)
      : cDisplayControl(controlIdSimpleText, 1)
    {
        style = p ? p->style : 0;
    }
    void setStyle(uint32_t s) override { style = s; }
    void setText(const char*) override {}
    void setValue(int) override {}
    void setColors(const uint32_t*) override {}
    void setData(void* d) override { vm = static_cast<const ViewModel*>(d); }

    void update() override
    {
        if (!vm)
            return;
        API_SAVE_CONTEXT();
        API_COLOR(col::text);
        API_CMD_TEXT(20, 40, fonts[4].handle, 0, vm->header);
        if (vm->screen == static_cast<uint8_t>(Screen::Stages))
        {
            drawStages();
        }
        else if (vm->screen == static_cast<uint8_t>(Screen::Mod))
        {
            drawMod();
            drawList(kModListY, kModListRows);
        }
        else if (vm->screen == static_cast<uint8_t>(Screen::Presets))
        {
            drawPresets();
            drawList(kPresetListY, kPresetListRows);
        }
        else if (vm->screen == static_cast<uint8_t>(Screen::Scale))
        {
            drawKeys();
            drawList(kScaleListY, kScaleListRows);
        }
        else
        {
            drawList(kListY, kListRows);
        }
        API_COLOR(col::dim);
        API_CMD_TEXT(20, kFooterY, fonts[4].handle, 0, vm->footer);
        API_RESTORE_CONTEXT();
    }

  private:
    void drawStages()
    {
        const int big = fonts[3].handle, small = fonts[4].handle, mid = fonts[2].handle;
        for (int t = 0; t < 2; t++)
        {
            const int y = kRowY[t];
            API_COLOR(t == vm->selTrack ? col::select : col::dim);
            API_CMD_TEXT(18, y + kBoxH / 2, big, OPT_CENTERY, t == 0 ? "1" : "2");
            for (int s = 0; s < kStages; s++)
            {
                const int x = kBoxX + s * (kBoxW + kBoxGap);
                const bool in = (vm->inPool[t] >> s) & 1u;
                const bool skipped = (vm->skip[t] >> s) & 1u;
                const bool playing = vm->playing[t] == s;
                const bool selected = t == vm->selTrack && s == vm->selStage;
                if (selected)
                    rect(x - 3, y - 3, kBoxW + 6, kBoxH + 6, col::select);
                rect(x, y, kBoxW, kBoxH, playing ? col::play : (in && !skipped ? col::box : col::boxDim));
                const uint32_t tc = playing ? col::dark : (in && !skipped ? col::text : col::dim);
                API_COLOR(tc);
                API_CMD_TEXT(x + kBoxW / 2, y + 26, big, OPT_CENTERX | OPT_CENTERY, skipped ? "x" : vm->note[t][s]);
                API_COLOR(playing ? col::dark : col::dim);
                API_CMD_TEXT(x + kBoxW / 2, y + 64, small, OPT_CENTERX | OPT_CENTERY, vm->info[t][s]);
                API_COLOR(tc);
                API_CMD_TEXT(x + kBoxW / 2, y + 106, mid, OPT_CENTERX | OPT_CENTERY, vm->lane[t][s]);
            }
        }
    }

    void drawMod()
    {
        const int small = fonts[4].handle, mid = fonts[2].handle;
        for (int s = 0; s < kStages; s++)
        {
            const int x = kBoxX + s * (kBoxW + kBoxGap);
            const bool in = (vm->modPool >> s) & 1u;
            const bool playing = vm->modPlaying == s;
            rect(x, kModBoxY, kBoxW, kModBoxH, playing ? col::play : (in ? col::box : col::boxDim));
            API_COLOR(playing ? col::dark : (in ? col::text : col::dim));
            API_CMD_TEXT(x + kBoxW / 2, kModBoxY + 28, mid, OPT_CENTERX | OPT_CENTERY, vm->mod[s]);
            API_COLOR(playing ? col::dark : col::dim);
            API_CMD_TEXT(x + kBoxW / 2, kModBoxY + 54, small, OPT_CENTERX | OPT_CENTERY,
                         (vm->modRamp >> s) & 1u ? "ramp" : "");
        }
    }

    void drawPresets()
    {
        const int small = fonts[4].handle;
        char t[8];
        for (int b = 0; b < 8; b++)
        {
            const int y = kPresetY + b * kPresetStep;
            const bool onPads = b / 4 == vm->bankGroup;
            snprintf(t, sizeof t, "%d", b + 1);
            API_COLOR(onPads ? col::select : col::dim);
            API_CMD_TEXT(24, y + kPresetH / 2, small, OPT_CENTERY, t);
            for (int sl = 0; sl < 8; sl++)
            {
                const int slot = b * 8 + sl;
                const int x = kBoxX + sl * (kBoxW + kBoxGap);
                const bool used = (vm->presetUsed >> slot) & 1u;
                const bool cur = slot == vm->presetCur;
                const bool queued = slot == vm->presetQueued;
                uint32_t fill = used ? col::box : col::boxDim;
                if (cur)
                    fill = col::rowSel;
                if (queued && vm->blink)
                    fill = col::play;
                if (cur)
                    rect(x - 2, y - 2, kBoxW + 4, kPresetH + 4, col::select);
                rect(x, y, kBoxW, kPresetH, fill);
                snprintf(t, sizeof t, "%d-%d", b + 1, sl + 1);
                API_COLOR(queued && vm->blink ? col::dark : (used ? col::text : col::dim));
                API_CMD_TEXT(x + kBoxW / 2, y + kPresetH / 2, small, OPT_CENTERX | OPT_CENTERY, t);
            }
        }
    }

    void drawKeys()
    {
        const int small = fonts[4].handle;
        static const char* const kNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        static const int8_t kWhite[7] = { 0, 2, 4, 5, 7, 9, 11 };
        static const int8_t kBlackPos[5] = { 0, 1, 3, 4, 5 }; // after white key n
        static const int8_t kBlack[5] = { 1, 3, 6, 8, 10 };
        for (int i = 0; i < 7; i++)
        {
            const int pc = kWhite[i];
            const bool in = (vm->scaleMask >> pc) & 1u;
            const int x = kKeysX + i * kKeyW;
            rect(x, kKeysY, kKeyW - 4, 190, pc == vm->scaleRoot ? col::play : (in ? col::select : col::boxDim));
            API_COLOR(in ? col::dark : col::dim);
            API_CMD_TEXT(x + (kKeyW - 4) / 2, kKeysY + 170, small, OPT_CENTERX | OPT_CENTERY, kNames[pc]);
        }
        for (int i = 0; i < 5; i++)
        {
            const int pc = kBlack[i];
            const bool in = (vm->scaleMask >> pc) & 1u;
            const int x = kKeysX + kBlackPos[i] * kKeyW + kKeyW / 2 + 4;
            rect(x - 2, kKeysY - 2, kKeyW - 16 + 4, 114, col::dark);
            rect(x, kKeysY, kKeyW - 16, 110, pc == vm->scaleRoot ? col::play : (in ? col::select : col::box));
            API_COLOR(in ? col::dark : col::dim);
            API_CMD_TEXT(x + (kKeyW - 16) / 2, kKeysY + 90, small, OPT_CENTERX | OPT_CENTERY, kNames[pc]);
        }
    }

    void drawList(int top, int maxRows)
    {
        const int small = fonts[4].handle, mid = fonts[2].handle;
        for (int r = 0; r < vm->rows; r++)
        {
            const int y = top + r * kListH;
            if (r == vm->selRow)
                rect(14, y - 2, 760, kListH - 2, col::rowSel);
            API_COLOR(col::dim);
            API_CMD_TEXT(24, y + kListH / 2 - 1, small, OPT_CENTERY, vm->group[r]);
            API_COLOR(r == vm->playRow ? col::play : col::text);
            API_CMD_TEXT(120, y + kListH / 2 - 1, mid, OPT_CENTERY, vm->name[r]);
            API_COLOR(r == vm->selRow ? col::play : col::text);
            API_CMD_TEXT(420, y + kListH / 2 - 1, mid, OPT_CENTERY, vm->value[r]);
        }
        // scroll bar
        if (vm->scrollTotal > vm->scrollSize && vm->scrollTotal > 0)
        {
            const int h = maxRows * kListH;
            rect(784, top, 4, h, col::boxDim);
            rect(784, top + h * vm->scrollPos / vm->scrollTotal, 4, h * vm->scrollSize / vm->scrollTotal,
                 col::dim);
        }
    }

    const ViewModel* vm = nullptr;
};

// ------------------------------------------------------------------------------- input

void functSwitchModule(uint8_t button)
{
    polixScreen.eventFunct(eventSwitchModule, &polixScreen, &button, 0);
}

void functPads(uint8_t pad, uint8_t state, int16_t)
{
    if (state <= padPress)
        polixScreen.onPad(pad, state);
}

void functJog(int16_t value)
{
    polixScreen.onJog(value);
}

void functScreenButton(uint8_t button)
{
    polixScreen.onScreenButton(button);
}

void functArrow(uint8_t button)
{
    polixScreen.onArrow(button);
}

void functDelete()
{
    polixScreen.onDelete();
}

void functInsert()
{
    polixScreen.onInsert();
}

void functCopy()
{
    polixScreen.onCopyButton();
}

void functPlay()
{
    polixTogglePlay(polixScreen.buttons->isButtonPressed(interfaceButtonShift));
}

bool shiftHeld()
{
    return polixScreen.buttons->isButtonPressed(interfaceButtonShift);
}

void moveRow(int delta)
{
    const int li = listIndex(s_screen);
    const int n = s_screen == Screen::Chain ? polixChain().length + 1 : paramCount(pageOf(s_screen));
    const int vis = visibleRows(s_screen);
    s_row[li] = static_cast<int16_t>(s_row[li] + delta < 0 ? 0 : (s_row[li] + delta >= n ? n - 1 : s_row[li] + delta));
    if (s_row[li] < s_top[li])
        s_top[li] = s_row[li];
    if (s_row[li] >= s_top[li] + vis)
        s_top[li] = static_cast<int16_t>(s_row[li] - vis + 1);
}

// CTRL knob held (Note = CTRL 1, Instr = CTRL 2), -1 none.
int heldCtrl()
{
    if (polixScreen.buttons->isButtonPressed(interfaceButtonNote))
        return 0;
    if (polixScreen.buttons->isButtonPressed(interfaceButtonInstr))
        return 1;
    return -1;
}

// "-1.5" style volts without float printf.
void voltsText(float v, char* out, size_t n)
{
    const int tenths = static_cast<int>(v >= 0.0f ? v * 10.0f + 0.5f : v * 10.0f - 0.5f);
    const int a = tenths < 0 ? -tenths : tenths;
    snprintf(out, n, "%s%d.%d", tenths < 0 ? "-" : "", a / 10, a % 10);
}

void ctrlText(const Preset& p, int k, char* out, size_t n)
{
    const CtrlData& c = p.ctrl[k];
    if (ctrlKind(c.param) == CtrlKind::Bipolar)
        snprintf(out, n, "%s %+d", ctrlName(c.param), c.value - kCtrlNoon);
    else
        snprintf(out, n, "%s %d", ctrlName(c.param), c.value);
}

bool copyHeld()
{
    return polixScreen.buttons->isButtonPressed(interfaceButtonCopy);
}

// A hand edit ends a randomize session: UNDO then has nothing to restore.
void editedByHand()
{
    s_undo.valid = false;
}

bool currentScope(RandScope& sc)
{
    switch (s_screen)
    {
        case Screen::Stages:
            sc.target = shiftHeld() ? RandTarget::Panel : RandTarget::StageLane;
            sc.index = s_track;
            sc.lane = s_lane;
            return true;
        case Screen::Track:
            sc.target = RandTarget::Track;
            sc.index = s_track;
            return true;
        case Screen::Mod:
            sc.target = RandTarget::ModLane;
            sc.index = s_modLane;
            return true;
        default: return false; // Global page: nothing to randomize
    }
}

void onFunctionPad2(int fn)
{
    Preset& p = polixPreset();
    if (fn == FnPresets)
    {
        // PRESETS: Presets page; Shift + PRESETS: Chain page; again: back
        const Screen want = shiftHeld() ? Screen::Chain : Screen::Presets;
        if (s_screen == want)
            s_screen = s_prevScreen;
        else
        {
            if (s_screen != Screen::Presets && s_screen != Screen::Chain && s_screen != Screen::Scale)
                s_prevScreen = s_screen;
            s_screen = want;
        }
        return;
    }
    if (s_screen == Screen::Chain)
    {
        if (fn == FnRand) // CHAIN on / off on the Chain page
        {
            polixChainEnable(!polixChainEnabled());
            message(polixChainEnabled() ? "Chain on: presets are read-only" : "Chain off");
        }
        return;
    }
    if (fn == FnUndo)
    {
        undoRestore(s_undo, p);
        return;
    }
    RandScope sc;
    if (!currentScope(sc))
        return;
    if (!s_undo.valid || !(s_undo.scope == sc))
        undoSave(s_undo, p, sc);
    s_rng.reseed(s_rng.next() ^ (polixEngine().pulseCount() * 2654435761u) ^ static_cast<uint32_t>(polixScreen.refreshStamp()));
    randomize(p, polixSettings(), sc, s_rng, fn == FnMorph);
}

// Hold Copy: the first pad pressed in a row is the source, then every other pad in that row
// is a paste target (the row picks the lane; MOD page row 3 copies whole lanes).
void onCopyPad(int row, int c)
{
    s_copyPads |= 1ull << (row * kPadCols + c);
    if (s_copyRow != row)
    {
        s_copyRow = static_cast<int8_t>(row);
        s_copyCol = static_cast<int8_t>(c);
        return;
    }
    if (c == s_copyCol)
        return;
    Preset& p = polixPreset();
    if (s_screen == Screen::Mod)
    {
        if (row == 2)
            copyModLane(p, s_copyCol, c);
        else if (row < 2)
            copyModStage(p, s_modLane, s_copyCol, c);
    }
    else
    {
        copyStageLane(p, s_track, s_copyCol, c, laneOfRow(row));
    }
    editedByHand();
}

int presetSlotOf(int row, int c)
{
    return (s_bankGroup * 4 + row) * 8 + c;
}

void slotName(int slot, char* out, size_t n)
{
    snprintf(out, n, "%d-%d", slot / 8 + 1, slot % 8 + 1);
}

// Presets page pads: tap = load (on release), Shift + tap = save (a used slot asks for a
// second Shift + tap), hold + Delete = clear.
void onPresetPad(int row, int c, bool press)
{
    const int slot = presetSlotOf(row, c);
    const uint64_t bit = 1ull << (row * kPadCols + c);
    char name[8], text[48];
    slotName(slot, name, sizeof name);
    if (!polixStorageReady())
    {
        if (press)
            message("SD card not ready");
        return;
    }
    if (press)
    {
        if (s_presetHeld == 0)
            s_presetDeleted = false;
        s_presetHeld |= bit;
        if (!shiftHeld())
            return;
        s_presetDeleted = true; // no load on release
        const bool used = (polixPresetsUsed() >> slot) & 1u;
        if (used && s_confirm != slot + 1 && slot != polixPresetCurrent())
        {
            s_confirm = static_cast<uint8_t>(slot + 1);
            snprintf(text, sizeof text, "%s is used: Shift + press again to overwrite", name);
            message(text);
            return;
        }
        s_confirm = 0;
        if (polixPresetQueued() >= 0)
            message("Not while a load is queued");
        else if (polixPresetSave(slot))
        {
            snprintf(text, sizeof text, "Saved %s", name);
            message(text);
        }
        else
            message("Save failed (SD card?)");
        return;
    }
    if (!(s_presetHeld & bit))
        return;
    s_presetHeld &= ~bit;
    if (s_presetDeleted)
        return;
    s_confirm = 0;
    const bool used = (polixPresetsUsed() >> slot) & 1u;
    const bool wasQueued = polixPresetQueued() == slot;
    polixPresetLoad(slot);
    if (wasQueued || (!used && polixPresetQueued() < 0))
        message(used ? "Load cancelled" : "Empty slot");
}

void toggleScalePage()
{
    if (s_screen == Screen::Scale)
        s_screen = s_prevScreen;
    else
    {
        if (s_screen != Screen::Presets && s_screen != Screen::Chain)
            s_prevScreen = s_screen;
        s_screen = Screen::Scale;
    }
}

bool chainEditable()
{
    if (!polixChainEnabled())
        return true;
    message("Turn the chain off (CHAIN pad) to edit it");
    return false;
}

// Chain page, preset pads: quick chain (tap appends; the same preset again adds a repeat).
void onChainPresetPad(int row, int c)
{
    if (!chainEditable())
        return;
    Chain& ch = polixChain();
    const int slot = presetSlotOf(row, c);
    const int cur = s_row[kChainList];
    const bool append = cur >= ch.length;
    const bool again = append && s_lastChainTap == slot + 1;
    const int before = ch.length;
    const int next = chainTap(ch, cur, slot, again);
    if (append && ch.length > before)
        ch.link[ch.length - 1].mutes = s_nextMutes;
    s_lastChainTap = static_cast<int8_t>(append ? slot + 1 : 0);
    s_row[kChainList] = static_cast<int16_t>(next);
    moveRow(0);
}

// Chain page, chain slot pads (rows 3-4, columns 9-12): tap = load, Shift + tap = save,
// hold + Delete = clear.
void onChainSlotPad(int slot)
{
    char text[40];
    if (!polixStorageReady())
    {
        message("SD card not ready");
        return;
    }
    if (shiftHeld())
    {
        const bool used = (polixChainsUsed() >> slot) & 1u;
        if (used && s_chainConfirm != slot + 1 && slot != polixChainSlot())
        {
            s_chainConfirm = static_cast<uint8_t>(slot + 1);
            snprintf(text, sizeof text, "Chain %d is used: Shift + press again", slot + 1);
            message(text);
            return;
        }
        s_chainConfirm = 0;
        snprintf(text, sizeof text, polixChainSave(slot) ? "Saved chain %d" : "Save failed", slot + 1);
        message(text);
        return;
    }
    s_chainConfirm = 0;
    if (polixChainEnabled())
    {
        message("Turn the chain off to load another");
        return;
    }
    if (!((polixChainsUsed() >> slot) & 1u))
    {
        message("Empty chain slot");
        return;
    }
    snprintf(text, sizeof text, polixChainLoad(slot) ? "Loaded chain %d" : "Load failed", slot + 1);
    message(text);
    s_row[kChainList] = 0;
    s_top[kChainList] = 0;
}

uint8_t loopTargetMask()
{
    return polixPreset().loopy.both ? 0x3 : static_cast<uint8_t>(1u << s_track);
}

void applyLoop()
{
    const uint8_t mask = loopTargetMask();
    for (int t = 0; t < kNoteTracks; t++)
        polixSetLoopy(t, ((mask >> t) & 1u) ? s_loopA : -1, s_loopB);
}

void releaseLoop()
{
    s_loopA = s_loopB = -1;
    s_loopyLatched = false;
    applyLoop();
}

bool loopyPadsActive(Screen sc)
{
    return s_loopyMode && sc != Screen::Mod && sc != Screen::Presets;
}

void onFunctionPad(int fn)
{
    Preset& p = polixPreset();
    if (s_screen == Screen::Chain && fn >= FnMute1 && fn <= FnMuteMod)
    {
        // the mute pads set the selected link's mutes (or the next new link's)
        if (!chainEditable())
            return;
        Chain& ch = polixChain();
        const uint8_t bit = static_cast<uint8_t>(1u << (fn - FnMute1));
        const int sel = s_row[kChainList];
        if (sel < ch.length)
            ch.link[sel].mutes ^= bit;
        else
            s_nextMutes ^= bit;
        return;
    }
    switch (fn)
    {
        case FnLoopy:
            if (!s_loopyMode)
                s_loopyMode = true;
            else if (s_heldLoop)
                s_loopyLatched = true; // LOOPY again while holding = latch (p.45)
            else if (s_loopyLatched)
                releaseLoop();
            else
                s_loopyMode = false;
            break;
        case FnMute1:
        case FnMute2:
            p.track[fn - FnMute1].muted = !p.track[fn - FnMute1].muted;
            break;
        case FnMuteMod:
        {
            bool any = false;
            for (const ModLaneData& l : p.lane)
                any |= !l.muted;
            for (ModLaneData& l : p.lane)
                l.muted = any;
            break;
        }
        default: break;
    }
}

// Loopy-mode row-1 pad: loop while running, Stage Player while stopped.
void onLoopyPad(int c, bool press)
{
    const uint8_t bit = static_cast<uint8_t>(1u << c);
    if (press)
    {
        if (!polixEngine().isRunning())
        {
            s_auditionMask[c] = loopTargetMask();
            polixAudition(s_auditionMask[c], c, true);
            return;
        }
        if (s_heldLoop == 0 && (s_loopyLatched || s_loopA < 0))
        {
            s_loopA = static_cast<int8_t>(c); // new region (also replaces a latched one)
            s_loopB = -1;
        }
        else if (s_loopB < 0 && c != s_loopA)
        {
            s_loopB = static_cast<int8_t>(c); // second finger
        }
        s_heldLoop |= bit;
        applyLoop();
        return;
    }
    if (s_auditionMask[c])
    {
        polixAudition(s_auditionMask[c], c, false);
        s_auditionMask[c] = 0;
        return;
    }
    if (!(s_heldLoop & bit))
        return;
    s_heldLoop &= static_cast<uint8_t>(~bit);
    if (s_loopyLatched)
        return;
    if (s_heldLoop == 0)
    {
        releaseLoop(); // playback resumes where the sequence would have been
        return;
    }
    if (c == s_loopA) // back to 1 finger on the remaining pad
    {
        s_loopA = s_loopB;
        s_loopB = -1;
    }
    else if (c == s_loopB)
    {
        s_loopB = -1;
    }
    applyLoop();
}

uint32_t footerSignature(const Preset& p)
{
    uint32_t h = p.ctrl[0].value | (p.ctrl[1].value << 7);
    for (int i = 0; i < kAuxInputs; i++)
        h = h * 31u + static_cast<uint32_t>(static_cast<int>(polixAuxInput(i) * 10.0f) + 1000);
    return h;
}

} // namespace

// ------------------------------------------------------------------------------- module

void cPolixScreen::start(uint32_t)
{
    if (!s_loopInit)
    {
        s_loopInit = true;
        s_loopA = s_loopB = -1;
        s_copyRow = s_copyCol = s_copyTrack = -1;
        new (s_undoBytes) UndoBuf();
    }
    moduleRefresh = 1;
    dirty = true;
    heldPads = 0;
    memset(padLevel, 0xFF, sizeof padLevel); // force every pad LED to be written

    const uint8_t moduleButtons[] = { interfaceButtonPerformance, interfaceButtonParams,     interfaceButtonFile,
                                      interfaceButtonConfig,      interfaceButtonMaster,     interfaceButtonSamplePlay,
                                      interfaceButtonSampleEdit,  interfaceButtonSampleRec,  interfaceButtonSampleLoad,
                                      interfaceButtonSong,        interfaceButtonPattern };
    for (uint8_t b : moduleButtons)
        ip->setButtonObj(b, buttonPress, functSwitchModule);
    for (uint8_t b = interfaceButton0; b <= interfaceButton7; b++)
        ip->setButtonObj(b, buttonPress, functScreenButton);
    ip->setButtonObj(interfaceButtonLeft, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonDelete, buttonPress, functDelete);
    ip->setButtonObj(interfaceButtonInsert, buttonPress, functInsert);
    ip->setButtonObj(interfaceButtonCopy, buttonPress, functCopy);
    ip->setButtonObj(interfaceButtonPlay, buttonPress, functPlay);
    ip->setPotObj(interfacePot0, functJog);
    ip->setPadsGlobal(functPads);

    titleBar->show();
    titleBar->setTitle("Polix");
    display.setControlData(view, &s_vm);
    display.setControlShow(view);
    refreshLabels();
    refreshView();
    refreshPads();
    display.refreshControl(bgLabel);
    display.synchronizeRefresh();
}

void cPolixScreen::stop()
{
    moduleRefresh = 0;
    heldPads = 0;
    if (s_heldLoop)
        s_loopyLatched = true; // leaving the screen while holding latches the loop (p.45)
    s_heldLoop = 0;
    s_presetHeld = 0;
    for (int c = 0; c < kStages; c++)
        if (s_auditionMask[c])
        {
            polixAudition(s_auditionMask[c], c, false);
            s_auditionMask[c] = 0;
        }
    padsBacklight.clearGlobalPads(1, 1, 1);
}

void cPolixScreen::initDisplayControls()
{
    strControlProperties prop;
    for (uint8_t i = 0; i < 8; i++)
    {
        prop.colors = display.getTheme().activeLabelsColors;
        prop.text = (char*)"";
        prop.style = (controlStyleShow | controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        prop.x = (800 / 8) * i + (800 / 16);
        prop.y = 424;
        prop.w = 800 / 8 - 6;
        prop.h = 55;
        prop.value = 0;
        label[i] = display.createControl<cLabel>(&prop);
    }

    strControlProperties bg;
    bg.text = nullptr;
    bg.colors = nullptr;
    bg.value = 255;
    bg.style = controlStyleNoTransparency | controlStyleShow;
    bg.x = 0;
    bg.w = 800;
    bg.y = 425;
    bg.h = 54;
    bgLabel = display.createControl<cBgLabel>(&bg);

    strControlProperties v;
    v.style = controlStyleShow;
    v.x = 0;
    v.y = 0;
    v.w = 800;
    v.h = 420;
    view = display.createControl<PolixView>(&v);
}

void cPolixScreen::update()
{
    if (!moduleRefresh || refreshTimer < 30)
        return;
    refreshTimer = 0;

    const Engine& e = polixEngine();
    const uint32_t sig = static_cast<uint32_t>((e.currentStage(0) + 1) | ((e.currentStage(1) + 1) << 4) |
                                               (mtConfig.polix.run << 8) | (polixPlaying() << 9) |
                                               ((e.currentLaneStage(s_modLane) + 1) << 10) | (e.isRunning() << 14));
    if (sig != lastSignature)
    {
        lastSignature = sig;
        // the Track / Global pages don't show the playhead: only the pads need it
        if (s_screen == Screen::Stages || s_screen == Screen::Mod)
            dirty = true;
        else
            refreshPads();
    }
    if (s_msgTicks && --s_msgTicks == 0)
        dirty = true;
    if (++s_blinkTicks >= 10) // ~300 ms
    {
        s_blinkTicks = 0;
        if (polixPresetQueued() >= 0 || s_blink)
        {
            s_blink = !s_blink;
            dirty = true;
        }
    }
    if (s_screen == Screen::Presets)
    {
        const uint32_t ps = static_cast<uint32_t>(polixPresetsUsed() ^ (polixPresetsUsed() >> 32)) ^
                            static_cast<uint32_t>((polixPresetCurrent() + 1) << 8) ^
                            static_cast<uint32_t>((polixPresetQueued() + 1) << 16) ^ (polixStorageReady() ? 1u : 0u);
        if (ps != lastPresets)
        {
            lastPresets = ps;
            dirty = true;
        }
    }
    const bool copying = copyHeld();
    if (!copying && (s_copyRow >= 0 || s_copyTrack >= 0))
    {
        s_copyRow = s_copyCol = s_copyTrack = -1;
        dirty = true;
    }
    const uint32_t fsig = footerSignature(polixPreset()) ^ (copying ? 0x80000000u : 0u);
    if (fsig != lastFooter)
    {
        lastFooter = fsig;
        dirty = true;
    }
    if (!dirty)
        return;
    dirty = false;
    refreshLabels();
    refreshView();
    refreshPads();
    display.synchronizeRefresh();
}

void cPolixScreen::refreshLabels()
{
    static char runText[16];
    snprintf(runText, sizeof runText, "Run: %s", mtConfig.polix.run ? "On" : "Off");
    const char* texts[8] = { "TRK 1", "TRK 2", "Stages", "Track", "MOD", "Global", runText, "Reset" };
    for (int i = 0; i < 8; i++)
    {
        display.setControlText(label[i], texts[i]);
        const bool page = static_cast<int>(s_screen) <= static_cast<int>(Screen::Global) && i == 2 + static_cast<int>(s_screen);
        const bool active = (i == s_track) || page || (i == 6 && mtConfig.polix.run);
        display.setControlColors(label[i], active ? display.getTheme().activeLabelsColors
                                                  : display.getTheme().inactiveLabelsColors);
        display.refreshControl(label[i]);
    }
}

void cPolixScreen::refreshView()
{
    const Preset& p = polixPreset();
    const GlobalSettings& g = polixSettings();
    const Engine& e = polixEngine();
    static const char* const kGate[4] = { "Hold", "Multi", "Single", "Rest" };
    s_vm.screen = static_cast<uint8_t>(s_screen);

    if (s_screen == Screen::Stages)
    {
        snprintf(s_vm.header, sizeof s_vm.header, "TRK %d   Lane: %s (Up/Down)   Stage %d   TRK 1 %s %s / TRK 2 %s %s   %s",
                 s_track + 1, laneName(s_lane), s_stage + 1, orderName(p.track[0].order),
                 p.track[0].direction == Direction::Forward ? ">" : "<", orderName(p.track[1].order),
                 p.track[1].direction == Direction::Forward ? ">" : "<", polixPlaying() ? "Playing" : "Stopped");
        for (int t = 0; t < 2; t++)
        {
            const TrackData& td = p.track[t];
            s_vm.playing[t] = static_cast<int8_t>(e.isRunning() ? e.currentStage(t) : -1);
            s_vm.skip[t] = 0;
            s_vm.inPool[t] = 0;
            for (int i = 0; i < td.stages && i < kStages; i++)
                s_vm.inPool[t] |= static_cast<uint8_t>(1u << ((td.offset + i) % kStages));
            for (int s = 0; s < kStages; s++)
            {
                if (td.stage[s].skip)
                    s_vm.skip[t] |= static_cast<uint8_t>(1u << s);
                noteName(displayPitch(p, g, t, s), s_vm.note[t][s], sizeof s_vm.note[t][s]);
                const int pc = td.pulseCountOverride ? td.pulseCountOverride : p.panel.pulseCount[s];
                snprintf(s_vm.info[t][s], sizeof s_vm.info[t][s], "%d %s", pc,
                         kGate[static_cast<int>(p.panel.gateType[s]) & 3]);
                laneValueText(p, g, t, s, s_lane, s_vm.lane[t][s], sizeof s_vm.lane[t][s]);
            }
        }
        s_vm.selTrack = s_track;
        s_vm.selStage = s_stage;
    }
    else
    {
        const Page page = pageOf(s_screen);
        const int li = listIndex(s_screen);
        int n = paramCount(page);
        const int vis = visibleRows(s_screen);
        if (s_screen == Screen::Scale)
        {
            const int u = userScaleIndex(p);
            snprintf(s_vm.header, sizeof s_vm.header,
                     "SCALE %s   pads: piano keys (rows 2-3)   Copy: copy to User %d-%d (Left/Right picks)",
                     u >= 0 ? "(user: tap keys to edit)" : "(factory: read-only)", s_scaleCopyTo / 10 + 1,
                     s_scaleCopyTo % 10 + 1);
            s_vm.scaleMask = scaleAbsoluteMask(p, g);
            s_vm.scaleRoot = static_cast<uint8_t>(scaleRoot(p, g));
        }
        else if (s_screen == Screen::Presets)
        {
            char cur[8] = "--", q[8] = "";
            if (polixPresetCurrent() >= 0)
                slotName(polixPresetCurrent(), cur, sizeof cur);
            if (polixPresetQueued() >= 0)
                slotName(polixPresetQueued(), q, sizeof q);
            if (!polixStorageReady())
                snprintf(s_vm.header, sizeof s_vm.header, "PRESETS   reading the SD card...");
            else
                snprintf(s_vm.header, sizeof s_vm.header,
                         "PRESETS %s%s%s   pads: banks %s (Left/Right)   tap load   Shift+tap save   hold+Delete clear", cur,
                         q[0] ? "  queued " : "", q, s_bankGroup ? "5-8" : "1-4");
            s_vm.presetUsed = polixPresetsUsed();
            s_vm.presetCur = static_cast<int8_t>(polixPresetCurrent());
            s_vm.presetQueued = static_cast<int8_t>(polixPresetQueued());
            s_vm.bankGroup = s_bankGroup;
            s_vm.blink = s_blink;
        }
        else if (s_screen == Screen::Mod)
        {
            const ModLaneData& l = p.lane[s_modLane];
            snprintf(s_vm.header, sizeof s_vm.header, "MOD lane %d   %s > %s%s   (Left/Right: lane   pads: value / ramp / lane / mute)",
                     s_modLane + 1, destInfo(l.dest).name, assignName(l.assign), l.muted ? "   MUTED" : "");
            s_vm.modPlaying = static_cast<int8_t>(e.isRunning() ? e.currentLaneStage(s_modLane) : -1);
            s_vm.modRamp = modLaneIsGate(l) ? 0 : l.rampMask;
            s_vm.modPool = 0;
            for (int i = 0; i < l.stages && i < kStages; i++)
                s_vm.modPool |= static_cast<uint8_t>(1u << ((l.offset + i) % kStages));
            for (int st = 0; st < kStages; st++)
                modStageText(p, s_modLane, st, s_vm.mod[st], sizeof s_vm.mod[st]);
        }
        else if (s_screen == Screen::Track)
            snprintf(s_vm.header, sizeof s_vm.header, "TRK %d settings   (Up/Down: row   jog: value   Shift: coarse   Delete: default)",
                     s_track + 1);
        else
            snprintf(s_vm.header, sizeof s_vm.header, "Global settings   (Up/Down: row   jog: value   Shift: coarse   Delete: default)");
        s_vm.rows = 0;
        s_vm.playRow = -1;
        if (s_screen == Screen::Chain)
        {
            const Chain& ch = polixChain();
            const int playing = polixChainLink();
            char cs[8] = "--";
            if (polixChainSlot() >= 0)
                snprintf(cs, sizeof cs, "%d", polixChainSlot() + 1);
            snprintf(s_vm.header, sizeof s_vm.header,
                     "CHAIN %s (slot %s)   pads: tap preset = link   jog: repeats   Ins / Del: link   Shift+Del: clear",
                     polixChainEnabled() ? "ON" : "off", cs);
            const int total = ch.length + 1;
            for (int r = 0; r < vis && s_top[li] + r < total; r++)
            {
                const int i = s_top[li] + r;
                if (i == ch.length)
                {
                    snprintf(s_vm.group[r], sizeof s_vm.group[r], "+");
                    snprintf(s_vm.name[r], sizeof s_vm.name[r], "new link (tap a preset)");
                    snprintf(s_vm.value[r], sizeof s_vm.value[r], "%s%s%s", (s_nextMutes & 1) ? "M1 " : "",
                             (s_nextMutes & 2) ? "M2 " : "", (s_nextMutes & 4) ? "MOD" : "");
                }
                else
                {
                    const ChainLink& l = ch.link[i];
                    snprintf(s_vm.group[r], sizeof s_vm.group[r], "%d", i + 1);
                    if (l.preset < 0)
                        snprintf(s_vm.name[r], sizeof s_vm.name[r], "(empty)");
                    else
                        snprintf(s_vm.name[r], sizeof s_vm.name[r], "Preset %d-%d", l.preset / 8 + 1, l.preset % 8 + 1);
                    snprintf(s_vm.value[r], sizeof s_vm.value[r], "x%d  %s%s%s", l.repeats, (l.mutes & 1) ? "M1 " : "",
                             (l.mutes & 2) ? "M2 " : "", (l.mutes & 4) ? "MOD" : "");
                }
                if (i == playing)
                    s_vm.playRow = static_cast<int8_t>(r);
                s_vm.rows++;
            }
            n = total;
        }
        else
        {
            for (int r = 0; r < vis && s_top[li] + r < n; r++)
            {
                const int idx = s_top[li] + r;
                snprintf(s_vm.group[r], sizeof s_vm.group[r], "%s", paramGroup(page, idx));
                snprintf(s_vm.name[r], sizeof s_vm.name[r], "%s", paramName(page, idx));
                paramText(p, g, page, paramTarget(), idx, s_vm.value[r], sizeof s_vm.value[r]);
                s_vm.rows++;
            }
        }
        s_vm.selRow = static_cast<int8_t>(s_row[li] - s_top[li]);
        s_vm.scrollPos = static_cast<uint8_t>(s_top[li]);
        s_vm.scrollSize = static_cast<uint8_t>(vis);
        s_vm.scrollTotal = static_cast<uint8_t>(n);
    }
    {
        char c1[32], c2[32], ax[3][8];
        ctrlText(p, 0, c1, sizeof c1);
        ctrlText(p, 1, c2, sizeof c2);
        for (int i = 0; i < kAuxInputs; i++)
            voltsText(polixAuxInput(i), ax[i], sizeof ax[i]);
        char lp[56] = "";
        if (s_msgTicks)
            snprintf(lp, sizeof lp, "%s   ", s_msg);
        else if (copyHeld())
            snprintf(lp, sizeof lp, "COPY: %s   ", s_copyRow >= 0 || s_copyTrack >= 0 ? "press targets" : "press a source");
        else if (s_loopyMode)
        {
            if (s_loopA < 0)
                snprintf(lp, sizeof lp, "LOOPY   ");
            else if (s_loopB < 0)
                snprintf(lp, sizeof lp, "LOOPY %d%s   ", s_loopA + 1, s_loopyLatched ? " (latched)" : "");
            else
                snprintf(lp, sizeof lp, "LOOPY %d-%d%s   ", (s_loopA < s_loopB ? s_loopA : s_loopB) + 1,
                         (s_loopA < s_loopB ? s_loopB : s_loopA) + 1, s_loopyLatched ? " (latched)" : "");
        }
        snprintf(s_vm.footer, sizeof s_vm.footer, "%sCTRL 1 (Note+jog): %s   CTRL 2 (Instr+jog): %s   AUX %s / %s / %s V", lp, c1,
                 c2, ax[0], ax[1], ax[2]);
    }
    display.setControlData(view, &s_vm);
    display.refreshControl(view);
}

void cPolixScreen::refreshPads()
{
    const Preset& p = polixPreset();
    const Engine& e = polixEngine();
    const int full = mtConfig.values.padsLightFront;
    const int levels[4] = { 0, full / 8 > 0 ? full / 8 : 1, full / 3 > 0 ? full / 3 : 1, full };
    const bool mod = s_screen == Screen::Mod;
    const int playing = e.isRunning() ? (mod ? e.currentLaneStage(s_modLane) : e.currentStage(s_track)) : -1;
    for (int row = 0; row < kPadRows; row++)
    {
        for (int c = 0; c < kPadCols; c++)
        {
            const int pad = row * kPadCols + c;
            int level = 0;
            if (s_screen == Screen::Chain && c < kStages)
            {
                const int slot = presetSlotOf(row, c);
                const Chain& ch = polixChain();
                const int sel = s_row[kChainList];
                level = ((polixPresetsUsed() >> slot) & 1u) ? 2 : 0;
                if (sel < ch.length && ch.link[sel].preset == slot)
                    level = 3;
            }
            else if (s_screen == Screen::Chain && row >= 2 && c >= kFnCol)
            {
                const int slot = (row - 2) * 4 + (c - kFnCol);
                level = slot == polixChainSlot() ? 3 : (((polixChainsUsed() >> slot) & 1u) ? 2 : 1);
            }
            else if (s_screen == Screen::Scale && c < kStages && (row == 1 || row == 2))
            {
                static const int8_t kBlackAt[8] = { 1, 3, -1, 6, 8, 10, -1, -1 };
                static const int8_t kWhiteAt[8] = { 0, 2, 4, 5, 7, 9, 11, -1 };
                const int pc = row == 1 ? kBlackAt[c] : kWhiteAt[c];
                if (pc >= 0)
                {
                    const uint16_t mask = scaleAbsoluteMask(p, polixSettings());
                    level = pc == scaleRoot(p, polixSettings()) ? 3 : (((mask >> pc) & 1u) ? 2 : 1);
                }
            }
            else if (s_screen == Screen::Scale && c < kStages)
            {
                level = 0;
            }
            else if (pad == kScalePad)
            {
                level = s_screen == Screen::Scale ? 3 : 1;
            }
            else if (s_screen == Screen::Presets && c < kStages)
            {
                const int slot = presetSlotOf(row, c);
                const bool used = (polixPresetsUsed() >> slot) & 1u;
                level = used ? 2 : 0;
                if (slot == polixPresetCurrent())
                    level = 3;
                if (slot == polixPresetQueued())
                    level = s_blink ? 3 : 0;
                if ((s_presetHeld >> (row * kPadCols + c)) & 1u)
                    level = 3;
            }
            else if (mod && c < kStages)
            {
                const ModLaneData& l = p.lane[s_modLane];
                switch (row)
                {
                    case 0:
                        level = modStageLevel(p, s_modLane, c);
                        level = (c == playing) ? 3 : (level > 2 ? 2 : level);
                        break;
                    case 1: level = (!modLaneIsGate(l) && ((l.rampMask >> c) & 1u)) ? 2 : 0; break;
                    case 2: level = c == s_modLane ? 3 : (p.lane[c].dest != Dest::None ? 1 : 0); break;
                    default: level = p.lane[c].muted ? 3 : 0; break;
                }
                if ((heldPads >> pad) & 1u)
                    level = 3;
            }
            else if (c < kStages && row == 0 && loopyPadsActive(s_screen))
            {
                if (!e.isRunning())
                    level = 2; // Stage Player
                else
                {
                    const int lo = s_loopB < 0 ? s_loopA : (s_loopA < s_loopB ? s_loopA : s_loopB);
                    const int hi = s_loopB < 0 ? s_loopA : (s_loopA < s_loopB ? s_loopB : s_loopA);
                    level = c == playing ? 3 : ((s_loopA >= 0 && c >= lo && c <= hi) ? 2 : 1);
                }
                if ((s_heldLoop >> c) & 1u || s_auditionMask[c])
                    level = 3;
            }
            else if (row == 0 && c >= kFnCol && c < kFnCol + FnCount)
            {
                switch (c - kFnCol)
                {
                    case FnLoopy: level = !s_loopyMode ? 1 : (s_loopA >= 0 ? 3 : 2); break;
                    case FnMute1:
                    case FnMute2:
                        level = p.track[c - kFnCol - FnMute1].muted ? 3 : 1;
                        if (s_screen == Screen::Chain)
                        {
                            const Chain& ch = polixChain();
                            const int sel = s_row[kChainList];
                            const uint8_t m = sel < ch.length ? ch.link[sel].mutes : s_nextMutes;
                            level = ((m >> (c - kFnCol - FnMute1)) & 1u) ? 3 : 1;
                        }
                        break;
                    default:
                    {
                        bool any = false;
                        for (const ModLaneData& l : p.lane)
                            any |= l.muted;
                        level = any ? 3 : 1;
                        if (s_screen == Screen::Chain)
                        {
                            const Chain& ch = polixChain();
                            const int sel = s_row[kChainList];
                            const uint8_t m = sel < ch.length ? ch.link[sel].mutes : s_nextMutes;
                            level = (m & 4u) ? 3 : 1;
                        }
                        break;
                    }
                }
            }
            else if (row == 1 && c >= kFnCol && c < kFnCol + Fn2Count)
            {
                switch (s_screen == Screen::Chain ? (c - kFnCol == FnRand ? 10 : (c - kFnCol == FnPresets ? FnPresets : 11))
                                                  : c - kFnCol)
                {
                    case 10: level = polixChainEnabled() ? 3 : 1; break; // CHAIN on / off
                    case 11: level = 0; break;
                    case FnUndo: level = s_undo.valid ? 2 : 1; break;
                    case FnPresets: level = (s_screen == Screen::Presets || s_screen == Screen::Chain) ? 3 : 1; break;
                    default:
                        level = (s_screen == Screen::Global || s_screen == Screen::Presets) ? 0 : 1;
                        break;
                }
            }
            else if (c < kStages)
            {
                level = laneLevel(p, s_track, c, laneOfRow(row));
                if (row == 0)
                    level = (c == playing) ? 3 : (level > 2 ? 2 : level);
                if ((heldPads >> pad) & 1u)
                    level = 3;
            }
            if (row == s_copyRow && c == s_copyCol && c < kStages)
                level = 3; // copy source
            if (padLevel[pad] != level)
            {
                padLevel[pad] = static_cast<uint8_t>(level);
                padsBacklight.setFrontLayer(level > 0, static_cast<uint8_t>(levels[level]), static_cast<uint8_t>(pad));
            }
        }
    }
}

// ------------------------------------------------------------------------------- input

void cPolixScreen::onPad(uint8_t pad, uint8_t state)
{
    const int row = pad / kPadCols, c = pad % kPadCols;
    if (row >= kPadRows)
        return;
    if (c >= kFnCol && s_screen == Screen::Chain && row >= 2)
    {
        const int slot = (row - 2) * 4 + (c - kFnCol);
        const uint8_t bit = static_cast<uint8_t>(1u << slot);
        if (state == padPress)
        {
            if (s_chainSlotHeld == 0)
                s_chainSlotDeleted = false;
            s_chainSlotHeld |= bit;
            if (shiftHeld())
            {
                s_chainSlotDeleted = true; // saved: no load on release
                onChainSlotPad(slot);
            }
        }
        else if (s_chainSlotHeld & bit)
        {
            s_chainSlotHeld &= static_cast<uint8_t>(~bit);
            if (!s_chainSlotDeleted)
                onChainSlotPad(slot);
        }
        dirty = true;
        return;
    }
    if (pad == kScalePad)
    {
        if (state == padPress)
            toggleScalePage();
        dirty = true;
        return;
    }
    if (c >= kFnCol)
    {
        if (row == 0 && c < kFnCol + FnCount && state == padPress)
            onFunctionPad(c - kFnCol);
        if (row == 1 && c < kFnCol + Fn2Count && state == padPress)
            onFunctionPad2(c - kFnCol);
        dirty = true;
        return;
    }
    if (s_screen == Screen::Presets)
    {
        onPresetPad(row, c, state == padPress);
        dirty = true;
        return;
    }
    if (s_screen == Screen::Chain)
    {
        if (state == padPress)
            onChainPresetPad(row, c);
        dirty = true;
        return;
    }
    if (s_screen == Screen::Scale)
    {
        static const int8_t kBlackAt[8] = { 1, 3, -1, 6, 8, 10, -1, -1 };
        static const int8_t kWhiteAt[8] = { 0, 2, 4, 5, 7, 9, 11, -1 };
        const int pc = row == 1 ? kBlackAt[c] : (row == 2 ? kWhiteAt[c] : -1);
        if (state == padPress && pc >= 0 && !toggleScaleNote(polixPreset(), polixSettings(), pc))
            message(scaleIsUser(polixPreset()) ? "A scale needs at least one note"
                                               : "Factory scale: press Copy to edit it as a user scale");
        dirty = true;
        return;
    }
    const uint64_t bit = 1ull << pad;
    if (state == padPress && copyHeld())
    {
        onCopyPad(row, c);
        dirty = true;
        return;
    }
    if (state != padPress && (s_copyPads & bit))
    {
        s_copyPads &= ~bit; // release of a copy / paste pad: no tap action
        dirty = true;
        return;
    }
    if (row == 0 && loopyPadsActive(s_screen))
    {
        onLoopyPad(c, state == padPress);
        dirty = true;
        return;
    }
    if (state == padPress)
    {
        if (heldPads == 0)
            jogged = false;
        heldPads |= (1ull << pad);
        s_stage = static_cast<uint8_t>(c);
    }
    else
    {
        heldPads &= ~(1ull << pad);
        if (!jogged)
            editedByHand();
        if (!jogged && s_screen == Screen::Mod)
        {
            Preset& p = polixPreset();
            switch (row)
            {
                case 0:
                    tapModStage(p, s_modLane, c);
                    polixLearnCc(0, s_modLane, c);
                    break;
                case 1: toggleModRamp(p, s_modLane, c); break;
                case 2: s_modLane = static_cast<uint8_t>(c); break;
                default: p.lane[c].muted = !p.lane[c].muted; break;
            }
        }
        else if (!jogged)
        {
            tapLane(polixPreset(), s_track, c, laneOfRow(row));
        }
    }
    dirty = true;
}

void cPolixScreen::onJog(int16_t delta)
{
    Preset& p = polixPreset();
    GlobalSettings& g = polixSettings();
    const bool coarse = shiftHeld();
    const int knob = heldCtrl();
    if (knob >= 0)
    {
        polixSetCtrl(knob, p.ctrl[knob].value + delta * (coarse ? 8 : 1));
    }
    else if (heldPads && s_screen == Screen::Mod)
    {
        jogged = true;
        editedByHand();
        for (int pad = 0; pad < kPadCols; pad++) // row 1: stage values
            if ((heldPads >> pad) & 1u)
            {
                stepModStage(p, s_modLane, pad, delta, coarse);
                polixLearnCc(0, s_modLane, pad); // stopped: send the CC once (MIDI learn)
            }
    }
    else if (heldPads)
    {
        jogged = true;
        editedByHand();
        for (int pad = 0; pad < kPadRows * kPadCols; pad++)
            if ((heldPads >> pad) & 1u)
            {
                stepLane(p, g, s_track, pad % kPadCols, laneOfRow(pad / kPadCols), delta, coarse);
                if (laneOfRow(pad / kPadCols) == Lane::Cv)
                    polixLearnCc(1, s_track, pad % kPadCols);
            }
    }
    else if (s_screen == Screen::Stages)
    {
        editedByHand();
        stepLane(p, g, s_track, s_stage, s_lane, delta, coarse);
        if (s_lane == Lane::Cv)
            polixLearnCc(1, s_track, s_stage);
    }
    else if (s_screen == Screen::Chain)
    {
        Chain& ch = polixChain();
        const int sel = s_row[kChainList];
        if (sel < ch.length && chainEditable())
        {
            const int r = ch.link[sel].repeats + delta * (coarse ? 8 : 1);
            ch.link[sel].repeats = static_cast<uint8_t>(r < 1 ? 1 : (r > 64 ? 64 : r));
        }
    }
    else
    {
        editedByHand();
        paramStep(p, g, pageOf(s_screen), paramTarget(), s_row[listIndex(s_screen)], delta, coarse);
    }
    dirty = true;
}

void cPolixScreen::onScreenButton(uint8_t button)
{
    switch (button)
    {
        case interfaceButton0:
        case interfaceButton1:
            if (copyHeld())
            {
                // Copy + TRK n (source), then the other TRK (paste): stage lanes on the Stages
                // page, track settings on the Track page (manual p.164).
                const int t = button - interfaceButton0;
                if (s_copyTrack < 0)
                    s_copyTrack = static_cast<int8_t>(t);
                else if (t != s_copyTrack)
                {
                    if (s_screen == Screen::Stages)
                        copyTrackStages(polixPreset(), s_copyTrack, t);
                    else if (s_screen == Screen::Track)
                        copyTrackSettings(polixPreset(), s_copyTrack, t);
                    editedByHand();
                }
                break;
            }
            s_track = static_cast<uint8_t>(button - interfaceButton0);
            if (s_loopA >= 0)
                applyLoop(); // "Current" target follows the selected track
            break;
        case interfaceButton2:
            s_screen = Screen::Stages;
            break;
        case interfaceButton3:
            s_screen = Screen::Track;
            break;
        case interfaceButton4:
            s_screen = Screen::Mod;
            break;
        case interfaceButton5:
            s_screen = Screen::Global;
            break;
        case interfaceButton6:
            mtConfig.polix.run = mtConfig.polix.run ? 0 : 1;
            saveConfig();
            break;
        case interfaceButton7:
            polixReset();
            break;
        default:
            break;
    }
    dirty = true;
}

void cPolixScreen::onArrow(uint8_t button)
{
    if (s_screen != Screen::Stages && (button == interfaceButtonUp || button == interfaceButtonDown))
    {
        const int step = shiftHeld() ? visibleRows(s_screen) : 1;
        moveRow(button == interfaceButtonDown ? step : -step);
    }
    else if (s_screen == Screen::Scale && (button == interfaceButtonLeft || button == interfaceButtonRight))
    {
        const int step = (button == interfaceButtonRight ? 1 : -1) * (shiftHeld() ? 10 : 1);
        s_scaleCopyTo = static_cast<uint8_t>((s_scaleCopyTo + step + 100) % 100);
    }
    else if ((s_screen == Screen::Presets || s_screen == Screen::Chain) &&
             (button == interfaceButtonLeft || button == interfaceButtonRight))
    {
        s_bankGroup = button == interfaceButtonRight ? 1 : 0;
        s_presetHeld = 0;
    }
    else if (s_screen == Screen::Mod && (button == interfaceButtonLeft || button == interfaceButtonRight))
    {
        if (button == interfaceButtonLeft && s_modLane > 0)
            s_modLane--;
        else if (button == interfaceButtonRight && s_modLane < kModLanes - 1)
            s_modLane++;
    }
    else if (button == interfaceButtonLeft && s_stage > 0)
    {
        s_stage--;
    }
    else if (button == interfaceButtonRight && s_stage < kStages - 1)
    {
        s_stage++;
    }
    else if (button == interfaceButtonUp || button == interfaceButtonDown)
    {
        const int n = static_cast<int>(Lane::Count) - kEditLaneFirst;
        const int i = static_cast<int>(s_lane) - kEditLaneFirst + (button == interfaceButtonDown ? 1 : n - 1);
        s_lane = static_cast<Lane>(kEditLaneFirst + i % n);
    }
    dirty = true;
}

void cPolixScreen::onDelete()
{
    Preset& p = polixPreset();
    if (s_screen == Screen::Presets && s_presetHeld)
    {
        s_presetDeleted = true; // no load on release
        for (int pad = 0; pad < kPadRows * kPadCols; pad++)
            if ((s_presetHeld >> pad) & 1u)
            {
                char name[8], text[32];
                const int slot = presetSlotOf(pad / kPadCols, pad % kPadCols);
                slotName(slot, name, sizeof name);
                polixPresetClear(slot);
                snprintf(text, sizeof text, "Cleared %s", name);
                message(text);
            }
        dirty = true;
        return;
    }
    if (s_screen == Screen::Chain)
    {
        Chain& ch = polixChain();
        char text[32];
        if (s_chainSlotHeld)
        {
            s_chainSlotDeleted = true;
            for (int slot = 0; slot < kChainSlots; slot++)
                if ((s_chainSlotHeld >> slot) & 1u)
                {
                    polixChainClearSlot(slot);
                    snprintf(text, sizeof text, "Cleared chain slot %d", slot + 1);
                    message(text);
                }
        }
        else if (chainEditable())
        {
            if (shiftHeld())
            {
                ch = Chain{};
                s_row[kChainList] = s_top[kChainList] = 0;
                message("Chain cleared");
            }
            else if (s_row[kChainList] < ch.length)
            {
                chainDelete(ch, s_row[kChainList]);
            }
        }
        dirty = true;
        return;
    }
    editedByHand();
    if (heldPads && s_screen == Screen::Mod)
    {
        jogged = true;
        for (int pad = 0; pad < kPadCols; pad++)
            if ((heldPads >> pad) & 1u)
                clearModStage(p, s_modLane, pad);
    }
    else if (heldPads)
    {
        jogged = true;
        for (int pad = 0; pad < kPadRows * kPadCols; pad++)
            if ((heldPads >> pad) & 1u)
                clearLane(p, s_track, pad % kPadCols, laneOfRow(pad / kPadCols));
    }
    else if (s_screen == Screen::Stages)
    {
        clearLane(p, s_track, s_stage, s_lane);
    }
    else
    {
        paramReset(p, polixSettings(), pageOf(s_screen), paramTarget(), s_row[listIndex(s_screen)]);
    }
    dirty = true;
}

void cPolixScreen::onInsert()
{
    // Chain page: insert a copy of the selected link (an empty-preset link on the "new" row).
    if (s_screen != Screen::Chain || !chainEditable())
        return;
    Chain& ch = polixChain();
    const int sel = s_row[kChainList];
    ChainLink l;
    if (sel < ch.length)
        l = ch.link[sel];
    if (!chainInsert(ch, sel, l))
        message("A chain has at most 32 links");
    dirty = true;
}

void cPolixScreen::onCopyButton()
{
    // Scale page: copy the scale in use into the chosen user slot and select it. (On the other
    // pages Copy is held for copy / paste, see onPad.)
    if (s_screen != Screen::Scale)
        return;
    char text[40];
    copyScaleToUser(polixPreset(), polixSettings(), s_scaleCopyTo);
    snprintf(text, sizeof text, "Copied to User %d-%d", s_scaleCopyTo / 10 + 1, s_scaleCopyTo % 10 + 1);
    message(text);
    dirty = true;
}
