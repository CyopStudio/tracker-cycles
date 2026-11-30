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
#include "../engine/polix_engine.h"
#include "../host/polix_host.h"

cPolixScreen polixScreen;

using namespace polix;

namespace
{

// ------------------------------------------------------------------------------- state

uint8_t s_track = 0;                       // selected note track (EDIT lanes, playhead on pads)
uint8_t s_stage = 0;                       // selected stage (jog without a held pad)
Lane s_lane = Lane::Slide;                 // EDIT lane on pad row 4
constexpr int kPadRows = 4, kPadCols = 12;
const Lane kRowLane[3] = { Lane::Slider, Lane::PulseCount, Lane::GateType };

Lane laneOfRow(int row)
{
    return row < 3 ? kRowLane[row] : s_lane;
}

// ------------------------------------------------------------------------------- view

// What the view draws: prepared in the main loop, the control only emits commands.
struct ViewModel
{
    char header[96];
    char note[2][kStages][8];
    char info[2][kStages][12];
    char lane[2][kStages][8];
    int8_t playing[2];
    uint8_t skip[2];      // bit per stage
    uint8_t inPool[2];    // bit per stage: inside LEN (from the offset)
    uint8_t selTrack;
    uint8_t selStage;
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
} // namespace col

constexpr int kBoxX = 52, kBoxW = 86, kBoxGap = 7;
constexpr int kRowY[2] = { 78, 236 };
constexpr int kBoxH = 140;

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
        const int big = fonts[3].handle, small = fonts[4].handle, mid = fonts[2].handle;
        API_SAVE_CONTEXT();
        API_COLOR(col::text);
        API_CMD_TEXT(20, 44, small, 0, vm->header);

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
        API_RESTORE_CONTEXT();
    }

  private:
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
    static char runText[16], orderText[24], dirText[16];
    const TrackData& td = polixPreset().track[s_track];
    snprintf(runText, sizeof runText, "Run: %s", mtConfig.polix.run ? "On" : "Off");
    snprintf(orderText, sizeof orderText, "%s", orderName(td.order));
    snprintf(dirText, sizeof dirText, "%s", td.direction == Direction::Forward ? "Forward" : "Reverse");
    const char* texts[8] = { "TRK 1", "TRK 2", "< Lane", "Lane >", runText, "Reset", orderText, dirText };
    for (int i = 0; i < 8; i++)
    {
        display.setControlText(label[i], texts[i]);
        const bool active = (i == s_track) || (i == 4 && mtConfig.polix.run);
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
    const GlobalSettings& g = polixSettings();
    const bool coarse = shiftHeld();
    if (heldPads)
    {
        jogged = true;
        for (int pad = 0; pad < kPadRows * kPadCols; pad++)
            if ((heldPads >> pad) & 1u)
                stepLane(p, g, s_track, pad % kPadCols, laneOfRow(pad / kPadCols), delta, coarse);
    }
    else
    {
        stepLane(p, g, s_track, s_stage, s_lane, delta, coarse);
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
        case interfaceButton3:
        {
            const int n = static_cast<int>(Lane::Count) - kEditLaneFirst;
            int i = static_cast<int>(s_lane) - kEditLaneFirst + (button == interfaceButton3 ? 1 : n - 1);
            s_lane = static_cast<Lane>(kEditLaneFirst + i % n);
            break;
        }
        case interfaceButton4:
            mtConfig.polix.run = mtConfig.polix.run ? 0 : 1;
            saveConfig();
            break;
        case interfaceButton5:
            polixReset();
            break;
        case interfaceButton6: // ORDER (interim, until the Phase 4 ORDER screen): next, Shift = previous
            stepOrder(polixPreset(), s_track, shiftHeld() ? -1 : 1);
            break;
        case interfaceButton7: // DIRECTION
            toggleDirection(polixPreset(), s_track);
            break;
        default:
            break;
    }
    dirty = true;
}

void cPolixScreen::onArrow(uint8_t button)
{
    if (button == interfaceButtonLeft && s_stage > 0)
        s_stage--;
    else if (button == interfaceButtonRight && s_stage < kStages - 1)
        s_stage++;
    else if (button == interfaceButtonUp || button == interfaceButtonDown)
        onScreenButton(button == interfaceButtonDown ? interfaceButton3 : interfaceButton2);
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
    else
    {
        clearLane(p, s_track, s_stage, s_lane);
    }
    dirty = true;
}
