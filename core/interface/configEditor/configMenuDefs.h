#ifndef INTERFACE_CONFIGEDITOR_CONFIGMENUDEFS_H_
#define INTERFACE_CONFIGEDITOR_CONFIGMENUDEFS_H_

#include "mtStructs.h"
#include "scales.h"
#include <stdint.h>

typedef enum enMenuType
{
    menuTypeEmpty,
    menuTypeGroup,
    menuTypeItem,

} menu_t;

typedef enum enMenuItemType
{
    menuItemTypeEmpty,
    menuItemTypeValueU8,
    menuTypeItemListValues,
    menuTypeItemListText,
    menuTypeItemListTextWithAction,
    menuTypeItemLabel,
    menuTypeItemLabelPtr,
    menuTypeItemActionButton,

} menu_item_t;

struct strItemTypeValue8
{
    uint8_t* value;
    uint8_t min;
    uint8_t max;
    uint8_t interval; // narazie nie uzywane
    uint8_t dev;
};

struct strItemTypeListValues
{
    uint8_t* value;
    uint8_t min;
    uint8_t max;
    uint8_t interval; // narazie nie uzywane
    uint8_t dev;
};

struct strItemTypeListText
{
    uint8_t* value;
    uint8_t count;
    const char* const* ptrText;
};

struct strItemTypeListTextWithAction
{
    uint8_t* value;
    uint8_t count;
    const char* const* ptrText;
    void (*funct1)(void) = nullptr;
};

struct strItemTypeLabel
{
    const char* text;
};

struct strItemTypeLabelPtr
{
    const char** text;
};

struct strItemTypeActionButton
{
    void (*funct1)(void) = nullptr;
    void (*funct2)(void) = nullptr;
};

const char emptyName[5] = "";
const char* const ptrEmptyName = emptyName;

//===========================================================
//===========================================================
//===========================================================
// templates

const char* const onOffStateTexts[2] = {
    "Off",
    "On",
};

// general

const char* const brightness[3] = {
    "Low",
    "Medium",
    "High",
};

const char* const themeChoices[3] = {
    "Original",
    "Monochrome",
    "Anniversary",
};

const char* const ptrFont[1] = {
    "Original",
};

const char* const padsLayoutTexts[12] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12",
};

const char* const limiterModeTexts[2] = {
    "Subtle",
    "Extreme",
};

const char* const sendsModeTexts[2] = { "Pre-fader", "Post-fader" };

const char* const maxTracksTexts[kMaxTracksModeCount] = { "4", "8", "12", "16" };

const char* const fileManagerConfirmTexts[3] = {
    "Confirm all",
    "Confirm delete",
    "Never ask",
};

#ifndef PLATFORM_IMX
// perform mode (tidal/editor/perform.h: kLaunchBars, kTimeHolds, kPerfHolds, in this order)
const char* const launchBarsTexts[8] = {
    "Next bar", "2 bars", "3 bars", "4 bars", "6 bars", "8 bars", "12 bars", "16 bars",
};

const char* const timeHoldTexts[10] = {
    "Loop",     "Jump",      "Roll 1/4",  "Roll 3/16", "Roll 1/8",
    "Roll 3/32", "Roll 1/16", "Roll 3/64", "Roll 1/32", "Roll 1/64",
};

const char* const perfHoldTexts[4] = { "0.2 s", "0.3 s", "0.5 s", "0.8 s" };

// the TrackerHead box
const char* const boxPairTexts[2] = { "Keep this one", "Forget it, pair another" };
const char* const boxAddTexts[3] = { "-", "Add one", "Forget all" };
const char* const boxWifiTexts[3] = { "-", "Off", "On" };
const char* const boxOffTexts[2] = { "No", "Yes" };

const char* const launchPageTexts[2] = { "Stops other tracks", "Leaves other tracks" };
#endif

//===========================================================
//===========================================================
//===========================================================
// midi

const char* const clockIn[3] = {
    "Internal",
    "USB",
    "MIDI In jack",
};

const char* const midiOut[4] = {
    "Off",
    "USB",
    "MIDI Out jack",
    "USB + MIDI Out jack",
};

const char* const midiIn[4] = {
    "Off",
    "USB",
    "MIDI In jack",
    "USB + MIDI In jack",
};

const char* const middleC[4] = {
    "C-3",
    "C-4",
    "C-5",
    "C-6",
};

const char* const notesChannel[17] = {
    "ALL", "CH1",  "CH2",  "CH3",  "CH4",  "CH5",  "CH6",  "CH7",  "CH8",
    "CH9", "CH10", "CH11", "CH12", "CH13", "CH14", "CH15", "CH16",
};

const char* const slaveClockComp[kExternalClockCompMaxVal + 1] = {
    "-6", "-5", "-4", "-3", "-2", "-1", "0", "1", "2", "3", "4", "5", "6",
};

#ifdef PLATFORM_IMX
const char* const kUsbAudioList[6] = {
    "Off",
    "Input (2 in)",
    "Output (2 out)",
    "Output (28 out)",
    "In/Out (2 in, 2 out)",
    "In/Out (2 in, 28 out)",
};

const char* const kUsbSpeedList[2] = {
    "High-Speed",
    "Full-Speed",
};
#else
// Tracker Cycles on the Original Tracker: output only (the master mix to the
// computer); mtConfig.common.usbAudioMode 1 = output here
const char* const kUsbAudioList[2] = {
    "Off",
    "Output (2 out)",
};
#endif
//############################################################################################
//						OPISY PARAMETROW MENU CONFIG (SD keys -> /System/Text/config_hints.txt)
//############################################################################################

constexpr const char displBrightDesc[] = "displBright";
constexpr const char displThemeDesc[] = "displTheme";
constexpr const char displFontDesc[] = "displFont";
constexpr const char padsBrightDesc[] = "padsBright";

#ifdef TRACKER_MINI
constexpr const char scaleDesc[] = "scale.mini";
#else
constexpr const char scaleDesc[] = "scale";
#endif

constexpr const char rootNoteDesc[] = "rootNote";
constexpr const char padLayDesc[] = "padLay";
constexpr const char antialDesc[] = "antial";
constexpr const char limiterDesc[] = "limiter";
constexpr const char sendsDesc[] = "sends";
constexpr const char headroomDesc[] = "headroom";
constexpr const char snapToZeroDesc[] = "snapToZero";
constexpr const char maxTracksDesc[] = "maxTracks";
constexpr const char confirmFileDeleteDesc[] = "confirmFileDelete";
constexpr const char launchDesc[] = "launchKeys";
constexpr const char launchPageDesc[] = "launchPage";
constexpr const char timeDesc[] = "timeKeys";
constexpr const char perfHoldDesc[] = "movesHold";
constexpr const char midiDeviceDesc[] = "midiDevice";
constexpr const char newTempoDesc[] = "newTempo";
constexpr const char usbAudioDesc[] = "usbAudio";
#ifdef PLATFORM_IMX
constexpr const char usbSpeedDesc[] = "usbSpeed";
#endif
constexpr const char boxPairDesc[] = "boxPair";
constexpr const char boxAddDesc[] = "boxAdd";
constexpr const char boxWifiDesc[] = "boxWifi";
constexpr const char boxOffDesc[] = "boxOff";
constexpr const char firmUpdDesc[] = "firmUpd";
constexpr const char slaveClockCompDesc[] = "slaveClockComp";
constexpr const char supportedCcInDesc[] = "supportedCcIn";
constexpr const char programChangeInDesc[] = "programChangeIn";

#ifdef TRACKER_MINI
constexpr const char setupFunctionKeysDesc[] = "";
#endif

#endif /* INTERFACE_CONFIGEDITOR_CONFIGMENUDEFS_H_ */
