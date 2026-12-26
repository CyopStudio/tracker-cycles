#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "synthModuleScreen.h"

#include "Platform.h"
#include "Profiler.h"
#include "SynthModuleDevice.h"
#include "core/interface.h"
#include "core/interfaceMenuPopup.h"
#include "core/interfacePopups.h"
#include "core/songTimer.h"
#include "mtStructs.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

SynthModuleScreen synthModuleScreen;

namespace
{
constexpr uint32_t kCellsMs = 60;
constexpr uint32_t kTitleMs = 500;
constexpr uint32_t kNoteLightMs = 150;

struct ColumnStyle
{
    const char* header;
    uint16_t x;
    uint16_t width;
};
constexpr ColumnStyle kColumnStyles[] = {
    { "Engine", 1, 97 },  { "Channel", 101, 97 }, { "Patch", 201, 297 },
    { "Voices", 501, 97 }, { "Level", 601, 97 },   { "Notes", 701, 97 },
};
constexpr int kTop = 31;
constexpr int kHeight = 391;
constexpr int kHeaderHeight = 32;
constexpr uint16_t kFrames[std::size(kColumnStyles)][4] = {
    { 1, kTop, 97, kHeight },   { 101, kTop, 97, kHeight }, { 201, kTop, 297, kHeight },
    { 501, kTop, 97, kHeight }, { 601, kTop, 97, kHeight }, { 701, kTop, 97, kHeight },
};

constexpr const char* kLabels[8] = { "Save", "Notes off", "Test note", "", "", "", "-", "+" };

void showMenu(uint8_t state)
{
    if (state == buttonPress)
    {
        mtMenuPopup.showModulePopup(&synthModuleScreen);
    }
    else if (state == buttonRelease)
    {
        mtMenuPopup.hideModulePopup(&synthModuleScreen);
    }
}
}

void SynthModuleScreen::initDisplayControls()
{
    static_assert(std::size(kColumnStyles) == kColumns);
    auto& theme = display.getTheme();
    const uint32_t shadow = theme.bottomScreenShadow > 0 ? controlStyleBottomShadow : 0;

    frameData.placesCount = kEditable;
    frameData.startPlace = 0;
    strControlProperties frame;
    for (int c = 0; c < kEditable; c++)
    {
        frameData.places[c] = kFrames[c];
    }
    frame.style = 0;
    frame.value = 0;
    frame.data = &frameData;
    frameControl = display.createControl<cFrame>(&frame);

    for (int i = 0; i < 8; i++)
    {
        strControlProperties prop;
        prop.value = 1;
        prop.colors = theme.activeButtonLabelsColors;
        prop.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
        prop.x = 100 * i + 50;
        prop.y = 424;
        prop.w = 100 - 6;
        prop.h = 55;
        prop.text = const_cast<char*>(kLabels[i]);
        label[i] = display.createControl<cLabel>(&prop);
    }
    strControlProperties background;
    background.text = nullptr;
    background.colors = nullptr;
    background.value = 255;
    background.style = controlStyleNoTransparency | controlStyleShow;
    background.x = 0;
    background.w = 800;
    background.y = 425;
    background.h = 54;
    bgLabel = display.createControl<cBgLabel>(&background);

    for (int c = 0; c < kColumns; c++)
    {
        const auto& style = kColumnStyles[c];
        strControlProperties header;
        header.value = 0;
        header.colors = theme.topBarLabelColors;
        header.style = controlStyleShow | controlStyleBackground | controlStyleCenterY |
                       controlStyleCenterX | controlStyleFont4;
        header.x = style.x + style.width / 2;
        header.w = style.width;
        header.y = kTop + 1;
        header.h = 26;
        header.text = const_cast<char*>(style.header);
        headers[c] = display.createControl<cLabel>(&header);

        for (int i = 0; i < SynthModule::kSlots; i++)
        {
            text[c][i][0] = '\0';
            lines[c][i] = text[c][i];
        }
        auto& data = listData[c];
        data.start = row;
        data.length = SynthModule::kSlots;
        data.linesCount = SynthModule::kSlots;
        data.selectTab = nullptr;
        data.selectionActive = 0;
        data.icon = {};
        data.lineWidthMax = style.width - 20;
        data.lineTextLenMax = kTextLength;
        data.data = lines[c];

        strControlProperties list;
        list.value = 0;
        list.x = style.x;
        list.w = style.width;
        list.y = kTop + kHeaderHeight - 2;
        list.h = kHeight - kHeaderHeight + 2;
        list.style = controlStyleBackground | controlStyleFont1 | shadow;
        list.data = &data;
        lists[c] = display.createControl<cList>(&list);
    }
}

void SynthModuleScreen::start(uint32_t)
{
    moduleRefresh = 1;
    synthModuleStart();

    songTimer.hide();
    titleBar->show();

    ip->clearButtonsRange(interfaceButton0, interfaceButton32);
    ip->setPotObj(interfacePot0, [](int16_t value) { synthModuleScreen.change(value); });
    ip->setButtonObj(interfaceButton0, buttonPress, [] { synthModuleScreen.save(); });
    ip->setButtonObj(interfaceButton1, buttonPress, [] { synthModuleScreen.allNotesOff(); });
    ip->setButtonObj(interfaceButton2,
                     [](uint8_t state)
                     {
                         if (state == buttonPress || state == buttonRelease)
                         {
                             synthModuleScreen.testNote(state == buttonPress);
                         }
                     });
    ip->setButtonObj(interfaceButton6, buttonPress, [] { synthModuleScreen.change(-1); });
    ip->setButtonObj(interfaceButton7, buttonPress, [] { synthModuleScreen.change(1); });
    ip->setButtonObj(interfaceButtonUp, buttonPress, [] { synthModuleScreen.moveRow(-1); });
    ip->setButtonObj(interfaceButtonDown, buttonPress, [] { synthModuleScreen.moveRow(1); });
    ip->setButtonObj(interfaceButtonLeft, buttonPress, [] { synthModuleScreen.moveColumn(-1); });
    ip->setButtonObj(interfaceButtonRight, buttonPress, [] { synthModuleScreen.moveColumn(1); });
#ifdef TRACKER_MINI
    ip->setButtonObj(interfaceButtonMiniMenu, showMenu);
#endif

    for (int i = 0; i < 8; i++)
    {
        display.setControlShow(label[i]);
        display.refreshControl(label[i]);
    }
    display.setControlValue(bgLabel, 0b11001110 /* lines on the left of these labels */);
    display.refreshControl(bgLabel);
    for (hControl header : headers)
    {
        display.setControlShow(header);
        display.refreshControl(header);
    }
    writeCells();
    showSelection();
    showTitle();
    display.synchronizeRefresh();
}

void SynthModuleScreen::stop()
{
    testNote(false);
    moduleRefresh = 0;
}

void SynthModuleScreen::update()
{
    const uint32_t now = platform->getTimer()->millis();
    Profiler::AudioProcessorUsage usage{};
    Profiler::getInstance()->getAudioProcessingUsagePercent(usage);
    cpu += (static_cast<float>(usage.last) - cpu) / 32.0f;
    if (now - cellsMs >= kCellsMs)
    {
        cellsMs = now;
        writeCells();
    }
    if (now - titleMs >= kTitleMs)
    {
        titleMs = now;
        showTitle();
    }
}

// Redraws the columns in which something has changed.
void SynthModuleScreen::writeCells()
{
    const SynthModule& module = synthModule();
    const uint32_t now = platform->getTimer()->millis();
    std::array<bool, kColumns> changed{};
    auto write = [&](int c, int slot, const char* value)
    {
        if (strncmp(text[c][slot], value, kTextLength - 1) != 0)
        {
            snprintf(text[c][slot], kTextLength, "%s", value);
            changed[c] = true;
        }
    };
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        char value[kTextLength];
        write(kEngine, s, SynthModule::name(s));
        snprintf(value, sizeof(value), "%d", module.channel(s));
        write(kChannel, s, value);
        snprintf(value, sizeof(value), "%d", module.voices(s));
        write(kVoices, s, module.voices(s) > 0 ? value : "off");
        snprintf(value, sizeof(value), "%d", module.level(s));
        write(kLevel, s, value);

        switch (module.state(s))
        {
            case SynthModule::SlotState::kLoading: write(kPatch, s, "loading..."); break;
            case SynthModule::SlotState::kMissing: write(kPatch, s, "not on the SD card"); break;
            case SynthModule::SlotState::kReady:
            {
                const int patch = module.patchIndex(s);
                snprintf(value, sizeof(value), "%d %s", patch, module.patchName(s, patch).c_str());
                write(kPatch, s, patch >= 0 ? value : "no patches");
                break;
            }
        }

        const uint32_t notes = module.noteCount(s);
        if (notes != notesSeen[s])
        {
            notesSeen[s] = notes;
            noteMs[s] = now;
        }
        write(kNotes, s, notes > 0 && now - noteMs[s] < kNoteLightMs ? "***" : "");
    }
    for (int c = 0; c < kColumns; c++)
    {
        if (changed[c])
        {
            showColumn(c);
        }
    }
}

void SynthModuleScreen::showColumn(int c)
{
    listData[c].start = row;
    display.setControlData(lists[c], &listData[c]);
    display.setControlShow(lists[c]);
    display.refreshControl(lists[c]);
}

void SynthModuleScreen::showSelection()
{
    auto& theme = display.getTheme();
    for (int c = 0; c < kColumns; c++)
    {
        display.setControlColors(
          lists[c],
          c == column ? theme.sampleLoaderActiveListColors : theme.sampleLoaderInactiveListColors);
        showColumn(c);
    }
    display.setControlValue(frameControl, column);
    display.setControlShow(frameControl);
    display.refreshControl(frameControl);
}

void SynthModuleScreen::showTitle()
{
    int voices = 0;
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        voices += synthModule().voices(s);
    }
    char value[sizeof(title)];
    snprintf(value,
             sizeof(value),
             "Synth module%s  %d voices  CPU %d%%  late %u",
             unsaved ? "*" : "",
             voices,
             static_cast<int>(cpu),
             static_cast<unsigned>(synthModule().overloads()));
    if (strcmp(title, value) != 0)
    {
        strcpy(title, value);
        titleBar->setTitle(title);
    }
}

void SynthModuleScreen::moveRow(int by)
{
    testNote(false);
    row = std::clamp(row + by, 0, SynthModule::kSlots - 1);
    showSelection();
}

void SynthModuleScreen::moveColumn(int by)
{
    column = std::clamp(column + by, 0, kEditable - 1);
    showSelection();
}

void SynthModuleScreen::change(int by)
{
    if (by == 0)
    {
        return;
    }
    SynthModule& module = synthModule();
    switch (column)
    {
        case kEngine: moveRow(by); return;
        case kChannel: module.setChannel(row, module.channel(row) + by); break;
        case kPatch:
            if (module.state(row) == SynthModule::SlotState::kReady)
            {
                module.selectPatch(row, module.patchIndex(row) + by);
            }
            break;
        case kVoices: module.setVoices(row, module.voices(row) + std::clamp(by, -1, 1)); break;
        case kLevel: module.setLevel(row, module.level(row) + by); break;
        default: return;
    }
    unsaved = true;
    writeCells();
}

void SynthModuleScreen::save()
{
    if (synthModuleSaveSettings())
    {
        unsaved = false;
        mtPopups.show(0, "Settings saved", static_cast<uint8_t>(1));
    }
    else
    {
        mtPopups.show(0, "Could not save", "Check the SD card", static_cast<uint8_t>(3));
    }
    showTitle();
}

void SynthModuleScreen::allNotesOff()
{
    testing = -1;
    synthModule().allNotesOff();
}

void SynthModuleScreen::testNote(bool on)
{
    if (testing >= 0)
    {
        synthModule().testNote(testing, false);
        testing = -1;
    }
    if (on)
    {
        testing = row;
        synthModule().testNote(testing, true);
    }
}
#endif
