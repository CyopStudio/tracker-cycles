// See polix_screen.h. Firmware-only: the editing rules live in core/polix/edit (host-tested).
#include "polix_screen.h"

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
    Global,
};

uint8_t s_track = 0;       // selected note track (EDIT lanes, Track page, playhead on pads)
uint8_t s_stage = 0;       // selected stage (jog without a held pad, Stages page)
Lane s_lane = Lane::Slide; // EDIT lane on pad row 4
Screen s_screen = Screen::Stages;
int16_t s_row[2] = {};     // selected row on the Track / Global page
int16_t s_top[2] = {};     // first visible row
constexpr int kPadRows = 4, kPadCols = 12;
constexpr int kListRows = 14;
const Lane kRowLane[3] = { Lane::Slider, Lane::PulseCount, Lane::GateType };

Lane laneOfRow(int row)
{
    return row < 3 ? kRowLane[row] : s_lane;
}

Page pageOf(Screen s)
{
    return s == Screen::Global ? Page::Global : Page::Track;
}

int listIndex(Screen s)
{
    return s == Screen::Global ? 1 : 0;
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
    // Track / Global pages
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
constexpr int kRowY[2] = { 78, 236 };
constexpr int kBoxH = 140;
constexpr int kListY = 72, kListH = 24;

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
        API_CMD_TEXT(20, 44, fonts[4].handle, 0, vm->header);
        if (vm->screen == static_cast<uint8_t>(Screen::Stages))
            drawStages();
        else
            drawList();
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

    void drawList()
    {
        const int small = fonts[4].handle, mid = fonts[2].handle;
        for (int r = 0; r < vm->rows; r++)
        {
            const int y = kListY + r * kListH;
            if (r == vm->selRow)
                rect(14, y - 2, 760, kListH - 2, col::rowSel);
            API_COLOR(col::dim);
            API_CMD_TEXT(24, y + kListH / 2 - 1, small, OPT_CENTERY, vm->group[r]);
            API_COLOR(col::text);
            API_CMD_TEXT(120, y + kListH / 2 - 1, mid, OPT_CENTERY, vm->name[r]);
            API_COLOR(r == vm->selRow ? col::play : col::text);
            API_CMD_TEXT(420, y + kListH / 2 - 1, mid, OPT_CENTERY, vm->value[r]);
        }
        // scroll bar
        if (vm->scrollTotal > vm->scrollSize && vm->scrollTotal > 0)
        {
            const int h = kListRows * kListH;
            rect(784, kListY, 4, h, col::boxDim);
            rect(784, kListY + h * vm->scrollPos / vm->scrollTotal, 4, h * vm->scrollSize / vm->scrollTotal,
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
    const int n = paramCount(pageOf(s_screen));
    s_row[li] = static_cast<int16_t>(s_row[li] + delta < 0 ? 0 : (s_row[li] + delta >= n ? n - 1 : s_row[li] + delta));
    if (s_row[li] < s_top[li])
        s_top[li] = s_row[li];
    if (s_row[li] >= s_top[li] + kListRows)
        s_top[li] = static_cast<int16_t>(s_row[li] - kListRows + 1);
}

} // namespace

// ------------------------------------------------------------------------------- module

void cPolixScreen::start(uint32_t)
{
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
                                               (mtConfig.polix.run << 8) | (polixPlaying() << 9));
    if (sig != lastSignature)
    {
        lastSignature = sig;
        // the list pages don't show the playhead: only the pads need it
        if (s_screen == Screen::Stages)
            dirty = true;
        else
            refreshPads();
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
    static char runText[16], laneText[24];
    snprintf(runText, sizeof runText, "Run: %s", mtConfig.polix.run ? "On" : "Off");
    snprintf(laneText, sizeof laneText, "%s", s_screen == Screen::Stages ? laneName(s_lane) : "");
    const char* texts[8] = { "TRK 1", "TRK 2", "Stages", "Track", "Global", runText, "Reset", laneText };
    for (int i = 0; i < 8; i++)
    {
        display.setControlText(label[i], texts[i]);
        const bool active = (i == s_track) || (i == 2 + static_cast<int>(s_screen)) || (i == 5 && mtConfig.polix.run);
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
        snprintf(s_vm.header, sizeof s_vm.header, "TRK %d   Lane: %s   Stage %d   TRK 1 %s %s / TRK 2 %s %s   %s",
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
        const int n = paramCount(page);
        if (s_screen == Screen::Track)
            snprintf(s_vm.header, sizeof s_vm.header, "TRK %d settings   (Up/Down: row   jog: value   Shift: coarse   Delete: default)",
                     s_track + 1);
        else
            snprintf(s_vm.header, sizeof s_vm.header, "Global settings   (Up/Down: row   jog: value   Shift: coarse   Delete: default)");
        s_vm.rows = 0;
        for (int r = 0; r < kListRows && s_top[li] + r < n; r++)
        {
            const int idx = s_top[li] + r;
            snprintf(s_vm.group[r], sizeof s_vm.group[r], "%s", paramGroup(page, idx));
            snprintf(s_vm.name[r], sizeof s_vm.name[r], "%s", paramName(page, idx));
            paramText(p, g, page, s_track, idx, s_vm.value[r], sizeof s_vm.value[r]);
            s_vm.rows++;
        }
        s_vm.selRow = static_cast<int8_t>(s_row[li] - s_top[li]);
        s_vm.scrollPos = static_cast<uint8_t>(s_top[li]);
        s_vm.scrollSize = kListRows;
        s_vm.scrollTotal = static_cast<uint8_t>(n);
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
    const int playing = e.isRunning() ? e.currentStage(s_track) : -1;
    for (int row = 0; row < kPadRows; row++)
    {
        for (int c = 0; c < kPadCols; c++)
        {
            const int pad = row * kPadCols + c;
            int level = 0;
            if (c < kStages)
            {
                level = laneLevel(p, s_track, c, laneOfRow(row));
                if (row == 0)
                    level = (c == playing) ? 3 : (level > 2 ? 2 : level);
                if ((heldPads >> pad) & 1u)
                    level = 3;
            }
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
    if (c >= kStages || row >= kPadRows)
        return;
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
            tapLane(polixPreset(), s_track, c, laneOfRow(row));
    }
    dirty = true;
}

void cPolixScreen::onJog(int16_t delta)
{
    Preset& p = polixPreset();
    GlobalSettings& g = polixSettings();
    const bool coarse = shiftHeld();
    if (heldPads)
    {
        jogged = true;
        for (int pad = 0; pad < kPadRows * kPadCols; pad++)
            if ((heldPads >> pad) & 1u)
                stepLane(p, g, s_track, pad % kPadCols, laneOfRow(pad / kPadCols), delta, coarse);
    }
    else if (s_screen == Screen::Stages)
    {
        stepLane(p, g, s_track, s_stage, s_lane, delta, coarse);
    }
    else
    {
        paramStep(p, g, pageOf(s_screen), s_track, s_row[listIndex(s_screen)], delta, coarse);
    }
    dirty = true;
}

void cPolixScreen::onScreenButton(uint8_t button)
{
    switch (button)
    {
        case interfaceButton0:
        case interfaceButton1:
            s_track = static_cast<uint8_t>(button - interfaceButton0);
            break;
        case interfaceButton2:
            s_screen = Screen::Stages;
            break;
        case interfaceButton3:
            s_screen = Screen::Track;
            break;
        case interfaceButton4:
            s_screen = Screen::Global;
            break;
        case interfaceButton5:
            mtConfig.polix.run = mtConfig.polix.run ? 0 : 1;
            saveConfig();
            break;
        case interfaceButton6:
            polixReset();
            break;
        case interfaceButton7: // EDIT lane: next, Shift = previous (Stages page)
        {
            if (s_screen != Screen::Stages)
                break;
            const int n = static_cast<int>(Lane::Count) - kEditLaneFirst;
            const int i = static_cast<int>(s_lane) - kEditLaneFirst + (shiftHeld() ? n - 1 : 1);
            s_lane = static_cast<Lane>(kEditLaneFirst + i % n);
            break;
        }
        default:
            break;
    }
    dirty = true;
}

void cPolixScreen::onArrow(uint8_t button)
{
    if (s_screen != Screen::Stages && (button == interfaceButtonUp || button == interfaceButtonDown))
    {
        const int step = shiftHeld() ? kListRows : 1;
        moveRow(button == interfaceButtonDown ? step : -step);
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
    if (heldPads)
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
        paramReset(p, polixSettings(), pageOf(s_screen), s_track, s_row[listIndex(s_screen)]);
    }
    dirty = true;
}
