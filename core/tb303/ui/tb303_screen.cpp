#ifdef FEATURE_TB303

#include "tb303_screen.h"

#include "../tb303_synth.h"

#include "FT812.h"
#include "core/interface.h"
#include "core/interfaceDefs.h"
#include "core/interfacePopups.h"
#include "display.h"
#include "fileManager.h"
#include "mtAudioEngine.h"
#include "mtPadBoard.h"
#include "mtPadsBacklight.h"
#include "mtSequencer.h"
#include "performanceMode/performanceMode.h"

#include <cstdio>
#include <cstring>

using namespace tb303;

Tb303Screen tb303Screen;

namespace
{

// The mix, after the parameters of the synth.
enum MixId : uint8_t
{
    kLevel = kParamCount,
    kPan,
    kReverb,
    kDelay,
    kNothing,
};

constexpr int kRows = 4;
constexpr int kColumns = 7;
const uint8_t kGrid[kRows][kColumns] = {
    { kWave, kTune, kSawCurve, kSquareBias, kSquareSlope, kFilterDrive, kResonanceMax },
    { kFilterType, kCutoff, kResonance, kEnvMod, kDecay, kAttack, kVolume },
    { kAccent, kAccentBuild, kAccentFrom, kSlideTime, kDrive, kAsymmetry, kNothing },
    { kUnit, kQuirk, kDrift, kLevel, kPan, kReverb, kDelay },
};

constexpr uint8_t kLoadKey = 254, kSaveKey = 255;
const uint8_t kKeys[2][7] = {
    { kCutoff, kResonance, kReverb, kDelay, kLevel, kPan, kLoadKey },
    { kEnvMod, kDecay, kAccent, kDrive, kWave, kFilterType, kSaveKey },
};

constexpr int kListRows = 14;
constexpr int kEnvPoints = 40;

uint8_t s_row = 1, s_column = 1; // Cutoff
uint8_t s_page;
bool s_listing; // the patches instead of the parameters
int s_listAt, s_listTop, s_listCount;
bool s_dirtyView, s_dirtyGraphs;
char s_message[32];
uint8_t s_messageTicks;
uint64_t s_padsHeld;

struct View
{
    char name[kRows][kColumns][12];
    char value[kRows][kColumns][12];
    char list[kListRows][40];
    char key[8][12];
    char keyValue[8][12];
    char title[48];
    int8_t scope[kTb303ScopePoints];
    uint8_t env[2][kEnvPoints]; // plain and accented, 0..100
};
View s_view;

namespace color
{
constexpr uint32_t text = 0xD8DCE2;
constexpr uint32_t dim = 0x8A919C;
constexpr uint32_t panel = 0x14161A;
constexpr uint32_t line = 0x2A2E35;
constexpr uint32_t select = 0x22426E;
constexpr uint32_t wave = 0x12E6BE;
constexpr uint32_t accent = 0xD0191C;
} // namespace color

constexpr int kGraphY = 36, kGraphH = 126;
constexpr int kGridX = 10, kGridY = 172, kCellW = 111, kCellH = 60;

void box(int x, int y, int w, int h, uint32_t c)
{
    API_COLOR(c);
    API_BEGIN(RECTS);
    API_VERTEX2F(x, y);
    API_VERTEX2F(x + w, y + h);
    API_END();
}

class ViewBase : public cDisplayControl
{
  public:
    explicit ViewBase(strControlProperties* p)
      : cDisplayControl(controlIdSimpleText, 1)
    {
        style = p ? p->style : 0;
    }
    void setStyle(uint32_t s) override { style = s; }
    void setText(const char*) override {}
    void setValue(int) override {}
    void setColors(const uint32_t*) override {}
    void setData(void*) override {}
};

class GridView : public ViewBase
{
  public:
    using ViewBase::ViewBase;
    void update() override
    {
        const int small = fonts[4].handle, middle = fonts[2].handle;
        API_SAVE_CONTEXT();
        if (s_listing)
        {
            for (int i = 0; i < kListRows && s_view.list[i][0]; i++)
            {
                const int y = 38 + i * 27;
                if (s_listTop + i == s_listAt)
                {
                    box(14, y, 560, 24, color::select);
                }
                API_COLOR(s_listTop + i < kPresetCount ? color::text : color::wave);
                API_CMD_TEXT(24, y + 12, middle, OPT_CENTERY, s_view.list[i]);
            }
            API_RESTORE_CONTEXT();
            return;
        }
        for (int row = 0; row < kRows; row++)
        {
            box(kGridX, kGridY + row * kCellH, kColumns * kCellW, kCellH - 6, color::panel);
            for (int column = 0; column < kColumns; column++)
            {
                if (kGrid[row][column] == kNothing)
                {
                    continue;
                }
                const int x = kGridX + column * kCellW, y = kGridY + row * kCellH;
                const bool here = row == s_row && column == s_column;
                if (here)
                {
                    box(x + 1, y + 1, kCellW - 4, kCellH - 8, color::select);
                }
                API_COLOR(here ? color::text : color::dim);
                API_CMD_TEXT(x + kCellW / 2, y + 15, small, OPT_CENTER, s_view.name[row][column]);
                API_COLOR(color::text);
                API_CMD_TEXT(x + kCellW / 2, y + 37, middle, OPT_CENTER, s_view.value[row][column]);
            }
        }
        API_RESTORE_CONTEXT();
    }
};

class GraphView : public ViewBase
{
  public:
    using ViewBase::ViewBase;
    void update() override
    {
        const int small = fonts[4].handle;
        const int middle = kGraphY + kGraphH / 2;
        API_SAVE_CONTEXT();
        box(kGridX, kGraphY, 440, kGraphH, color::panel);
        box(kGridX + 448, kGraphY, 329, kGraphH, color::panel);
        API_COLOR(color::dim);
        API_CMD_TEXT(kGridX + 8, kGraphY + 12, small, OPT_CENTERY, "Waveform");
        API_CMD_TEXT(kGridX + 456, kGraphY + 12, small, OPT_CENTERY, "Filter sweep");
        API_COLOR(color::accent);
        API_CMD_TEXT(kGridX + 769, kGraphY + 12, small, OPT_CENTERY | OPT_RIGHTX, "accent");

        API_LINE_WIDTH(8);
        API_COLOR(color::line);
        API_BEGIN(LINES);
        API_VERTEX2F(kGridX, middle);
        API_VERTEX2F(kGridX + 440, middle);
        API_END();

        API_LINE_WIDTH(20);
        API_COLOR(color::wave);
        API_BEGIN(LINE_STRIP);
        for (int i = 0; i < kTb303ScopePoints; i++)
        {
            API_VERTEX2F(kGridX + 4 + i * 432 / (kTb303ScopePoints - 1),
                         middle - s_view.scope[i] * (kGraphH / 2 - 6) / 100);
        }
        API_END();
        for (int curve = 1; curve >= 0; curve--)
        {
            API_COLOR(curve ? color::accent : color::wave);
            API_BEGIN(LINE_STRIP);
            for (int i = 0; i < kEnvPoints; i++)
            {
                API_VERTEX2F(kGridX + 454 + i * 317 / (kEnvPoints - 1),
                             kGraphY + kGraphH - 6 - s_view.env[curve][i] * (kGraphH - 32) / 100);
            }
            API_END();
        }
        API_RESTORE_CONTEXT();
    }
};

void say(const char* text)
{
    snprintf(s_message, sizeof(s_message), "%s", text);
    s_messageTicks = 60; // about 2 s
    s_dirtyView = true;
}

uint8_t selected()
{
    return kGrid[s_row][s_column];
}

const char* nameOf(int id)
{
    switch (id)
    {
        case kLevel: return "Level";
        case kPan: return "Pan";
        case kReverb: return "Reverb";
        case kDelay: return "Delay";
        case kNothing: return "";
        default: return paramInfo(id).name;
    }
}

void valueOf(int id, char* text, size_t size)
{
    const SynthPartSettings& s = tb303Settings();
    switch (id)
    {
        case kLevel:
            if (s.gainDb <= kTb303GainMin)
            {
                snprintf(text, size, "Off");
            }
            else
            {
                snprintf(text, size, "%d dB", static_cast<int>(s.gainDb));
            }
            break;
        case kPan:
        {
            const int pan = static_cast<int>(s.panning);
            snprintf(text, size, pan == 0 ? "C" : (pan < 0 ? "L %d" : "R %d"), pan < 0 ? -pan : pan);
            break;
        }
        case kReverb: snprintf(text, size, "%d", static_cast<int>(s.reverbSend)); break;
        case kDelay: snprintf(text, size, "%d", static_cast<int>(s.delaySend)); break;
        case kNothing: text[0] = 0; break;
        default: formatParam(id, tb303Part().param(id), text, size); break;
    }
}

void setMix(int id, float value)
{
    SynthPartSettings& s = tb303Settings();
    using Engine = audioEngine;
    Engine::SynthParam param = Engine::kVolume;
    switch (id)
    {
        case kLevel: s.gainDb = value = std::clamp(value, kTb303GainMin, kTb303GainMax); break;
        case kPan:
            s.panning = value = std::clamp(value, -100.0f, 100.0f);
            param = Engine::kPanning;
            break;
        case kReverb:
            s.reverbSend = value = std::clamp(value, 0.0f, 100.0f);
            param = Engine::kReverbSend;
            break;
        case kDelay:
            s.delaySend = value = std::clamp(value, 0.0f, 100.0f);
            param = Engine::kDelaySend;
            break;
        default: return;
    }
    engine.setSynthParam(param, 0, value, Engine::kInstrument);
}

float mixOf(int id)
{
    const SynthPartSettings& s = tb303Settings();
    return id == kLevel ? s.gainDb
                        : (id == kPan ? s.panning : (id == kReverb ? s.reverbSend : s.delaySend));
}

void selectId(int id)
{
    for (int row = 0; row < kRows; row++)
    {
        for (int column = 0; column < kColumns; column++)
        {
            if (kGrid[row][column] == id)
            {
                s_row = static_cast<uint8_t>(row);
                s_column = static_cast<uint8_t>(column);
            }
        }
    }
}

void drawSweep()
{
    const Part& part = tb303Part();
    const float amount[2] = { part.param(kEnvMod),
                              std::min(part.param(kEnvMod) + part.param(kAccent), 1.5f) };
    const float decay[2] = { part.param(kDecay), std::min(part.param(kDecay), 0.2f) };
    const float attack = std::max(part.param(kAttack), 0.0005f);
    for (int curve = 0; curve < 2; curve++)
    {
        for (int i = 0; i < kEnvPoints; i++)
        {
            const float t = static_cast<float>(i) * (0.8f / (kEnvPoints - 1)); // seconds
            const float rise = i == 0 ? 0.0f : 1.0f - expOf(-3.0f * t / attack);
            const float level =
              amount[curve] * rise * expOf(-3.0f * std::max(t - attack, 0.0f) / decay[curve]);
            s_view.env[curve][i] = static_cast<uint8_t>(level * (100.0f / 1.5f));
        }
    }
}

void openList()
{
    s_listCount = tb303PatchCount(true);
    s_listAt = 0;
    for (int i = 0; i < s_listCount; i++)
    {
        if (strcmp(tb303PatchName(i), tb303Settings().patchName) == 0)
        {
            s_listAt = i;
        }
    }
    s_listing = true;
}

// ---- input ----

void switchModule(uint8_t button)
{
    if (!performanceMode.canPerformanceModeContinueAfterSwitchingTo(button))
    {
        performanceMode.turnOffAtEndOfPattern();
    }
    tb303Screen.eventFunct(eventSwitchModule, &tb303Screen, &button, nullptr);
}

void play()
{
    if (sequencer.getSeqState() != Sequencer::SEQ_STATE_STOP)
    {
        sequencer.stop();
    }
    else if (tb303Screen.buttons->isButtonPressed(interfaceButtonShift))
    {
        sequencer.playSong();
    }
    else
    {
        sequencer.playPattern();
    }
}

void pads(uint8_t pad, uint8_t state, int16_t)
{
    if (pad >= 48)
    {
        return;
    }
    const uint8_t note = mtPadBoard.getNoteFromPad(pad);
    if (state == buttonPress)
    {
        s_padsHeld |= 1ull << pad;
        padsBacklight.setFrontLayer(1, mtConfig.values.padsLightFront, pad);
        sequencer.handleNoteOn(Sequencer::GRID_OUTSIDE_PATTERN, note, -1, pad);
    }
    else if (state == buttonRelease && (s_padsHeld >> pad & 1))
    {
        s_padsHeld &= ~(1ull << pad);
        padsBacklight.setFrontLayer(0, 0, pad);
        sequencer.handleNoteOff(Sequencer::GRID_OUTSIDE_PATTERN, note, 0, pad);
    }
}

void jog(int16_t value) { tb303Screen.onJog(value); }
void arrow(uint8_t button) { tb303Screen.onArrow(button); }
void screenButton(uint8_t button) { tb303Screen.onScreenButton(button); }
void deleteButton() { tb303Screen.onDelete(); }
void instrumentButton(uint8_t state) { tb303Screen.onInstrument(state); }
void moreButton() { tb303Screen.onMore(); }

} // namespace

void Tb303Screen::initDisplayControls()
{
    strControlProperties back;
    back.text = nullptr;
    back.colors = nullptr;
    back.value = 255;
    back.style = controlStyleNoTransparency | controlStyleShow;
    back.x = 0;
    back.w = 800;
    back.y = 425;
    back.h = 54;
    background = display.createControl<cBgLabel>(&back);

    strControlProperties area;
    area.style = controlStyleShow;
    area.x = 0;
    area.y = 0;
    area.w = 800;
    area.h = 420;
    graphs = display.createControl<GraphView>(&area);
    grid = display.createControl<GridView>(&area);

    for (uint8_t i = 0; i < 8; i++)
    {
        strControlProperties prop;
        prop.colors = display.getTheme().activeLabelsColors;
        prop.text = (char*)"";
        prop.style =
          controlStyleShow | controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
        prop.x = (800 / 8) * i + (800 / 16);
        prop.y = 424;
        prop.w = 800 / 8 - 6;
        prop.h = 55;
        prop.value = 1; // two lines
        label[i] = display.createControl<cLabel>(&prop);
    }
}

void Tb303Screen::start(uint32_t)
{
    mtProject.values.lastUsedInstrument = SYNTH_INSTRUMENTS_START_IDX;
    moduleRefresh = 1;
    s_listing = false;
    s_messageTicks = 0;
    s_padsHeld = 0;
    setButtons();

    titleBar->show(true);
    display.setControlShow(graphs);
    display.setControlShow(grid);
    drawSweep();
    refresh();
    display.refreshControl(graphs);
    display.refreshControl(background);
    padsBacklight.clearGlobalPads(1, 1, 1);
}

void Tb303Screen::stop()
{
    moduleRefresh = 0;
    s_listing = false;
    sequencer.stopManualNotes();
    mtPadBoard.releaseInstrumentsTakenByPads();
    padsBacklight.clearGlobalPads(1, 1, 1);
}

void Tb303Screen::setButtons()
{
    const uint8_t modules[] = { interfaceButtonPerformance, interfaceButtonFile,
                                interfaceButtonConfig,      interfaceButtonMaster,
                                interfaceButtonSamplePlay,  interfaceButtonSampleEdit,
                                interfaceButtonSampleRec,   interfaceButtonSampleLoad,
                                interfaceButtonSong,        interfaceButtonPattern };
    for (uint8_t button : modules)
    {
        ip->setButtonObj(button, buttonPress, switchModule);
    }
    for (uint8_t button = interfaceButton0; button <= interfaceButton7; button++)
    {
        ip->setButtonObj(button, buttonPress, screenButton);
    }
    for (uint8_t button :
         { interfaceButtonLeft, interfaceButtonRight, interfaceButtonUp, interfaceButtonDown })
    {
        ip->setButtonObj(button, buttonPress, arrow);
    }
    ip->setButtonObj(interfaceButtonParams, buttonPress, moreButton);
    ip->setButtonObj(interfaceButtonDelete, buttonPress, deleteButton);
    ip->setButtonObj(interfaceButtonInstr, instrumentButton);
    ip->setButtonObj(interfaceButtonPlay, buttonPress, play);
    ip->setPotObj(interfacePot0, jog);
    ip->setPadsGlobal(pads);
}

void Tb303Screen::update()
{
    if (!moduleRefresh || timer < 60 || mtPopups.getStepPopupState() != stepPopupNone)
    {
        return;
    }
    timer = 0;
    if (s_messageTicks && --s_messageTicks == 0)
    {
        s_dirtyView = true;
    }
    if (!s_listing && tb303TakeScope(s_view.scope))
    {
        s_dirtyGraphs = true;
    }
    if (s_dirtyView)
    {
        drawSweep();
        refresh();
        s_dirtyGraphs = true;
    }
    if (s_dirtyGraphs && !s_listing)
    {
        display.refreshControl(graphs);
    }
    s_dirtyGraphs = false;
}

void Tb303Screen::refresh()
{
    s_dirtyView = false;
    for (int row = 0; row < kRows; row++)
    {
        for (int column = 0; column < kColumns; column++)
        {
            const int id = kGrid[row][column];
            snprintf(s_view.name[row][column], sizeof(s_view.name[0][0]), "%s", nameOf(id));
            valueOf(id, s_view.value[row][column], sizeof(s_view.value[0][0]));
        }
    }
    if (s_listing)
    {
        s_listTop = std::clamp(s_listTop, s_listAt - kListRows + 1, s_listAt);
        for (int i = 0; i < kListRows; i++)
        {
            snprintf(s_view.list[i], sizeof(s_view.list[0]), "%s", tb303PatchName(s_listTop + i));
        }
    }

    for (int i = 0; i < 8; i++)
    {
        const char* name = "";
        s_view.keyValue[i][0] = 0;
        bool active = true;
        if (s_listing)
        {
            name = i == 6 ? "Load" : (i == 7 ? "Back" : "");
        }
        else if (i == 7)
        {
            name = "More";
            snprintf(s_view.keyValue[i], sizeof(s_view.keyValue[0]), "%d/2", s_page + 1);
        }
        else if (kKeys[s_page][i] >= kLoadKey)
        {
            name = kKeys[s_page][i] == kLoadKey ? "Load" : "Save";
        }
        else
        {
            const int id = kKeys[s_page][i];
            name = nameOf(id);
            valueOf(id, s_view.keyValue[i], sizeof(s_view.keyValue[0]));
            active = id == selected();
        }
        snprintf(s_view.key[i], sizeof(s_view.key[0]), "%s", name);
        display.setControlText(label[i], s_view.key[i]);
        display.setControlText2(label[i], s_view.keyValue[i]);
        display.setControlColors(label[i],
                                 active ? display.getTheme().activeLabelsColors
                                        : display.getTheme().inactiveLabelsColors);
        display.refreshControl(label[i]);
    }

    snprintf(s_view.title,
             sizeof(s_view.title),
             "%s",
             s_messageTicks ? s_message : (s_listing ? "TB303 patches" : "TB303"));
    titleBar->setTitle(s_view.title);
    titleBar->setRightLabel(tb303Settings().patchName);
    if (s_listing)
    {
        display.setControlHide(graphs);
    }
    else
    {
        display.setControlShow(graphs);
    }
    display.refreshControl(graphs);
    display.refreshControl(grid);
}

void Tb303Screen::change(int steps)
{
    const int id = selected();
    if (id >= kLevel)
    {
        setMix(id, mixOf(id) + static_cast<float>(steps));
    }
    else
    {
        const ParamInfo& p = paramInfo(id);
        const float value = tb303Part().param(id);
        tb303SetParam(id,
                      p.whole() ? value + static_cast<float>(steps)
                                : fromKnob(id, toKnob(id, value) + static_cast<float>(steps) * 0.01f));
    }
    newFileManager.setProjectStructChanged();
    s_dirtyView = true;
}

void Tb303Screen::onJog(int value)
{
    if (value == 0)
    {
        return;
    }
    if (s_listing)
    {
        s_listAt = std::clamp(s_listAt + value, 0, s_listCount - 1);
        s_dirtyView = true;
        return;
    }
    change(value);
}

void Tb303Screen::onArrow(uint8_t button)
{
    s_dirtyView = true;
    if (s_listing)
    {
        if (button == interfaceButtonUp || button == interfaceButtonDown)
        {
            onJog(button == interfaceButtonDown ? 1 : -1);
        }
        return;
    }
    int row = s_row, column = s_column;
    switch (button)
    {
        case interfaceButtonLeft: column = column > 0 ? column - 1 : 0; break;
        case interfaceButtonRight: column = column < kColumns - 1 ? column + 1 : column; break;
        case interfaceButtonUp: row = row > 0 ? row - 1 : 0; break;
        case interfaceButtonDown: row = row < kRows - 1 ? row + 1 : row; break;
        default: break;
    }
    if (kGrid[row][column] == kNothing)
    {
        // The one empty place: over it when going up or down, not into it from the left.
        if (row == s_row)
        {
            return;
        }
        row += row > s_row ? 1 : -1;
    }
    s_row = static_cast<uint8_t>(row);
    s_column = static_cast<uint8_t>(column);
}

void Tb303Screen::onScreenButton(uint8_t button)
{
    const int key = button - interfaceButton0;
    s_dirtyView = true;
    if (s_listing)
    {
        if (key == 6)
        {
            say(tb303LoadPatch(s_listAt) ? "Loaded" : "Can't read this patch");
        }
        else if (key == 7)
        {
            s_listing = false;
        }
        return;
    }
    if (key == 7)
    {
        onMore();
        return;
    }
    const uint8_t id = kKeys[s_page][key];
    if (id == kLoadKey)
    {
        openList();
    }
    else if (id == kSaveKey)
    {
        char text[32];
        const bool saved = tb303SaveUserPatch();
        snprintf(text, sizeof(text), "Saved as %.20s", tb303Settings().patchName);
        say(saved ? text : "Can't save to the SD card");
    }
    else if (id == selected() && (id == kWave || id == kFilterType))
    {
        change(tb303Part().param(id) > 0.5f ? -1 : 1); // again: the other one
    }
    else
    {
        selectId(id);
    }
}

void Tb303Screen::onDelete()
{
    if (s_listing)
    {
        return;
    }
    const int id = selected();
    if (id >= kLevel)
    {
        setMix(id, id == kLevel ? kTb303GainInit : 0.0f);
    }
    else
    {
        tb303ResetParam(id);
    }
    newFileManager.setProjectStructChanged();
    s_dirtyView = true;
}

void Tb303Screen::onMore()
{
    if (!s_listing)
    {
        s_page ^= 1;
        s_dirtyView = true;
    }
}

// Hold Instrument to pick another one, as in the instrument editor.
void Tb303Screen::onInstrument(uint8_t state)
{
    if (state == buttonPress)
    {
        sequencer.stopManualNotes();
        display.setControlHide(graphs);
        display.setControlHide(grid);
        mtPopups.showStepPopup(stepPopupInstr, mtProject.values.lastUsedInstrument);
    }
    else if (state == buttonRelease && mtPopups.getStepPopupState() != stepPopupNone)
    {
        mtPopups.hideStepPopups();
        if (isSynthInstrument(mtProject.values.lastUsedInstrument))
        {
            start(0);
        }
        else
        {
            switchModule(interfaceButtonParams);
        }
    }
}

#endif
