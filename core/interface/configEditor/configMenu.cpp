#include "configEditor/configMenu.h"
#include "configEditor/configEditor.h"

#include "configEditor/configMenuActions.h"
#include "ThemeManager.h"

#include "infoViewer/infoViewerDefs.h"

#include "polyassert.h"

#include <array>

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
cMenuGroup menuMidi(menuBase, "MIDI");
cMenuGroup menuPolix(menuBase, "Polix MIDI"); // tracker-polix

cMenuGroup menuUsb(menuBase, "USB");

cMenuGroup menuMetro(menuBase, "Metronome");
cMenuGroup menuFirmware(menuBase, "Firmware");

#ifdef TRACKER_MINI
cMenuGroup menuFunctionButtons(menuBase, "Fn buttons binding");
#endif

cMenuGroup menuCredits(menuBase, "Info");

// elementy/////////

// project settings
const strItemTypeListValues setupPatternDiv{ &mtProject.values.patternDiv, 0, 15, 1, 1 };
const strItemTypeListText setupPerfSource{ &mtConfig.general.performanceSource, 2, performanceSourceTexts };
const strItemTypeListTextWithAction setupPadsScale{ &mtProject.values.padBoardScale, 39, scaleNames, setPadBoardValues };
const strItemTypeListTextWithAction setupPadsRootNote{ &mtProject.values.padBoardRootNote,  37,  &allNotes[12], setPadBoardValues };
const strItemTypeListTextWithAction setupPadsLayout{ &mtProject.values.padBoardNoteOffset, 12, padsLayoutTexts, setPadBoardValues };
const strItemTypeListTextWithAction setupAntialiasing{ &mtProject.values.antialiasingEnable, 2, onOffStateTexts, setAntialiasingEnable };
const strItemTypeListTextWithAction setupLimiterMode{ &mtProject.values.limiterMode, 2, limiterModeTexts, setLimiterMode };
const strItemTypeListTextWithAction setupSendsMode{ &mtProject.values.sendsMode, 2, sendsModeTexts, setSendsMode };
const strItemTypeListTextWithAction setupHeadroomMode{ &mtProject.values.isHeadroomEnabled, 2, onOffStateTexts, setHeadroomMode };
const strItemTypeListTextWithAction setupSnapToZeroMode{ &mtProject.values.isSnapToZeroEnabled, 2, onOffStateTexts, setSnapToZeroMode };
const strItemTypeListTextWithAction setupMaxTracks{ &mtProject.values.maxTracksMode, kMaxTracksModeCount, maxTracksTexts, setMaxTracks };

cMenuItem melPerformanceSource(menuProject, "Performance presets", perfPresDesc, menuTypeItemListText, &setupPerfSource);
cMenuItem melPatternDiv(menuProject, "Pattern divider", pattDivDesc, menuTypeItemListValues, &setupPatternDiv);
cMenuItem melPadsScale(menuProject, "Notes scale", scaleDesc,  menuTypeItemListTextWithAction, &setupPadsScale);
cMenuItem melPadsRootNote(menuProject,  "Root note", rootNoteDesc, menuTypeItemListTextWithAction,  &setupPadsRootNote);
cMenuItem melPadsLayout(menuProject, "Notes layout", padLayDesc, menuTypeItemListTextWithAction, &setupPadsLayout);
cMenuItem melAntialiasingEnable(menuProject, "Anti-aliasing", antialDesc, menuTypeItemListTextWithAction, &setupAntialiasing);
cMenuItem melLimiterMode(menuProject, "Limiter mode", limiterDesc, menuTypeItemListTextWithAction, &setupLimiterMode);
cMenuItem melSendsMode(menuProject, "Sends mode", sendsDesc,  menuTypeItemListTextWithAction, &setupSendsMode);
cMenuItem melHeadroomMode(menuProject, "Extra headroom", headroomDesc,  menuTypeItemListTextWithAction, &setupHeadroomMode);
cMenuItem melSnapToZeroMode(menuProject, "Snap to zero", snapToZeroDesc,  menuTypeItemListTextWithAction, &setupSnapToZeroMode);
cMenuItem melMaxTracks(menuProject, "Max tracks", maxTracksDesc, menuTypeItemListTextWithAction, &setupMaxTracks);

// general
const strItemTypeListTextWithAction setupRadioRegion{ &mtConfig.general.radioRegion, 4, radioRegion, setRadioRegion };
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
const strItemTypeListText setupRecQuantization{ &mtConfig.general.recOptions, 4, recOptionsTexts };
const strItemTypeListText setupRecThreshold{ &mtConfig.general.recThreshold, recThreshold_count, recThresholdTexts };
const strItemTypeListText setupHexMode{ &mtConfig.general.numberingMode, std::size(numberingModeTexts), numberingModeTexts };
const strItemTypeListText setupPadPreviewInPatternEdit{ &mtConfig.general.padPreviewInPatternEdit, 3, padPreviewInPatternEditTexts };
const strItemTypeListText setupPatternArrangement{ &mtConfig.general.patternArrangement, 3, patternArrangementTexts };
const strItemTypeListText setupPatternInfo{ &mtConfig.general.patternInfo, 3, patternInfoTexts };
const strItemTypeListText setupNoteDisplayMode{ &mtConfig.general.noteDisplayMode, std::size(noteDisplayModeTexts), noteDisplayModeTexts };
const strItemTypeListText setupConfirmFileDelete{ &mtConfig.general.confirmFileDelete, std::size(fileManagerConfirmTexts), fileManagerConfirmTexts };

#ifndef TRACKER_MINI
cMenuItem melRadioReg(menuGeneral,
                      "Radio region",
                      radioRegDesc,
                      menuTypeItemListTextWithAction,
                      &setupRadioRegion);
#endif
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
cMenuItem melPadPreview(menuGeneral,
                        "Pads preview",
                        padsPrevDesc,
                        menuTypeItemListText,
                        &setupPadPreviewInPatternEdit);
#endif
cMenuItem melRecQuantization(menuGeneral,
                             "Recording options",
                             recNotesDesc,
                             menuTypeItemListText,
                             &setupRecQuantization);
cMenuItem melRecThreshold(menuGeneral,
                          "Recording Threshold",
                          recThresholdDesc,
                          menuTypeItemListText,
                          &setupRecThreshold);
cMenuItem melHexMode(menuGeneral,
                     "Numbering mode",
                     hexModeDesc,
                     menuTypeItemListText,
                     &setupHexMode);
cMenuItem melPatternArrangement(menuGeneral,
                                "Pattern arrangement",
                                patternArraDesc,
                                menuTypeItemListText,
                                &setupPatternArrangement);
cMenuItem melPatternInfo(menuGeneral,
                         "Pattern top info",
                         patternInfo,
                         menuTypeItemListText,
                         &setupPatternInfo);
cMenuItem melNoteDisplayMode(menuGeneral,
                             "Note display",
                             noteDisplayModeDesc,
                             menuTypeItemListText,
                             &setupNoteDisplayMode);
cMenuItem melConfirmFileDelete(menuGeneral,
                               "File Manager",
                               confirmFileDeleteDesc,
                               menuTypeItemListText,
                               &setupConfirmFileDelete);

//==================================================================================================================================================================
// Metroneome
const strItemTypeListTextWithAction setupMetroState{ &mtConfig.metronome.state, 2, onOffStateTexts, setMetronomValues };
const strItemTypeListTextWithAction setupMetroPreRoll{ &mtConfig.metronome.preRoll, 2, onOffStateTexts, setMetronomValues };
const strItemTypeListTextWithAction setupMetroTimeSigNum{ &mtConfig.metronome.timeSignatureNumerator, 12, metroTimeSig, setMetronomValues };
const strItemTypeListTextWithAction setupMetroTimeSigDenum{ &mtConfig.metronome.timeSignatureDenominator, 12, metroTimeSig, setMetronomValues };
const strItemTypeListValues setupMetroVolume{ &mtConfig.metronome.volume, 0, 100, 1, 0 };

cMenuItem melMetroState(menuMetro,
                        "State",
                        nullptr,
                        menuTypeItemListTextWithAction,
                        &setupMetroState);
cMenuItem melMetroPreRoll(menuMetro,
                          "Pre roll",
                          nullptr,
                          menuTypeItemListTextWithAction,
                          &setupMetroPreRoll);
cMenuItem melMetroTimeSigNum(menuMetro,
                             "Time signature num",
                             nullptr,
                             menuTypeItemListTextWithAction,
                             &setupMetroTimeSigNum);
cMenuItem melMetroTimeSigDenum(menuMetro,
                               "Time signature denum",
                               nullptr,
                               menuTypeItemListTextWithAction,
                               &setupMetroTimeSigDenum);
cMenuItem melMetroVolume(menuMetro, "Volume", nullptr, menuTypeItemListValues, &setupMetroVolume);

//==================================================================================================================================================================
// MIDI
const strItemTypeListText clockInSetup{ &mtConfig.midi.clkIn, 3, clockIn };
const strItemTypeListText clockOutSetup{ &mtConfig.midi.clkOut, 4, midiOut };
const strItemTypeListText transportInSetup{ &mtConfig.midi.transportIn, 3, clockIn };
const strItemTypeListText transportOutSetup{ &mtConfig.midi.transportOut, 4, midiOut };
const strItemTypeListText notesInModeSetup{ &mtConfig.midi.notesInMode, 4, midiIn };
const strItemTypeListText notesOutModeSetup{ &mtConfig.midi.notesOutMode, 4, midiOut };
const strItemTypeListText notesInChanneletup{ &mtConfig.midi.notesInChannel, 17, notesChannel };
const strItemTypeListText ccInModeSetup{ &mtConfig.midi.ccInMode, 4, midiIn };
const strItemTypeListText ccInChannelSetup{ &mtConfig.midi.ccInChannel, 17, notesChannel };
const strItemTypeListText programChangeInModeSetup{ &mtConfig.midi.programChangeInMode, 4, midiIn };
const strItemTypeListText programChangeInChannelSetup{ &mtConfig.midi.programChangeInChannel,
                                                       17,
                                                       notesChannel };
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
cMenuItem melNotsInMode(menuMidi, "Notes in", nullptr, menuTypeItemListText, &notesInModeSetup);
cMenuItem melNotesInChannel(menuMidi,
                            "Notes in channel",
                            nullptr,
                            menuTypeItemListText,
                            &notesInChanneletup);
cMenuItem melNotsOutMode(menuMidi, "MIDI out", nullptr, menuTypeItemListText, &notesOutModeSetup);
cMenuItem melCCInMode(menuMidi, "CC in", supportedCcInDesc, menuTypeItemListText, &ccInModeSetup);
cMenuItem melCCInChannel(menuMidi,
                         "CC in channel",
                         supportedCcInDesc,
                         menuTypeItemListText,
                         &ccInChannelSetup);
cMenuItem melProgramChangeInMode(menuMidi,
                                 "Program Change in",
                                 programChangeInDesc,
                                 menuTypeItemListText,
                                 &programChangeInModeSetup);
cMenuItem melProgramChangeInChannel(menuMidi,
                                    "Program Change in ch.",
                                    programChangeInDesc,
                                    menuTypeItemListText,
                                    &programChangeInChannelSetup);
cMenuItem melMiddleC(menuMidi, "Middle C", nullptr, menuTypeItemListText, &middleCSetup);
cMenuItem melSlaveClockComp(menuMidi,
                            "Clock sync correction",
                            slaveClockCompDesc,
                            menuTypeItemListTextWithAction,
                            &slaveClockCompSetup);

//==================================================================================================================================================================
// tracker-polix: Config > Polix MIDI (all Polix MIDI channels and MIDI-CV settings, plan D6/D7).
// Values live in mtConfig.polix; core/polix/host/polix_host.cpp picks up changes every audio block.
// CC number 0 means "off".
const char* const polixChannelTexts[17] = {
    "Off", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16",
};
const char* const polixPortTexts[4] = { "Off", "USB", "MIDI jack", "USB + jack" };
const char* const polixSlideTexts[3] = { "Pitch bend", "CCs", "Off" };
constexpr const char polixRunDesc[] = "polixRun";
constexpr const char polixZeroDesc[] = "polixZero";
constexpr const char polixBendDesc[] = "polixBend";
constexpr const char polixSlideDesc[] = "polixSlide";
constexpr const char polixCcDesc[] = "polixCc";
constexpr const char polixRateDesc[] = "polixRate";

const strItemTypeListText polixRunSetup{ &mtConfig.polix.run, 2, onOffStateTexts };
const strItemTypeListText polixPortSetup{ &mtConfig.polix.outPort, 4, polixPortTexts };
const strItemTypeListText polixT1ChSetup{ &mtConfig.polix.trackChannel[0], 17, polixChannelTexts };
const strItemTypeListText polixT2ChSetup{ &mtConfig.polix.trackChannel[1], 17, polixChannelTexts };
const strItemTypeListValues polixZeroSetup{ &mtConfig.polix.zeroVoltNote, 0, 96, 1, 0 };
const strItemTypeListValues polixBendSetup{ &mtConfig.polix.bendRange, 1, 24, 1, 0 };
const strItemTypeListText polixT1SlideSetup{ &mtConfig.polix.slideMode[0], 3, polixSlideTexts };
const strItemTypeListText polixT2SlideSetup{ &mtConfig.polix.slideMode[1], 3, polixSlideTexts };
const strItemTypeListValues polixT1SlideCcSetup{ &mtConfig.polix.slideToggleCc[0], 0, 127, 1, 0 };
const strItemTypeListValues polixT2SlideCcSetup{ &mtConfig.polix.slideToggleCc[1], 0, 127, 1, 0 };
const strItemTypeListValues polixT1CvCcSetup{ &mtConfig.polix.cvCc[0], 0, 127, 1, 0 };
const strItemTypeListValues polixT2CvCcSetup{ &mtConfig.polix.cvCc[1], 0, 127, 1, 0 };
const strItemTypeListText polixLaneChSetup[8] = {
    { &mtConfig.polix.laneChannel[0], 17, polixChannelTexts }, { &mtConfig.polix.laneChannel[1], 17, polixChannelTexts },
    { &mtConfig.polix.laneChannel[2], 17, polixChannelTexts }, { &mtConfig.polix.laneChannel[3], 17, polixChannelTexts },
    { &mtConfig.polix.laneChannel[4], 17, polixChannelTexts }, { &mtConfig.polix.laneChannel[5], 17, polixChannelTexts },
    { &mtConfig.polix.laneChannel[6], 17, polixChannelTexts }, { &mtConfig.polix.laneChannel[7], 17, polixChannelTexts },
};
const strItemTypeListValues polixLaneCcSetup[8] = {
    { &mtConfig.polix.laneCc[0], 0, 127, 1, 0 }, { &mtConfig.polix.laneCc[1], 0, 127, 1, 0 },
    { &mtConfig.polix.laneCc[2], 0, 127, 1, 0 }, { &mtConfig.polix.laneCc[3], 0, 127, 1, 0 },
    { &mtConfig.polix.laneCc[4], 0, 127, 1, 0 }, { &mtConfig.polix.laneCc[5], 0, 127, 1, 0 },
    { &mtConfig.polix.laneCc[6], 0, 127, 1, 0 }, { &mtConfig.polix.laneCc[7], 0, 127, 1, 0 },
};
const strItemTypeListValues polixRateSetup{ &mtConfig.polix.ccIntervalMs, 1, 50, 1, 0 };

cMenuItem melPolixRun(menuPolix, "Polix run", polixRunDesc, menuTypeItemListText, &polixRunSetup);
cMenuItem melPolixPort(menuPolix, "MIDI out port", nullptr, menuTypeItemListText, &polixPortSetup);
cMenuItem melPolixT1Ch(menuPolix, "Track 1 channel", nullptr, menuTypeItemListText, &polixT1ChSetup);
cMenuItem melPolixT2Ch(menuPolix, "Track 2 channel", nullptr, menuTypeItemListText, &polixT2ChSetup);
cMenuItem melPolixZero(menuPolix, "0 V = MIDI note", polixZeroDesc, menuTypeItemListValues, &polixZeroSetup);
cMenuItem melPolixBend(menuPolix, "Pitch bend range", polixBendDesc, menuTypeItemListValues, &polixBendSetup);
cMenuItem melPolixT1Slide(menuPolix, "Track 1 slide", polixSlideDesc, menuTypeItemListText, &polixT1SlideSetup);
cMenuItem melPolixT2Slide(menuPolix, "Track 2 slide", polixSlideDesc, menuTypeItemListText, &polixT2SlideSetup);
cMenuItem melPolixT1SlideCc(menuPolix, "Track 1 slide CC", polixCcDesc, menuTypeItemListValues, &polixT1SlideCcSetup);
cMenuItem melPolixT2SlideCc(menuPolix, "Track 2 slide CC", polixCcDesc, menuTypeItemListValues, &polixT2SlideCcSetup);
cMenuItem melPolixT1CvCc(menuPolix, "Track 1 CV lane CC", polixCcDesc, menuTypeItemListValues, &polixT1CvCcSetup);
cMenuItem melPolixT2CvCc(menuPolix, "Track 2 CV lane CC", polixCcDesc, menuTypeItemListValues, &polixT2CvCcSetup);
cMenuItem melPolixL1Ch(menuPolix, "MOD lane 1 channel", nullptr, menuTypeItemListText, &polixLaneChSetup[0]);
cMenuItem melPolixL1Cc(menuPolix, "MOD lane 1 CC", polixCcDesc, menuTypeItemListValues, &polixLaneCcSetup[0]);
cMenuItem melPolixL2Ch(menuPolix, "MOD lane 2 channel", nullptr, menuTypeItemListText, &polixLaneChSetup[1]);
cMenuItem melPolixL2Cc(menuPolix, "MOD lane 2 CC", polixCcDesc, menuTypeItemListValues, &polixLaneCcSetup[1]);
cMenuItem melPolixL3Ch(menuPolix, "MOD lane 3 channel", nullptr, menuTypeItemListText, &polixLaneChSetup[2]);
cMenuItem melPolixL3Cc(menuPolix, "MOD lane 3 CC", polixCcDesc, menuTypeItemListValues, &polixLaneCcSetup[2]);
cMenuItem melPolixL4Ch(menuPolix, "MOD lane 4 channel", nullptr, menuTypeItemListText, &polixLaneChSetup[3]);
cMenuItem melPolixL4Cc(menuPolix, "MOD lane 4 CC", polixCcDesc, menuTypeItemListValues, &polixLaneCcSetup[3]);
cMenuItem melPolixL5Ch(menuPolix, "MOD lane 5 channel", nullptr, menuTypeItemListText, &polixLaneChSetup[4]);
cMenuItem melPolixL5Cc(menuPolix, "MOD lane 5 CC", polixCcDesc, menuTypeItemListValues, &polixLaneCcSetup[4]);
cMenuItem melPolixL6Ch(menuPolix, "MOD lane 6 channel", nullptr, menuTypeItemListText, &polixLaneChSetup[5]);
cMenuItem melPolixL6Cc(menuPolix, "MOD lane 6 CC", polixCcDesc, menuTypeItemListValues, &polixLaneCcSetup[5]);
cMenuItem melPolixL7Ch(menuPolix, "MOD lane 7 channel", nullptr, menuTypeItemListText, &polixLaneChSetup[6]);
cMenuItem melPolixL7Cc(menuPolix, "MOD lane 7 CC", polixCcDesc, menuTypeItemListValues, &polixLaneCcSetup[6]);
cMenuItem melPolixL8Ch(menuPolix, "MOD lane 8 channel", nullptr, menuTypeItemListText, &polixLaneChSetup[7]);
cMenuItem melPolixL8Cc(menuPolix, "MOD lane 8 CC", polixCcDesc, menuTypeItemListValues, &polixLaneCcSetup[7]);
cMenuItem melPolixRate(menuPolix, "CC/bend interval ms", polixRateDesc, menuTypeItemListValues, &polixRateSetup);

// Phase 5: AUX X/Y/Z and CTRL 1/2 from MIDI in, OUT A/B to MIDI out.
const char* const polixAuxSrcTexts[3] = { "CC", "Note gate", "Note pitch" };
constexpr const char polixInDesc[] = "polixIn";
constexpr const char polixAuxDesc[] = "polixAux";
constexpr const char polixCtrlDesc[] = "polixCtrl";
constexpr const char polixOutDesc[] = "polixOut";
const strItemTypeListText polixInPortSetup{ &mtConfig.polix.inPort, 4, polixPortTexts };
const strItemTypeListText polixAuxChSetup[3] = { { &mtConfig.polix.auxChannel[0], 17, polixChannelTexts },
                                                 { &mtConfig.polix.auxChannel[1], 17, polixChannelTexts },
                                                 { &mtConfig.polix.auxChannel[2], 17, polixChannelTexts } };
const strItemTypeListText polixAuxSrcSetup[3] = { { &mtConfig.polix.auxSource[0], 3, polixAuxSrcTexts },
                                                  { &mtConfig.polix.auxSource[1], 3, polixAuxSrcTexts },
                                                  { &mtConfig.polix.auxSource[2], 3, polixAuxSrcTexts } };
const strItemTypeListValues polixAuxNumSetup[3] = { { &mtConfig.polix.auxNumber[0], 0, 127, 1, 0 },
                                                    { &mtConfig.polix.auxNumber[1], 0, 127, 1, 0 },
                                                    { &mtConfig.polix.auxNumber[2], 0, 127, 1, 0 } };
const strItemTypeListText polixCtrlChSetup{ &mtConfig.polix.ctrlChannel, 17, polixChannelTexts };
const strItemTypeListValues polixCtrlCcSetup[2] = { { &mtConfig.polix.ctrlCc[0], 0, 127, 1, 0 },
                                                    { &mtConfig.polix.ctrlCc[1], 0, 127, 1, 0 } };
const strItemTypeListText polixOutChSetup[2] = { { &mtConfig.polix.outChannel[0], 17, polixChannelTexts },
                                                 { &mtConfig.polix.outChannel[1], 17, polixChannelTexts } };
const strItemTypeListValues polixOutCcSetup[2] = { { &mtConfig.polix.outCc[0], 0, 127, 1, 0 },
                                                   { &mtConfig.polix.outCc[1], 0, 127, 1, 0 } };
const strItemTypeListValues polixOutNoteSetup[2] = { { &mtConfig.polix.outNote[0], 0, 127, 1, 0 },
                                                     { &mtConfig.polix.outNote[1], 0, 127, 1, 0 } };

cMenuItem melPolixInPort(menuPolix, "MIDI in port", polixInDesc, menuTypeItemListText, &polixInPortSetup);
cMenuItem melPolixAuxXCh(menuPolix, "AUX X channel", polixAuxDesc, menuTypeItemListText, &polixAuxChSetup[0]);
cMenuItem melPolixAuxXSrc(menuPolix, "AUX X source", polixAuxDesc, menuTypeItemListText, &polixAuxSrcSetup[0]);
cMenuItem melPolixAuxXNum(menuPolix, "AUX X CC / note", polixAuxDesc, menuTypeItemListValues, &polixAuxNumSetup[0]);
cMenuItem melPolixAuxYCh(menuPolix, "AUX Y channel", polixAuxDesc, menuTypeItemListText, &polixAuxChSetup[1]);
cMenuItem melPolixAuxYSrc(menuPolix, "AUX Y source", polixAuxDesc, menuTypeItemListText, &polixAuxSrcSetup[1]);
cMenuItem melPolixAuxYNum(menuPolix, "AUX Y CC / note", polixAuxDesc, menuTypeItemListValues, &polixAuxNumSetup[1]);
cMenuItem melPolixAuxZCh(menuPolix, "AUX Z channel", polixAuxDesc, menuTypeItemListText, &polixAuxChSetup[2]);
cMenuItem melPolixAuxZSrc(menuPolix, "AUX Z source", polixAuxDesc, menuTypeItemListText, &polixAuxSrcSetup[2]);
cMenuItem melPolixAuxZNum(menuPolix, "AUX Z CC / note", polixAuxDesc, menuTypeItemListValues, &polixAuxNumSetup[2]);
cMenuItem melPolixCtrlCh(menuPolix, "CTRL channel", polixCtrlDesc, menuTypeItemListText, &polixCtrlChSetup);
cMenuItem melPolixCtrl1Cc(menuPolix, "CTRL 1 CC", polixCtrlDesc, menuTypeItemListValues, &polixCtrlCcSetup[0]);
cMenuItem melPolixCtrl2Cc(menuPolix, "CTRL 2 CC", polixCtrlDesc, menuTypeItemListValues, &polixCtrlCcSetup[1]);
cMenuItem melPolixOutACh(menuPolix, "OUT A channel", polixOutDesc, menuTypeItemListText, &polixOutChSetup[0]);
cMenuItem melPolixOutACc(menuPolix, "OUT A CC", polixOutDesc, menuTypeItemListValues, &polixOutCcSetup[0]);
cMenuItem melPolixOutANote(menuPolix, "OUT A gate note", polixOutDesc, menuTypeItemListValues, &polixOutNoteSetup[0]);
cMenuItem melPolixOutBCh(menuPolix, "OUT B channel", polixOutDesc, menuTypeItemListText, &polixOutChSetup[1]);
cMenuItem melPolixOutBCc(menuPolix, "OUT B CC", polixOutDesc, menuTypeItemListValues, &polixOutCcSetup[1]);
cMenuItem melPolixOutBNote(menuPolix, "OUT B gate note", polixOutDesc, menuTypeItemListValues, &polixOutNoteSetup[1]);

// Phase 7: MIDI Program Change -> Polix preset.
constexpr const char polixPcDesc[] = "polixPc";
const strItemTypeListText polixPcChSetup{ &mtConfig.polix.pcChannel, 17, polixChannelTexts };
cMenuItem melPolixPcCh(menuPolix, "Preset PC channel", polixPcDesc, menuTypeItemListText, &polixPcChSetup);

// Phase 8: MX expander, CLK OUT and Root over MIDI.
const char* const polixMxTypeTexts[2] = { "Notes 35-42", "CC 102-109" };
const char* const polixMxModeTexts[9] = { "Transport A", "Transport B", "Transport C", "Prob Clocks", "Mod Clocks",
                                          "Stage Num",   "Mod Stage Num", "Mod Gate",  "Mod Trig" };
const char* const polixMxAssignTexts[8] = { "TRK 1 / Lane 1", "TRK 2 / Lane 2", "Lane 3", "Lane 4",
                                            "Lane 5",         "Lane 6",         "Lane 7", "Lane 8" };
constexpr const char polixMxDesc[] = "polixMx";
constexpr const char polixClkDesc[] = "polixClk";
constexpr const char polixRootDesc[] = "polixRoot";
const strItemTypeListText polixMxChSetup{ &mtConfig.polix.mxChannel, 17, polixChannelTexts };
const strItemTypeListText polixMxTypeSetup{ &mtConfig.polix.mxType, 2, polixMxTypeTexts };
const strItemTypeListText polixMxModeSetup{ &mtConfig.polix.mxMode, 9, polixMxModeTexts };
const strItemTypeListText polixMxAssignSetup{ &mtConfig.polix.mxAssign, 8, polixMxAssignTexts };
const strItemTypeListText polixClkChSetup{ &mtConfig.polix.clkChannel, 17, polixChannelTexts };
const strItemTypeListValues polixClkNoteSetup{ &mtConfig.polix.clkNote, 0, 127, 1, 0 };
const strItemTypeListValues polixClkCcSetup{ &mtConfig.polix.clkCc, 0, 127, 1, 0 };
const strItemTypeListValues polixClkDivSetup{ &mtConfig.polix.clkDivM1, 0, 255, 1, 0 };
const strItemTypeListValues polixClkOffsetSetup{ &mtConfig.polix.clkOffset, 0, 255, 1, 0 };
const strItemTypeListText polixRootChSetup{ &mtConfig.polix.rootChannel, 17, polixChannelTexts };
cMenuItem melPolixMxCh(menuPolix, "MX channel", polixMxDesc, menuTypeItemListText, &polixMxChSetup);
cMenuItem melPolixMxType(menuPolix, "MX messages", polixMxDesc, menuTypeItemListText, &polixMxTypeSetup);
cMenuItem melPolixMxMode(menuPolix, "MX mode", polixMxDesc, menuTypeItemListText, &polixMxModeSetup);
cMenuItem melPolixMxAssign(menuPolix, "MX track / lane", polixMxDesc, menuTypeItemListText, &polixMxAssignSetup);
cMenuItem melPolixClkCh(menuPolix, "CLK OUT channel", polixClkDesc, menuTypeItemListText, &polixClkChSetup);
cMenuItem melPolixClkNote(menuPolix, "CLK OUT note", polixClkDesc, menuTypeItemListValues, &polixClkNoteSetup);
cMenuItem melPolixClkCc(menuPolix, "CLK OUT CC", polixClkDesc, menuTypeItemListValues, &polixClkCcSetup);
cMenuItem melPolixClkDiv(menuPolix, "CLK OUT div - 1", polixClkDesc, menuTypeItemListValues, &polixClkDivSetup);
cMenuItem melPolixClkOffset(menuPolix, "CLK OUT offset", polixClkDesc, menuTypeItemListValues, &polixClkOffsetSetup);
cMenuItem melPolixRootCh(menuPolix, "Root channel", polixRootDesc, menuTypeItemListText, &polixRootChSetup);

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

// clang-format on

//=====================================================================================================================================
//=====================================================================================================================================
//=====================================================================================================================================
//=====================================================================================================================================
//=====================================================================================================================================

hMenuItem activeSubmenu;

void cConfigEditor::createConfigMenu()
{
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
