#include "configEditor/configMenu.h"
#include "configEditor/configEditor.h"

#include "configEditor/configMenuActions.h"
#include "ThemeManager.h"

#include "infoViewer/infoViewerDefs.h"

#include "polyassert.h"

#include <array>
#include <new>

#include "cr_section_macros.h"
#include "../../tidal/tidal_midi.h"
#ifndef PLATFORM_IMX
#include "../../tidal/tidal_box.h"
#include "core/interface.h"
#endif

#ifdef TRACKER_MINI
#include "core/interface.h"
#include "core/interfaceMenuPopup.h"
#endif

// clang-format off

// baza baz
cMenuGroup menuBase(menuBase, 0);
//=====================================================================================================================================
//=====================================================================================================================================
//=====================================================================================================================================
//=====================================================================================================================================
//=====================================================================================================================================

// grupy glowne

cMenuGroup menuProject(menuBase, "Project Settings");
cMenuGroup menuGeneral(menuBase, "General");
#ifndef PLATFORM_IMX
cMenuGroup menuPerform(menuBase, "Perform");
#endif
cMenuGroup menuMidi(menuBase, "MIDI");
cMenuGroup menuDevices(menuBase, "MIDI devices");

cMenuGroup menuUsb(menuBase, "USB");

#ifndef PLATFORM_IMX
cMenuGroup menuBox(menuBase, "TrackerHead");
#endif

cMenuGroup menuFirmware(menuBase, "Firmware");

#ifdef TRACKER_MINI
cMenuGroup menuFunctionButtons(menuBase, "Fn buttons binding");
#endif

cMenuGroup menuCredits(menuBase, "Info");

// elementy/////////

// project settings
const strItemTypeListTextWithAction setupPadsScale{ &mtProject.values.padBoardScale, 39, scaleNames, setPadBoardValues };
const strItemTypeListTextWithAction setupPadsRootNote{ &mtProject.values.padBoardRootNote,  37,  &allNotes[12], setPadBoardValues };
const strItemTypeListTextWithAction setupPadsLayout{ &mtProject.values.padBoardNoteOffset, 12, padsLayoutTexts, setPadBoardValues };
const strItemTypeListTextWithAction setupAntialiasing{ &mtProject.values.antialiasingEnable, 2, onOffStateTexts, setAntialiasingEnable };
const strItemTypeListTextWithAction setupLimiterMode{ &mtProject.values.limiterMode, 2, limiterModeTexts, setLimiterMode };
const strItemTypeListTextWithAction setupSendsMode{ &mtProject.values.sendsMode, 2, sendsModeTexts, setSendsMode };
const strItemTypeListTextWithAction setupHeadroomMode{ &mtProject.values.isHeadroomEnabled, 2, onOffStateTexts, setHeadroomMode };
const strItemTypeListTextWithAction setupSnapToZeroMode{ &mtProject.values.isSnapToZeroEnabled, 2, onOffStateTexts, setSnapToZeroMode };

cMenuItem melPadsScale(menuProject, "Notes scale", scaleDesc,  menuTypeItemListTextWithAction, &setupPadsScale);
cMenuItem melPadsRootNote(menuProject,  "Root note", rootNoteDesc, menuTypeItemListTextWithAction,  &setupPadsRootNote);
cMenuItem melPadsLayout(menuProject, "Notes layout", padLayDesc, menuTypeItemListTextWithAction, &setupPadsLayout);
cMenuItem melAntialiasingEnable(menuProject, "Anti-aliasing", antialDesc, menuTypeItemListTextWithAction, &setupAntialiasing);
cMenuItem melLimiterMode(menuProject, "Limiter mode", limiterDesc, menuTypeItemListTextWithAction, &setupLimiterMode);
cMenuItem melSendsMode(menuProject, "Sends mode", sendsDesc,  menuTypeItemListTextWithAction, &setupSendsMode);
cMenuItem melHeadroomMode(menuProject, "Extra headroom", headroomDesc,  menuTypeItemListTextWithAction, &setupHeadroomMode);
cMenuItem melSnapToZeroMode(menuProject, "Snap to zero", snapToZeroDesc,  menuTypeItemListTextWithAction, &setupSnapToZeroMode);

// general
const strItemTypeListTextWithAction setupDispBrightness{ &mtConfig.general.dispBrightness, 3, brightness, setDisplayBrightness };
strItemTypeListTextWithAction setupDispTheme{ &mtConfig.general.theme, DisplayThemes::kCount, themeChoices, setDisplayTheme };
strItemTypeListTextWithAction setupDispFont{ &mtConfig.general.font, 1,  ptrFont, setDisplayFont };

void refreshThemeAndFontMenuOptions()
{
    setupDispTheme.count = ThemeManager::getThemeCount();
    setupDispTheme.ptrText = ThemeManager::getThemeNames();
    setupDispFont.count = ThemeManager::getFontCount();
    setupDispFont.ptrText = ThemeManager::getFontNames();

    if (mtConfig.general.theme >= setupDispTheme.count)
    {
        mtConfig.general.theme = 0;
    }
    if (mtConfig.general.font >= setupDispFont.count)
    {
        mtConfig.general.font = 0;
    }
}

const strItemTypeListTextWithAction setupPadsBrightness{ &mtConfig.general.padsBrightness, 3, brightness, setPadsBrightness };
const strItemTypeListText setupConfirmFileDelete{ &mtConfig.general.confirmFileDelete, std::size(fileManagerConfirmTexts), fileManagerConfirmTexts };

cMenuItem melDispBright(menuGeneral,
                        "Display brightness",
                        displBrightDesc,
                        menuTypeItemListTextWithAction,
                        &setupDispBrightness);
cMenuItem melDispTheme(menuGeneral,
                       "Display theme",
                       displThemeDesc,
                       menuTypeItemListTextWithAction,
                       &setupDispTheme);
cMenuItem melDispFont(menuGeneral,
                      "Display font",
                      displFontDesc,
                      menuTypeItemListTextWithAction,
                      &setupDispFont);

#ifndef TRACKER_MINI
cMenuItem melPadsBright(menuGeneral,
                        "Pads brightness",
                        padsBrightDesc,
                        menuTypeItemListTextWithAction,
                        &setupPadsBrightness);
#endif
cMenuItem melConfirmFileDelete(menuGeneral,
                               "File Manager",
                               confirmFileDeleteDesc,
                               menuTypeItemListText,
                               &setupConfirmFileDelete);

//==================================================================================================================================================================
// MIDI
const strItemTypeListText clockInSetup{ &mtConfig.midi.clkIn, 3, clockIn };
const strItemTypeListText clockOutSetup{ &mtConfig.midi.clkOut, 4, midiOut };
const strItemTypeListText transportInSetup{ &mtConfig.midi.transportIn, 3, clockIn };
const strItemTypeListText transportOutSetup{ &mtConfig.midi.transportOut, 4, midiOut };
const strItemTypeListText notesOutModeSetup{ &mtConfig.midi.notesOutMode, 4, midiOut };
const strItemTypeListText ccInModeSetup{ &mtConfig.midi.ccInMode, 4, midiIn };
const strItemTypeListText ccInChannelSetup{ &mtConfig.midi.ccInChannel, 17, notesChannel };
const strItemTypeListText middleCSetup{ &mtConfig.midi.middleC, 4, middleC };
const strItemTypeListTextWithAction slaveClockCompSetup{ &mtConfig.midi.slaveClockComp, std::size(slaveClockComp),  slaveClockComp, setSlaveClockCompValue };

cMenuItem melClockIn(menuMidi, "Clock in", nullptr, menuTypeItemListText, &clockInSetup);
cMenuItem melClockOut(menuMidi, "Clock out", nullptr, menuTypeItemListText, &clockOutSetup);
cMenuItem melTransportIn(menuMidi,
                         "Transport in",
                         nullptr,
                         menuTypeItemListText,
                         &transportInSetup);
cMenuItem melTransportOut(menuMidi,
                          "Transport out",
                          nullptr,
                          menuTypeItemListText,
                          &transportOutSetup);
cMenuItem melNotsOutMode(menuMidi, "MIDI out", nullptr, menuTypeItemListText, &notesOutModeSetup);
cMenuItem melCCInMode(menuMidi, "CC in", supportedCcInDesc, menuTypeItemListText, &ccInModeSetup);
cMenuItem melCCInChannel(menuMidi,
                         "CC in channel",
                         supportedCcInDesc,
                         menuTypeItemListText,
                         &ccInChannelSetup);
cMenuItem melMiddleC(menuMidi, "Middle C", nullptr, menuTypeItemListText, &middleCSetup);
cMenuItem melSlaveClockComp(menuMidi,
                            "Clock sync correction",
                            slaveClockCompDesc,
                            menuTypeItemListTextWithAction,
                            &slaveClockCompSetup);

//==================================================================================================================================================================
// Firmware
const strItemTypeActionButton updateFirmwareSetup{ firmwareUpgradeActivate, nullptr };
const strItemTypeLabel currentVersionSetup{ interfaceGlobals.currentFirmwareVersion };
const strItemTypeLabelPtr currentBuildSetup{ &interfaceGlobals.currentFirmwareBuild };
const strItemTypeActionButton resetConfigSetup{ resetConfigShowPopup, nullptr };

cMenuItem melUpdateFirmware(menuFirmware,
                            "Firmware update",
                            firmUpdDesc,
                            menuTypeItemActionButton,
                            &updateFirmwareSetup);
cMenuItem melCurrentVersion(menuFirmware,
                            "Current version",
                            nullptr,
                            menuTypeItemLabel,
                            &currentVersionSetup);
cMenuItem melCurrentBuild(menuFirmware,
                            "Build",
                            nullptr,
                            menuTypeItemLabelPtr,
                            &currentBuildSetup);
cMenuItem melResetConfig(menuFirmware,
                         "Reset config",
                         nullptr,
                         menuTypeItemActionButton,
                         &resetConfigSetup);

//==================================================================================================================================================================
// USB

const strItemTypeActionButton usbStorageSetup{ usbStorageEnter, nullptr };
const strItemTypeListTextWithAction usbAudioSetup{ &mtConfig.common.usbAudioMode,
                                              sizeof(kUsbAudioList)/sizeof(kUsbAudioList[0]), kUsbAudioList, usbAudioChange };
#ifdef PLATFORM_IMX
const strItemTypeListTextWithAction usbSpeedSetup{ &mtConfig.common.usbSpeedMode,
                                              sizeof(kUsbSpeedList)/sizeof(kUsbSpeedList[0]), kUsbSpeedList, usbSpeedChange };
#endif

cMenuItem melUsbStorage(menuUsb,
                          "Storage",
						  nullptr,
						  menuTypeItemActionButton,
                          &usbStorageSetup);

cMenuItem melUsbAudio(menuUsb,
                          "Audio",
						  usbAudioDesc,
						  menuTypeItemListTextWithAction,
                          &usbAudioSetup);
#ifdef PLATFORM_IMX
cMenuItem melUsbSpeed(menuUsb,
                          "Speed",
						  usbSpeedDesc,
						  menuTypeItemListTextWithAction,
                          &usbSpeedSetup);
#endif
//==================================================================================================================================================================
// File transfer
// const strItemTypeActionButton startfileTransferSetup 		{ startFileTransferMode, nullptr};
// cMenuItem melStartFileTransfer	(menuFileTransfer, "Start file transfer",	nullptr,
// menuTypeItemActionButton, &startfileTransferSetup);

//==================================================================================================================================================================
// Credits & Info

cMenuItem melOpenCredits(menuCredits,
                         "About",
                         nullptr,
                         menuItemTypeEmpty,
                         nullptr);


//==================================================================================================================================================================
// Function keys binding
#ifdef TRACKER_MINI

const strItemTypeListTextWithAction setupFunctionKeys1{ &mtConfig.interface.functionKeysBinding[0],
	                                          kMenuModulesCount,  kModuleNamesList, setFunctionKey1 };
const strItemTypeListTextWithAction setupFunctionKeys2{ &mtConfig.interface.functionKeysBinding[1],
                                              kMenuModulesCount,  kModuleNamesList, setFunctionKey2 };
const strItemTypeListTextWithAction setupFunctionKeys3{ &mtConfig.interface.functionKeysBinding[2],
                                              kMenuModulesCount, kModuleNamesList, setFunctionKey3 };
const strItemTypeListTextWithAction setupFunctionKeys4{ &mtConfig.interface.functionKeysBinding[3],
	                                          kMenuModulesCount,  kModuleNamesList, setFunctionKey4 };
const strItemTypeListTextWithAction setupFunctionKeys5{ &mtConfig.interface.functionKeysBinding[4],
	                                          kMenuModulesCount, kModuleNamesList, setFunctionKey5 };
const strItemTypeListTextWithAction setupFunctionKeys6{ &mtConfig.interface.functionKeysBinding[5],
                                              kMenuModulesCount, kModuleNamesList, setFunctionKey6 };
const strItemTypeListTextWithAction setupFunctionKeys7{ &mtConfig.interface.functionKeysBinding[6],
                                              kMenuModulesCount, kModuleNamesList, setFunctionKey7 };
const strItemTypeListTextWithAction setupFunctionKeys8{ &mtConfig.interface.functionKeysBinding[7],
                                              kMenuModulesCount, kModuleNamesList, setFunctionKey8 };

cMenuItem melFunctionButtons1(menuFunctionButtons,
                              "Fn1",
                              setupFunctionKeysDesc,
							  menuTypeItemListTextWithAction,
                              &setupFunctionKeys1);
cMenuItem melFunctionButtons2(menuFunctionButtons,
                              "Fn2",
                              setupFunctionKeysDesc,
							  menuTypeItemListTextWithAction,
                              &setupFunctionKeys2);
cMenuItem melFunctionButtons3(menuFunctionButtons,
                              "Fn3",
                              setupFunctionKeysDesc,
							  menuTypeItemListTextWithAction,
                              &setupFunctionKeys3);
cMenuItem melFunctionButtons4(menuFunctionButtons,
                              "Fn4",
                              setupFunctionKeysDesc,
							  menuTypeItemListTextWithAction,
                              &setupFunctionKeys4);
cMenuItem melFunctionButtons5(menuFunctionButtons,
                              "Fn1+Shift",
                              setupFunctionKeysDesc,
							  menuTypeItemListTextWithAction,
                              &setupFunctionKeys5);
cMenuItem melFunctionButtons6(menuFunctionButtons,
                              "Fn2+Shift",
                              setupFunctionKeysDesc,
							  menuTypeItemListTextWithAction,
                              &setupFunctionKeys6);
cMenuItem melFunctionButtons7(menuFunctionButtons,
                              "Fn3+Shift",
                              setupFunctionKeysDesc,
							  menuTypeItemListTextWithAction,
                              &setupFunctionKeys7);
cMenuItem melFunctionButtons8(menuFunctionButtons,
                              "Fn4+Shift",
                              setupFunctionKeysDesc,
							  menuTypeItemListTextWithAction,
                              &setupFunctionKeys8);

#endif

//==================================================================================================================================================================
// Tracker Cycles: perform mode (tidal/editor/perform.h: kPerfKeys)
#ifndef PLATFORM_IMX
const strItemTypeListText setupPerf8{ &mtConfig.general.perfKeys[8], 4, perfHoldTexts };
const strItemTypeListText setupPerf0{ &mtConfig.general.perfKeys[0], 8, launchBarsTexts };
const strItemTypeListText setupPerf1{ &mtConfig.general.perfKeys[1], 8, launchBarsTexts };
const strItemTypeListText setupPerf2{ &mtConfig.general.perfKeys[2], 8, launchBarsTexts };
const strItemTypeListText setupPerf3{ &mtConfig.general.perfKeys[3], 8, launchBarsTexts };
const strItemTypeListText setupPerf9{ &mtConfig.general.perfKeys[9], 2, launchPageTexts };
const strItemTypeListText setupPerf4{ &mtConfig.general.perfKeys[4], 10, timeHoldTexts };
const strItemTypeListText setupPerf5{ &mtConfig.general.perfKeys[5], 10, timeHoldTexts };
const strItemTypeListText setupPerf6{ &mtConfig.general.perfKeys[6], 10, timeHoldTexts };
const strItemTypeListText setupPerf7{ &mtConfig.general.perfKeys[7], 10, timeHoldTexts };
cMenuItem melPerf8(menuPerform, "Moves: hold after", perfHoldDesc, menuTypeItemListText, &setupPerf8);
cMenuItem melPerf0(menuPerform, "Launch: Note", launchDesc, menuTypeItemListText, &setupPerf0);
cMenuItem melPerf1(menuPerform, "Launch: Instrument", launchDesc, menuTypeItemListText, &setupPerf1);
cMenuItem melPerf2(menuPerform, "Launch: FX1", launchDesc, menuTypeItemListText, &setupPerf2);
cMenuItem melPerf3(menuPerform, "Launch: FX2", launchDesc, menuTypeItemListText, &setupPerf3);
cMenuItem melPerf9(menuPerform, "Launch: whole page", launchPageDesc, menuTypeItemListText, &setupPerf9);
cMenuItem melPerf4(menuPerform, "Time: Note", timeDesc, menuTypeItemListText, &setupPerf4);
cMenuItem melPerf5(menuPerform, "Time: Instrument", timeDesc, menuTypeItemListText, &setupPerf5);
cMenuItem melPerf6(menuPerform, "Time: FX1", timeDesc, menuTypeItemListText, &setupPerf6);
cMenuItem melPerf7(menuPerform, "Time: FX2", timeDesc, menuTypeItemListText, &setupPerf7);
#endif

// Tracker Cycles: the TrackerHead box on the USB cable (docs/tidal_box.md). It
// says how it is twice a second while this is open.
#ifndef PLATFORM_IMX
static const char kBoxNone[] = "not connected";
static const char* boxVersion = kBoxNone;
static const char* boxKeyboard = "-";
static const char* boxControllers = "-";
static const char* boxNetwork = "-";
static uint8_t boxWifi, boxPair, boxAdd, boxOff; // the lists' values

static void boxShow()
{
    const tc::BoxStatus& s = tidalBox.status();
    const bool here = tidalBox.here();
    boxVersion = here ? s.version : kBoxNone;
    boxKeyboard = here ? s.keyboard : "-";
    boxControllers = here ? s.controllers : "-";
    boxNetwork = here ? s.network : "-";
    boxWifi = here ? (s.flags & tc::kBoxFlagWifi ? 2 : 1) : 0;
}

static void boxApply()
{
    if (boxPair) tidalBox.command(tc::kBoxPair, 1);
    else if (boxAdd) tidalBox.command(tc::kBoxControllers, boxAdd == 1);
    else if (boxOff) tidalBox.command(tc::kBoxPowerOff, 1);
    else if (boxWifi) tidalBox.command(tc::kBoxWifi, boxWifi - 1);
    boxPair = boxAdd = boxOff = 0;
    if (!boxWifi || !tidalBox.here()) boxShow(); // nothing was sent
}

const strItemTypeLabelPtr setupBoxVersion{ &boxVersion };
const strItemTypeLabelPtr setupBoxKeyboard{ &boxKeyboard };
const strItemTypeLabelPtr setupBoxControllers{ &boxControllers };
const strItemTypeLabelPtr setupBoxNetwork{ &boxNetwork };
const strItemTypeListTextWithAction setupBoxPair{ &boxPair, 2, boxPairTexts, boxApply };
const strItemTypeListTextWithAction setupBoxAdd{ &boxAdd, 3, boxAddTexts, boxApply };
const strItemTypeListTextWithAction setupBoxWifi{ &boxWifi, 3, boxWifiTexts, boxApply };
const strItemTypeListTextWithAction setupBoxOff{ &boxOff, 2, boxOffTexts, boxApply };
cMenuItem melBoxVersion(menuBox, "Box", nullptr, menuTypeItemLabelPtr, &setupBoxVersion);
cMenuItem melBoxKeyboard(menuBox, "Keyboard", nullptr, menuTypeItemLabelPtr, &setupBoxKeyboard);
cMenuItem melBoxPair(menuBox, "Pair a keyboard", boxPairDesc, menuTypeItemListTextWithAction, &setupBoxPair);
cMenuItem melBoxControllers(menuBox, "MIDI controller", nullptr, menuTypeItemLabelPtr, &setupBoxControllers);
cMenuItem melBoxAdd(menuBox, "Pair a controller", boxAddDesc, menuTypeItemListTextWithAction, &setupBoxAdd);
cMenuItem melBoxWifi(menuBox, "Wi-Fi", boxWifiDesc, menuTypeItemListTextWithAction, &setupBoxWifi);
cMenuItem melBoxNetwork(menuBox, "Network", nullptr, menuTypeItemLabelPtr, &setupBoxNetwork);
cMenuItem melBoxOff(menuBox, "Switch off", boxOffDesc, menuTypeItemListTextWithAction, &setupBoxOff);
#endif

const strItemTypeListValues setupNewTempo{ &mtConfig.general.newTempo, 60, 200, 1, 0 };
cMenuItem melNewTempo(menuGeneral, "New project tempo", newTempoDesc, menuTypeItemListValues, &setupNewTempo);

// Tracker Cycles: the MIDI channels and the device (/Tidal/Midi/*.txt and the
// project's own) on each, looked up again each time Config opens
constexpr int kMaxDevices = 16; // tc::kMaxIdents
struct ChannelItem
{
    strItemTypeListTextWithAction setup;
    cMenuItem item;
};
// raw storage: SDRAM isn't up when static constructors run
__NOINIT(EXTERNAL_RAM) static uint8_t channelItems[16][sizeof(ChannelItem)] __attribute__((aligned(8)));
static const char* deviceNames[1 + kMaxDevices] = { "-" };
static uint8_t channelDevice[16]; // the menu's values: 0 = none, else device + 1

static void channelDevicesRefresh()
{
    for (int c = 0; c < 16; c++) channelDevice[c] = (uint8_t)(tidalDeviceOnChannel(c) + 1);
}

static void channelDeviceApply()
{
    for (int c = 0; c < 16; c++)
    {
        if (channelDevice[c] == tidalDeviceOnChannel(c) + 1) continue;
        tidalDeviceSetChannel(c, channelDevice[c] - 1);
        break; // one row changed; the others follow
    }
    channelDevicesRefresh();
}

static void listChannels()
{
    uint8_t n = 1;
    for (const char* name; n <= kMaxDevices && (name = tidalDeviceName(n - 1)); n++) deviceNames[n] = name;
    channelDevicesRefresh();
    const bool first = !menuDevices.getCount();
    for (int c = 0; c < 16; c++)
    {
        ChannelItem* d = (ChannelItem*)channelItems[c];
        new (&d->setup) strItemTypeListTextWithAction{ &channelDevice[c], n, deviceNames, channelDeviceApply };
        if (first) new (&d->item) cMenuItem(menuDevices, notesChannel[c + 1], midiDeviceDesc, menuTypeItemListTextWithAction, &d->setup);
    }
}

// clang-format on

//=====================================================================================================================================
//=====================================================================================================================================
//=====================================================================================================================================
//=====================================================================================================================================
//=====================================================================================================================================

hMenuItem activeSubmenu;

#ifndef PLATFORM_IMX
void cConfigEditor::updateBoxMenu()
{
    tidalBox.open(activeSubmenu == &menuBox);
    // not while a list is open: its value would change under it
    if (itemEditorShown || updatePopupShown || resetConfigPopupShown) return;
    if (!tidalBox.update(mtInterface.getPlatform()->getTimer()->millis())) return;
    boxShow();
    if (activeSubmenu == &menuBox) refreshConfigMenu();
}
#endif

void cConfigEditor::createConfigMenu()
{
    listChannels();
    activeSubmenu = menuBase.getSelChild();

    createMenuBaseList();
    refreshConfigMenu();
}

void cConfigEditor::hideConfigMenu()
{
    inlineInfoShown = 0;

    display.setControlHide(configLabel);

    display.setControlHide(configListControl);
    display.setControlHide(configBasemenuListControl);
    display.setControlHide(configSubmenuListControl);
    display.setControlHide(creditsTextBox);
    display.setControlHide(frameControl);
    display.setControlHide(blankSpaceCover[0]);
    display.setControlHide(blankSpaceCover[1]);

    display.refreshControl(frameControl);
}

void cConfigEditor::createMenuBaseList()
{
    basemenuList.linesCount = 14;
    basemenuList.start = menuBase.getSelectedItem();
    basemenuList.length = menuBase.getCount();
    basemenuList.data = menuBase.getNames();

    display.setControlData(configBasemenuListControl, &basemenuList);
    display.refreshControl(configBasemenuListControl);
    display.setControlShow(configBasemenuListControl);
}

void cConfigEditor::reloadSubmenu()
{
    cMenuGroup* submenu = (cMenuGroup*)activeSubmenu;

    submenuList.linesCount = 14;
    submenuList.start = submenu->getSelectedItem();
    submenuList.length = submenu->getCount();
    submenuList.params = submenu->getNames();
    submenuList.values = submenu->getValues();
    submenuList.valueEditActive = 0;

    if (submenu->parentMenu != &menuBase)
        changeLabelText(6, "Back");
    else
        changeLabelText(6, "");

    display.setControlData(configSubmenuListControl, &submenuList);
    display.refreshControl(configSubmenuListControl);
    display.setControlShow(configSubmenuListControl);
}

void cConfigEditor::loadConfigTextList(strItemTypeListText* itemSetup)
{
    changeLabelText(7, "Apply");
    changeLabelText(6, "Cancel");

    uint8_t start = (*itemSetup->value < itemSetup->count) ? *itemSetup->value : 0;
    showConfigList4(2, start, itemSetup->count, (char**)itemSetup->ptrText);
}

void cConfigEditor::loadConfigValuesList(strItemTypeListValues* itemSetup)
{
    changeLabelText(7, "Apply");
    changeLabelText(6, "Cancel");

    showConfigList4Val(
      itemSetup->value, itemSetup->min, itemSetup->max, itemSetup->interval, itemSetup->dev);
}

// wyjdz do menu wyzszego poziomu
bool cConfigEditor::menuGoOut()
{
    // tylko jesli nadrzede menu jest inne niz bazowe
    if (((cMenuGroup*)activeSubmenu)->parentMenu != &menuBase)
    {
        activeSubmenu = ((cMenuGroup*)activeSubmenu)->parentMenu;

        refreshConfigMenu();

        return true;
    }

    return false;
}

// wejdz do nizszego podmenu
void cConfigEditor::menuGoIn()
{
    // wykonaj akcje na zaznaczonej pozycji wybranej listy
    if (((cMenuGroup*)activeSubmenu)->type == menuTypeGroup)
    {
        // jesli to kolejna grupa to ustaw ja jako aktywna i odswiez
        if (((cMenuGroup*)activeSubmenu)->getSelChild()->type == menuTypeGroup)
        {
            activeSubmenu = ((cMenuGroup*)activeSubmenu)->getSelChild();

            refreshConfigMenu();
        }
        // jesli to element ostateczny przejdz do jego edycji/akcji
        else if (((cMenuGroup*)activeSubmenu)->getSelChild()->type == menuTypeItem)
        {
            ((cMenuGroup*)activeSubmenu)->executeItem();
        }
    }
}

// source = 0 - encoder, = 1 - klawisze pod ekranem
void cConfigEditor::changeMenuListPosition(uint8_t list, int16_t value, uint8_t)
{
    // sprawdzanie czy taka lista wogole dostepna
    if (list == 1 && menuBase.getSelChild()->type != menuTypeGroup)
        return;

    // wykownywanie akcji na zjechanie/ukrycie itemu listy ActionButton
    uint8_t itemPositionChanged = 0;
    void (*action_funct)(void) = nullptr;
    cMenuItem* selectedMenuItem = nullptr;

    if (itemEditorShown && list == 0)
    {
        itemEditorClose();
    }

    if (list == 0)
    {
        uint8_t start_position = menuBase.selectedItem;

        if (menuBase.selectedItem + value < 0)
            menuBase.selectedItem = 0;
        else if (menuBase.selectedItem + value > menuBase.getCount() - 1)
            menuBase.selectedItem = menuBase.getCount() - 1;
        else
            menuBase.selectedItem += value;

        if (start_position != menuBase.selectedItem)
            itemPositionChanged++;

        activeSubmenu = menuBase.getSelChild();

        display.setControlValue(configBasemenuListControl, menuBase.selectedItem);
        display.refreshControl(configBasemenuListControl);
    }
    else if (list == 1)
    {
        cMenuGroup* submenu = (cMenuGroup*)activeSubmenu;

        uint8_t start_position = submenu->selectedItem;

        uint8_t* item_selected = &submenu->selectedItem;
        uint8_t item_max = submenu->getCount() - 1;

        if (*item_selected + value < 0)
            *item_selected = 0;
        else if (*item_selected + value > item_max)
            *item_selected = item_max;
        else
            *item_selected += value;

        display.setControlValue(configSubmenuListControl, submenu->selectedItem);
        display.refreshControl(configSubmenuListControl);

        if (start_position != submenu->selectedItem)
            itemPositionChanged++;
    }

    if (itemPositionChanged)
    {
        // odswiezenie menu
        if (selectedMenuItem != nullptr)
            selectedMenuItem->resetValueEditState();

        refreshConfigMenu();

        // sprawdzanie czy zmieniono element menu z wczesniejszego typu actionbutton
        if (action_funct != nullptr)
        {
            action_funct();
        }
    }
}

void cConfigEditor::chanegeItemValue(void* selectedMenuItem, int16_t value)
{
    if (selectedMenuItem == nullptr)
        return;
    if (((cMenuItem*)selectedMenuItem)->getItemType() != menuItemTypeValueU8)
        return; // narazie tylko dla U8

    strItemTypeValue8* itemSetup =
      (strItemTypeValue8*)((cMenuItem*)selectedMenuItem)->getItemSetup();

    if (*itemSetup->value + value < itemSetup->min)
        *itemSetup->value = itemSetup->min;
    else if (*itemSetup->value + value > itemSetup->max)
        *itemSetup->value = itemSetup->max;
    else
        *itemSetup->value += value;
}

void cConfigEditor::refreshConfigMenu()
{
    reloadConfigLabels();

    assert(menuBase.getSelectedItem() < menuBase.getCount());
    changeLabelText(0, menuBase.getNames()[menuBase.getSelectedItem()]);

    if (menuBase.getSelChild()->type == menuTypeGroup && activeSubmenu != &menuCredits)
    {
        assert(menuBase.getSelChild()->getSelectedItem() < menuBase.getSelChild()->getCount());
        changeLabelText(
          3, menuBase.getSelChild()->getNames()[menuBase.getSelChild()->getSelectedItem()]);
    }

    if (menuBase.type == menuTypeItem)
    {
        hideSubmenu();
        return;
    }
    else if (menuBase.type == menuTypeGroup)
    {
        if (activeSubmenu == &menuCredits)
        {
            showInlineInfoPanel();
            display.synchronizeRefresh();
            return;
        }

        hideInlineInfoPanel();
        reloadSubmenu();
        showSubmenu();

        // ustawianie etykiety przycisku edycji/akcji
        if (((cMenuGroup*)activeSubmenu)->getSelChild()->type == menuTypeItem)
        {
            cMenuItem* selected_child = (cMenuItem*)((cMenuGroup*)activeSubmenu)->getSelChild();

            setLabelByMenuItemType(
              7, selected_child->getItemType(), selected_child->getValueEditState());
        }
        else
        {
            changeLabelText(7, "Enter"); // xxx wejscie do podmenu
        }

        refreshListsColors();
    }

    display.synchronizeRefresh();
}

void cConfigEditor::setLabelByMenuItemType(uint8_t label, menu_item_t type, uint8_t variant)
{
    switch (type)
    {
        case menuItemTypeValueU8:
        {
            if (variant == 0)
                changeLabelText(label, "Enter");
            else if (variant == 1)
                changeLabelText(label, "Confirm");
        }
        break;
        case menuTypeItemListValues: changeLabelText(label, "Enter"); break;
        case menuTypeItemListText: changeLabelText(label, "Enter"); break;
        case menuTypeItemListTextWithAction: changeLabelText(label, "Enter"); break;
        case menuTypeItemLabel: changeLabelText(label, ""); break;
        case menuTypeItemLabelPtr: changeLabelText(label, ""); break;
        case menuItemTypeEmpty: changeLabelText(label, ""); break;
        case menuTypeItemActionButton: changeLabelText(label, "Enter"); break;
        default: changeLabelText(label, ""); break;
    }
}

// edytowanie wartosci elementu menu
void cConfigEditor::itemEditorOpen(menu_item_t type,
                                   const char* title,
                                   const char* description,
                                   const void* setup)
{
    hideSubmenu();

    itemEditorShown = 1;

    showConfigItemLabel(title);
    showConfigItemDesctription(description);

    switch (type)
    {
        case menuItemTypeValueU8:
        {
            configEditor.loadConfigValuesList((strItemTypeListValues*)setup);
            break;
        }
        case menuTypeItemListValues:
        {
            configEditor.loadConfigValuesList((strItemTypeListValues*)setup);
            break;
        }
        case menuTypeItemListText:
        {
            configEditor.loadConfigTextList((strItemTypeListText*)setup);
            break;
        }
        case menuTypeItemListTextWithAction:
        {
            if (setup == &setupDispTheme || setup == &setupDispFont)
            {
                ThemeManager::scanThemesAndFonts();
                refreshThemeAndFontMenuOptions();
            }
            configEditor.loadConfigTextList((strItemTypeListText*)setup);
            break;
        }
        case menuTypeItemActionButton:
        {

            break;
        }

        default: break;
    }
}

void cConfigEditor::itemEditorClose()
{
    itemEditorShown = 0;
    hideConfigList();
    hideConfigItemLabel();
    hideConfigItemDesctription();

    refreshConfigMenu();

    cMenuItem* selected_child = (cMenuItem*)((cMenuGroup*)activeSubmenu)->getSelChild();
    switch (selected_child->getItemType())
    {
        case menuTypeItemActionButton:
        {
            if (((strItemTypeActionButton*)selected_child->getItemSetup())->funct2 != nullptr)
            {
                ((strItemTypeActionButton*)selected_child->getItemSetup())->funct2();
            }
            break;
        }

        default: break;
    }
}

void cConfigEditor::itemEditorApply()
{
    configListConfirm(configEditor.selectedConfigListPosition);

    itemEditorClose();
}

void cConfigEditor::itemEditorChangeValue(int16_t value)
{
    changeConfigListPosition(value);
}

void cConfigEditor::configListConfirm(uint8_t list_pos)
{
    if (((cMenuGroup*)activeSubmenu)->getSelChild()->type != menuTypeItem)
    {
        return;
    }

    cMenuItem* selected_child = (cMenuItem*)((cMenuGroup*)activeSubmenu)->getSelChild();

    switch (selected_child->getItemType())
    {
        case menuItemTypeValueU8:
        {

            break;
        }
        case menuTypeItemListValues:
        {
            strItemTypeListValues* temp_str =
              (strItemTypeListValues*)selected_child->getItemSetup();
            if (list_pos <= temp_str->max - temp_str->min)
                *(temp_str->value) = temp_str->min + list_pos;
            break;
        }
        case menuTypeItemListText:
        {
            strItemTypeListText* temp_str = (strItemTypeListText*)selected_child->getItemSetup();
            if (list_pos < temp_str->count)
                *(temp_str->value) = list_pos;
            break;
        }
        case menuTypeItemListTextWithAction:
        {
            strItemTypeListTextWithAction* temp_str =
              (strItemTypeListTextWithAction*)selected_child->getItemSetup();
            if (list_pos < temp_str->count)
                *(temp_str->value) = list_pos;
            temp_str->funct1();
            break;
        }
        case menuTypeItemActionButton:
        {

            break;
        }
        default: break;
    }

    saveConfigToEeprom();
}

// wykonywanie akcji/edycji na elemencie menu
void cMenuGroup::executeItem()
{
    if (childs[selectedItem] == nullptr || childs[selectedItem]->type != menuTypeItem)
        return;

    cMenuItem* selected_child = (cMenuItem*)childs[selectedItem];

    switch (selected_child->itemType)
    {
        case menuItemTypeValueU8:
        case menuTypeItemListValues:
        case menuTypeItemListText:
        case menuTypeItemListTextWithAction:
            configEditor.itemEditorOpen(selected_child->itemType,
                                        selected_child->itemName,
                                        selected_child->itemDesc,
                                        selected_child->itemSetup);
            break;
        case menuTypeItemLabel: break;
        case menuTypeItemLabelPtr: break;
        case menuItemTypeEmpty: break;
        case menuTypeItemActionButton:
        {
            if (((strItemTypeActionButton*)selected_child->itemSetup)->funct1 != nullptr)
            {
                ((strItemTypeActionButton*)selected_child->itemSetup)->funct1();
            }

            break;
        }

        default: break;
    }
}

void cMenuGroup::reloadValues()
{
    for (uint8_t i = 0; i < getCount(); i++)
    {
        if (childs[i] != nullptr && childs[i]->type == menuTypeItem)
        {
            char* valueText = ((cMenuItem*)childs[i])->getValue();

            childsValues[i] = valueText != nullptr ? valueText : (char*)ptrEmptyName;
        }
        else
        {
            childsValues[i] = (char*)ptrEmptyName;
        }
    }
}
