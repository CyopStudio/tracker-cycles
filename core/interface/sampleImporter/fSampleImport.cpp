#include "../tidal/tidal_banks.h"
#include "../../tidal/core/mapping.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "sampleImporter/sampleImporter.h"

#include "core/interfaceMenuPopup.h"
#include "core/interfacePopups.h"

#include "core/graphicProcessing.h"
#include "mtAudioEngine.h"
#include "projectEditor/projectEditor.h"

#include "Platform.h"
#include "mtConfig.h"
#include "mtPadBoard.h"
#include "mtPadsBacklight.h"
#include "util_string.h"

#include <cr_section_macros.h>

extern uint8_t externalRamScratchBuff[];

__NOINIT(EXTERNAL_RAM) strTrackerSpectrum cSampleImporter::spectrum[2];
__NOINIT(EXTERNAL_RAM) uint8_t cSampleImporter::instrumentSelectionTab[kSampleInstrumentsCount];
__NOINIT(EXTERNAL_RAM) uint16_t cSampleImporter::fileOrder[MAX_SELECT];
__NOINIT(EXTERNAL_RAM) uint32_t cSampleImporter::fileOrderMemory[MAX_SELECT];
__NOINIT(EXTERNAL_RAM) bool cSampleImporter::fileOrderIsStereo[MAX_SELECT];
__NOINIT(EXTERNAL_RAM) char* cSampleImporter::fileOrderNames[MAX_SELECT];
// Raw aligned storage avoids a static constructor writing to EXTERNAL_RAM (0x70000000)
// during .init_array before MK66 ExternalSdram::init() runs in setup().
__NOINIT(EXTERNAL_RAM)
alignas(FileBrowserData) static uint8_t s_browserDataStorage[sizeof(FileBrowserData)];

FileBrowserData& cSampleImporter::browserData()
{
    return *reinterpret_cast<FileBrowserData*>(s_browserDataStorage);
}

namespace
{
// Top 448 KB of externalRamScratchBuff ([320 KB .. 768 KB]), strictly above
// sdStream's [0 .. 320 KB] audio preview window.
static constexpr uint32_t kSdStreamReservedBytes = 320 * 1024;
static constexpr uint32_t kTotalSampleLoaderScratchBytes = 448 * 1024;
static constexpr uint32_t kSampleLoaderScratchBaseOffset =
  SHARED_SCRATCH_MEMORY_SIZE - kTotalSampleLoaderScratchBytes;

static constexpr uint32_t kExplorerPtrsBytes =
  cSampleImporter::kMaxExplorerEntries * sizeof(char*); // 32 KB
static constexpr uint32_t kFileSelectionBytes =
  cSampleImporter::kMaxExplorerEntries * sizeof(uint8_t); // 8 KB
static constexpr uint32_t kFileMemoryUnknown = 0xFFFFFFFF; // not read from the card yet

static constexpr uint32_t kMarkedPathsBytes = 12 * 1024;
static constexpr uint32_t kFileNamesPoolBytes = kTotalSampleLoaderScratchBytes -
                                                kExplorerPtrsBytes - kFileSelectionBytes -
                                                kMarkedPathsBytes; // 396 KB

static_assert(kSampleLoaderScratchBaseOffset >= kSdStreamReservedBytes,
              "Sample Loader scratch overlaps sdStream audio preview buffer");
static_assert(kExplorerPtrsBytes == 32 * 1024, "Expected 32 KB pointer table");
static_assert(kFileSelectionBytes == 8 * 1024, "Expected 8 KB selection bitmap");
static_assert(kMarkedPathsBytes >= MAX_SELECT * PATCH_SIZE, "Expected room for all marked paths");
static_assert(kFileNamesPoolBytes == 396 * 1024, "Expected 396 KB packed string pool");
static_assert(kSampleLoaderScratchBaseOffset + kTotalSampleLoaderScratchBytes <=
                SHARED_SCRATCH_MEMORY_SIZE,
              "Sample Loader scratch exceeds SHARED_SCRATCH_MEMORY_SIZE");
} // namespace

cSampleImporter sampleImporter;
static cSampleImporter* SI = &sampleImporter;

static void functMiniMiddle(uint8_t state);

static void functPads(uint8_t pad, uint8_t state, int16_t velo);

static void functMenu(uint8_t state);

static void functPlayAction();

static void functEnter();
static void functRename();
static void functRenameOrSelect();
static void functDeleteUnused();
static void functShift(uint8_t state);

static void functInstrumentAdd();
static void functInstrumentAddNext();
// static  uint8_t functInstrumentWavetableAdd();
static void functInstrumentDelete();

static void functInstrumentImport();
static void functImportBeatSlices();
static void functReplaceWithBeatSlicesConfirm();

static void functImportAndReplaceInstrumentConfirm();

static void functImportCancel();
static void functImportLoFiApply();
static void functImportApply();
static void functImportStreamApply();
static void functMemoryModeOrToggle();
static void functImportPreview(uint8_t state);
static void functImportStart();
static void functImportEnd();
static void functImportEncoder(int16_t value);

static void functDelete(uint8_t state);
static void functBank(uint8_t state);

static void functLeft();
static void functRight();
static void functUp();
static void functDown();

static void functCopyPaste();

static void functConfirmKey();

static void functPreviewFile(uint8_t state);

static void functEncoder(int16_t value);

static void functSwitchModule(uint8_t button);

static void functConfirmRename();
static void functCancelRename();
static void functAutoNameRename();

static void functDeleteBackspace(uint8_t state);

static void functStopPatternYes();
static void functStopPatternNo();

static void functDeleteInstrumentConfirm();
static void functDeleteInstrumentDeny();
static void functDeleteUnusedInstrumentsConfirm();

static void functReplaceInstrumentConfirm();
static void functReplaceInstrumentDeny();
static void functSelectPreviewVolume(uint8_t state);

void cSampleImporter::update()
{
    uint8_t managerStatus = newFileManager.getStatus();

    if (managerStatus == fmDrawingSampleWaveformEnd)
    {
        refreshSpectrum = 1;
        refreshPoints = 1;

        ip->unblockAllInputs();

        importSampleSamplesCount = newFileManager.getImportingSamplesCount();

        // start ekranu importu
        calcImportFreeMem();
        calcPlayProgressValue();
        showImportScreen();
        setImportFuncts();
        functImportStart();

        newFileManager.clearStatus();
    }
    else if (managerStatus == fmImportSamplesEnd)
    {
        if (filesMarked || isBeatSliceImport)
        {
            cancelSelect(listFiles);
        }
        if (isBeatSliceImport)
        {
            isBeatSliceImport = false;
            showBeatSliceResult();
        }

        if (addNextFlag)
        {
            addNextFlag = 0;
            selectedSlot = (selectedSlot + addNextOffset >= kSampleInstrumentsCount)
                             ? kSampleInstrumentsCount - 1
                             : selectedSlot + addNextOffset;
        }

        cancelSelect(listInstruments);

        listInstrumentSlots();
        refreshInstrumentsList();

        handleMemoryBar();

        showDefaultScreen();

        refreshActionButtons();

        ip->unblockAllInputs();

        newFileManager.clearStatus();
    }
    else if (managerStatus == fmCopyingInstrumentsEnd)
    {
        newFileManager.clearStatus();
        if (pasteNext())
        {
            return;
        }

        listInstrumentSlots();
        refreshInstrumentsList();

        selectionActive[listInstruments] = 0;

        refreshActionButtons();

        handleMemoryBar();
        ip->unblockAllInputs();

        newFileManager.clearStatus();
    }
    else if (managerStatus == fmDeleteInstrumentsEnd)
    {
        newFileManager.clearStatus();

        if (!stepDelete || !stepDeleteUnusedInstruments())
        {
            listInstrumentSlots();
            refreshInstrumentsList();
            handleMemoryBar();

            refreshActionButtons();

            ip->unblockAllInputs();

            stepDelete = false;
        }
    }
    else if (managerStatus >= fmError)
    {
        ip->unblockAllInputs();

        newFileManager.clearStatus();

        if (isBeatSliceImport)
        {
            isBeatSliceImport = false;
            listInstrumentSlots();
            refreshInstrumentsList();
            handleMemoryBar();
            showDefaultScreen();
            showBeatSliceResult();
        }
    }

    // Something got a number: added, pasted or renamed
    if (managerStatus == 0 && !beatSliceMessagePending)
    {
        showNumberedName();
    }

    // The progress popup shares its text with this one, so it has to be gone first.
    if (beatSliceMessagePending && beatSliceMessageDelay > 100)
    {
        beatSliceMessagePending = false;
        if (messageLine2[0] != 0)
        {
            mtPopups.show(0, beatSliceMessage, messageLine2);
        }
        else
        {
            mtPopups.show(0, beatSliceMessage);
        }
        messageLine2[0] = 0;
    }

    if (refreshProgressCalc && refreshPlayProgressValue > 10)
    {
        refreshPlayProgressValue = 0;

        calcPlayProgressValue();
        showImportPreviewValue();
        showImportStartPointValue();
        showImportEndPointValue();

        if (playProgressValue <= importPreviewEndPoint &&
            playProgressValue >= importPreviewStartPoint)
            refreshSpectrumProgress = 1;
    }
    if (refreshSpectrum)
    {
        display.refreshControl(spectrumControl[0]);
        display.refreshControl(spectrumControl[1]);
        refreshSpectrum = 0;
    }
    if (refreshSpectrumProgress)
    {
        display.setControlShow(progressCursor);
        display.setControlValue(progressCursor, playProgressInSpectrum);
        display.refreshControl(progressCursor);

        refreshSpectrumProgress = 0;
    }
    if (refreshPoints)
    {
        processPoints();
        display.refreshControl(SI->pointsControl);
        refreshPoints = 0;
    }

    if (importWithDelay &&
        refreshPlayProgressValue > 100) // opoznienie przetwarzania importu eliminujace laga
    {
        importWithDelay = false;
        importPartOfSample();
    }

    if (shownVersion != banks::version() && versionDelay > 300 && !currentCopyStatusFlag)
    {
        versionDelay = 0;
        if (listLoaded())
        {
            display.refreshControl(instrumentListControl);
        }
        if (!bankKeysShown && !keyboardManager.getState() && !refreshProgressCalc)
        {
            handleMemoryBar();
        }
    }

    if (delayRefreshGUI && guiRefreshDelay > 300)
    {
        delayRefreshGUI = false;
        handleMemoryBar();
        refreshActionButtons();
        display.synchronizeRefresh();
    }
}

void cSampleImporter::bindExplorerScratch()
{
    uint8_t* cursor = externalRamScratchBuff + kSampleLoaderScratchBaseOffset;
    explorerNames = reinterpret_cast<char**>(cursor);
    cursor += kExplorerPtrsBytes;
    fileSelectionTab = cursor;
    cursor += kFileSelectionBytes;
    fileOrderPaths = reinterpret_cast<char (*)[PATCH_SIZE]>(cursor);
    cursor += kMarkedPathsBytes;
    char* namesPool = reinterpret_cast<char*>(cursor);

    FileBrowserData& bd = browserData();

    if (!browserInitialized)
    {
        memset(&bd, 0, sizeof(bd));
        bd.currentPath[0] = '\0';
        browserInitialized = true;
    }

    bd.mode = kSamplesBrowser;
    bd.selectionEnabled = false;
    bd.selectionList = nullptr;
    bd.maxFileNameLen = kMaxFileNameLen;
    bd.maxBrowserListLen = kMaxExplorerEntries;
    bd.fileNamesBuffer = namesPool;
    bd.fileNamesBufferSize = static_cast<int>(kFileNamesPoolBytes);
    bd.defaultPath = "";
    bd.customExtension = "wav;pti";
    bd.packageMarkerFile = nullptr;
    bd.browserList = explorerNames;

    memset(fileSelectionTab, 0, kFileSelectionBytes);
}

void cSampleImporter::refreshExplorerList(bool preserveCursor)
{
    FileSystem* fs = newFileManager.getFileSystem();
    if (fs == nullptr)
    {
        locationExplorerCount = 0;
        selectedFile = 0;
        return;
    }

    FileBrowserData& bd = browserData();

    if (bd.currentPath[0] != '\0' && !fs->exists(bd.currentPath))
    {
        bd.currentPath[0] = '\0';
        selectedFile = 0;
        preserveCursor = false;
    }

    uint16_t prevSelected = selectedFile;
    bd.browserListPosition = preserveCursor ? prevSelected : 0;
    fileBrowser.start(fs, &bd);

    locationExplorerCount = static_cast<uint16_t>(bd.browserListLength);
    if (locationExplorerCount == 0)
    {
        selectedFile = 0;
    }
    else if (preserveCursor)
    {
        selectedFile =
          static_cast<uint16_t>(clamp<int>(prevSelected, 0, locationExplorerCount - 1));
    }
    else
    {
        selectedFile =
          static_cast<uint16_t>(clamp<int>(bd.browserListPosition, 0, locationExplorerCount - 1));
    }
    bd.browserListPosition = selectedFile;

    dirGeneration++;
    memUsageCacheFileIdx = 0xFFFF;
}

void cSampleImporter::start(uint32_t options)
{
    moduleRefresh = 1;

    // Tracker Cycles: the bank and the slot of the instrument used last
    bank = tc::bankOf(banks::current());
    selectedSlot = tc::bankSlot(banks::current());

    // focus na wybranym insturmencie
    if (options & 0xff)
    {
        selectedFile = 0; // slabe takie ustawianie tu ale przy imporcie zaznaczenia zabezpiecza
                          // przed zlym zaznaczeniem powodujacym zawiech
        selectedPlace = 1;
        selectedSlot = (options & 0xff) - 1;

        if (selectedSlot >= kSampleInstrumentsCount)
            selectedSlot = 0;

        banks::setCurrent(idOf(selectedSlot));
    }

    interfaceGlobals.refreshFileExplorer = false;
    bindExplorerScratch();
    char wanted[16];
    const bool looking = banks::takeWanted(wanted, sizeof(wanted));
    if (looking)
    {
        openLibrary(wanted);
    }
    else
    {
        refreshExplorerList(true);
    }

    setSelect();
    showFilesTree();
    handleMemoryBar();

    listInstrumentSlots();
    showInstrumentsList();

    // ustawienie funkcji
    ip->setButtonObj(interfaceButtonParams, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonPerformance, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonFile, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonConfig, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonMaster, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSamplePlay, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSampleEdit, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSampleRec, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSampleLoad, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSong, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonPattern, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonGame, buttonPress, functSwitchModule);

    ip->setButtonObj(interfaceButtonMiniMenu, functMenu);
    ip->setButtonObj(interfaceButtonInstr, functBank);
    bankKeysShown = false;

    showDefaultScreen();
    setDefaultScreenFunct();

    beatSliceMessagePending = false;
    if (looking)
    {
        showLookingFor(wanted);
    }
    cancelSelect(listFiles);
    cancelSelect(listInstruments);

    updateSelection();
    resetInstrSel();
    setSelect();
}

// "Find kick..." in the code editor: the shared sounds on the card, the
// cursor on a file that would be called that, and an empty slot to put it in.
void cSampleImporter::openLibrary(const char* wanted)
{
    if (newFileManager.getFileSystem()->exists(kLibraryPath))
    {
        snprintf(browserData().currentPath, sizeof(browserData().currentPath), "%s", kLibraryPath);
    }
    refreshExplorerList(false);
    for (uint16_t row = 0; row < locationExplorerCount; row++)
    {
        char token[16];
        if (!isFileRow(row))
        {
            continue;
        }
        tc::sampleToken(explorerRowName(row), token, sizeof(token));
        if (strcasecmp(token, wanted) == 0)
        {
            selectedFile = row;
            browserData().browserListPosition = row;
            break;
        }
    }
    selectedPlace = 0;
    bank = banks::pageBank();
    selectedSlot = getFirstEmptyInstrumentSlot().value_or(0);
    banks::setCurrent(idOf(selectedSlot));
}

void cSampleImporter::showLookingFor(const char* wanted)
{
    snprintf(beatSliceMessage, sizeof(beatSliceMessage), "Looking for %s", wanted);
    messageLine2[0] = '\0';
    if (strcmp(browserData().currentPath, kLibraryPath) != 0)
    {
        snprintf(messageLine2, sizeof(messageLine2), "(no %s folder on the card)", kLibraryPath);
    }
    beatSliceMessagePending = true;
    beatSliceMessageDelay = 0;
}

void cSampleImporter::stop()
{

    mtPopups.hideInfoPopup();

    stopPlayingAll();

    explorerList.numberedRowsCount = 0;
    fileOrderPaths = nullptr;
    filesMarked = false;
    selectionLength[listFiles] = 0;
    explorerNames = nullptr;
    fileSelectionTab = nullptr;
    explorerList.data = nullptr;
    explorerList.selectTab = nullptr;

    moduleRefresh = 0;
}

void cSampleImporter::setDefaultScreenFunct()
{
    // funkcje
    ip->setPotObj(interfacePot0, functEncoder);

    ip->clearButtonsRange(interfaceButton0, interfaceButton7);

    ip->setButtonObj(interfaceButtonPlay, buttonPress, functPlayAction);

    ip->setButtonObj(interfaceButtonLeft, buttonPress, functLeft);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functRight);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functUp);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functDown);

    ip->setButtonObj(interfaceButtonDelete, functDelete);

    ip->setButtonObj(interfaceButtonShift, functShift);

    ip->setButtonObj(interfaceButtonInsert, buttonPress, functEnter);

    ip->setButtonObj(interfaceButtonCopy, buttonPress, functCopyPaste);
    //	ip->setButtonObj(interfaceButtonPaste, buttonPress, functPaste);

    // ip->setButtonObj(interfaceButton0, buttonPress, functChangeFolder);
    // ip->setButtonObj(interfaceButton1, buttonPress, functChangeFolder);

    ip->setButtonObj(interfaceButton0, buttonPress, functEnter);
    ip->setButtonObj(interfaceButton1, buttonPress, functInstrumentAddNext); // 3
    commonPreviewButton = interfaceButton2;
    ip->setButtonObj(commonPreviewButton, functPreviewFile);      // 4
    ip->setButtonObj(interfaceButton3, buttonPress, functRenameOrSelect); // 2
    ip->setButtonObj(interfaceButton4, buttonPress, functInstrumentImport);
    ip->setButtonObj(interfaceButton5, buttonPress, functDeleteUnused);
    ip->setButtonObj(interfaceButton6, functSelectPreviewVolume);
    ip->setButtonObj(interfaceButton7, buttonPress, functMemoryModeOrToggle);

    // ip->setButtonObj(interfaceButton4, buttonPress, functChangeInstrument);
    // ip->setButtonObj(interfaceButton5, buttonPress, functInstrumentDelete);

    // ip->setButtonObj(interfaceButton6, buttonPress, functChangeInstrument);
    // ip->setButtonObj(interfaceButton7, buttonPress, functChangeInstrument);

    ip->setButtonObj(interfaceButtonMiniMiddle, functMiniMiddle);

    ip->setPadsGlobal(functPads);
}

//==============================================================================================================

static void instrumentAdd(bool addNext)
{
    if (!SI->hasFilesToImport())
    {
        return;
    }

    SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

    uint16_t filesCount = SI->selectionLength[listFiles] > 0 ? SI->selectionLength[listFiles] : 1;
    uint16_t replaceStart = static_cast<uint16_t>(SI->getSelectionStart(listInstruments));
    uint16_t replaceEnd = replaceStart + filesCount - 1;

    if (replaceEnd >= kSampleInstrumentsCount)
    {
        mtPopups.show(0, "Too many samples selected");
        return;
    }

    uint8_t instrToReplaceCount = 0;
    for (uint8_t i = replaceStart; i <= replaceEnd; i++)
    {
        if (SI->isSound(i))
        {
            instrToReplaceCount++;
        }
    }

    if (instrToReplaceCount > 0)
    {
        SI->replaceSource = 0;
        if (instrToReplaceCount > 1)
            SI->firstLineReplaceInfoPopup =
              SI->firstLineReplacePopupOptions
                [cSampleImporter::moreThanOneInstrumentInfoPupupFirstLineText];
        else
            SI->firstLineReplaceInfoPopup =
              SI->firstLineReplacePopupOptions
                [cSampleImporter::oneInstrumentInfoPupupFirstLineText];
        SI->setReplaceInstrumentHandlerFunctions();
        SI->showInfoPopupReplaceInstrument();
        SI->addNextOperationWantReplaceInstrument = addNext;
    }
    else
    {
        if (SI->hasFilesToImport())
        {
            SI->sampleType = mtSampleTypeWaveFile;
            SI->addNextFlag = addNext;
            SI->importSamples();
        }
    }
}

static void functInstrumentAdd()
{
    instrumentAdd(false);
}

static void functInstrumentAddNext()
{
    instrumentAdd(true);
}

static void functDelete(uint8_t state)
{
    if (SI->keyboardManager.getState())
    {
        functDeleteBackspace(state);
    }
    else if (SI->selectedPlace == 2 && state == buttonPress)
    {
        SI->setDefaultPreviewVolume();
    }
    else
    {
        if (state == buttonPress)
        {
            functInstrumentDelete();
        }
    }
}

static void functInstrumentDelete()
{
    if (SI->selectedPlace != 1)
    {
        return;
    }

    SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

    uint8_t deleteStart = SI->getSelectionStart(listInstruments);
    uint8_t deleteEnd = SI->getSelectionEnd(listInstruments);

    if (deleteStart >= kSampleInstrumentsCount || deleteEnd >= kSampleInstrumentsCount ||
        deleteEnd < deleteStart)
    {
        return;
    }

    uint8_t instrToDeleteCount = 0;
    for (uint8_t i = deleteStart; i <= deleteEnd; i++)
    {
        if (SI->isSound(i))
        {
            instrToDeleteCount++;
        }
    }

    if (instrToDeleteCount > 0)
    {
        if (instrToDeleteCount > 1)
            SI->firstLineDeleteInfoPopup =
              SI->firstLineDeletePopupOptions
                [cSampleImporter::moreThanOneInstrumentInfoPupupFirstLineText];
        else
            SI->firstLineDeleteInfoPopup =
              SI->firstLineDeletePopupOptions[cSampleImporter::oneInstrumentInfoPupupFirstLineText];
        SI->warnUsed(deleteStart, deleteEnd);
        SI->setDeleteInstrumentHandlerFunctions();
        SI->showInfoPopupDeleteInstrument();
    }
}

//==============================================================================================================
//=======================================           IMPORT
//==========================================
//==============================================================================================================
void cSampleImporter::processPoints()
{
    points.pointsType = 0;

    // if(importStartPoint >= zoom.zoomStart && importStartPoint <= zoom.zoomEnd)
    //{
    points.startPoint = (importStartPoint * 600) / MAX_16BIT;
    //}
    // else points.startPoint = -1;

    // if(importEndPoint >= zoom.zoomStart && importEndPoint <= zoom.zoomEnd)
    //{
    points.endPoint = (importEndPoint * 600) / MAX_16BIT;
    //}
    // else points.endPoint = -1;
}

static void functInstrumentImport()
{
    if (SI->canImportBeatSlices())
    {
        functImportBeatSlices();
        return;
    }

    if (SI->getImportFileName() == nullptr || hasFileExtension(SI->getImportFileName(), "pti"))
    {
        return;
    }
    // The import screen works with the file under the cursor.
    if (SI->filesMarked && !SI->openFolderOfFirstMark())
    {
        return;
    }

    SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

    uint8_t instrToReplace = SI->selectedSlot;

    if (instrToReplace < kSampleInstrumentsCount && SI->isSound(instrToReplace))
    {
        SI->replaceSource = 1;
        SI->firstLineReplaceInfoPopup =
          SI->firstLineReplacePopupOptions[cSampleImporter::oneInstrumentInfoPupupFirstLineText];
        SI->setReplaceInstrumentHandlerFunctions();
        SI->showInfoPopupReplaceInstrument();

        return;
    }

    functImportAndReplaceInstrumentConfirm();
}

static void functImportBeatSlices()
{
    SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

    if (SI->isSound(SI->selectedSlot))
    {
        SI->replaceSource = 2;
        SI->firstLineReplaceInfoPopup =
          SI->firstLineReplacePopupOptions[cSampleImporter::oneInstrumentInfoPupupFirstLineText];
        SI->setReplaceInstrumentHandlerFunctions();
        SI->showInfoPopupReplaceInstrument();
        return;
    }

    SI->importBeatSlices();
}

static void functReplaceWithBeatSlicesConfirm()
{
    SI->clearInfoPopupHandlerFunctions();
    SI->hideInfoPopup();

    SI->importBeatSlices();
}

static void functImportAndReplaceInstrumentConfirm()
{
    SI->clearInfoPopupHandlerFunctions();
    mtPopups.hideInfoPopup();

    SI->lowerData.clear();
    SI->upperData.clear();

    SI->lowerData.push_back(SI->spectrum[0].lowerData);
    SI->upperData.push_back(SI->spectrum[0].upperData);

#ifdef TRACKER_MINI
    SI->lowerData.push_back(SI->spectrum[1].lowerData);
    SI->upperData.push_back(SI->spectrum[1].upperData);
#endif

    char filePath[PATCH_SIZE];
    if (!SI->buildEntryPath(
          static_cast<uint16_t>(SI->getSelectionStart(listFiles)), filePath, sizeof(filePath)))
    {
        return;
    }

    bool result = newFileManager.drawSampleWaveform(filePath, SI->lowerData, SI->upperData);

    if (result)
    {
        SI->ip->blockAllInputs();
    }
}

void cSampleImporter::setImportFuncts()
{
    ip->setButtonObj(interfaceButton0, functImportPreview);
    ip->setButtonObj(interfaceButton1, buttonPress, functImportStart);
    ip->setButtonObj(interfaceButton2, buttonPress, functImportEnd);

    ip->setButtonObj(interfaceButton4, buttonPress, functImportStreamApply);
    ip->setButtonObj(interfaceButton5, buttonPress, functImportCancel);
    ip->setButtonObj(interfaceButton6, buttonPress, functImportLoFiApply);
    ip->setButtonObj(interfaceButton7, buttonPress, functImportApply);

    ip->setButtonObj(interfaceButtonMiniMiddle, functImportPreview);

    ip->clearButton(interfaceButton3);

    // ip->clearButton(interfaceButtonPlay);
    ip->clearButton(interfaceButtonRec);
    ip->clearButton(interfaceButtonInsert);
    ip->clearButton(interfaceButtonCopy);
    ip->clearButton(interfaceButtonShift);
    ip->clearButton(interfaceButtonDelete);

    ip->clearButton(interfaceButtonUp);
    ip->clearButton(interfaceButtonLeft);
    ip->clearButton(interfaceButtonDown);
    ip->clearButton(interfaceButtonRight);

    ip->setPotObj(interfacePot0, functImportEncoder);
}

static void functImportCancel()
{
    SI->stopPreviewRefresh();

    SI->showFileList();

    SI->listInstrumentSlots();
    SI->showInstrumentsList();

    SI->handleMemoryBar();

    SI->activateLabelsBorder();

    SI->showDefaultScreen();
    SI->setDefaultScreenFunct();
}

static void functImportLoFiApply()
{
    if (!SI->calcImportIsEnoughMemoryLoFi())
    {
        return;
    }

    functImportCancel();

    SI->ip->blockAllInputs();

    SI->importPartOfSampleWithDelay();

    SI->importIsLoFi = 1;
    SI->importForceStream = 0;
}

static void functImportApply()
{
    if (!SI->calcImportIsEnoughMemoryNormal())
    {
        return;
    }

    functImportCancel();

    SI->ip->blockAllInputs();

    SI->importPartOfSampleWithDelay();

    SI->importIsLoFi = 0;
    SI->importForceStream = 0;
}

static void functImportStreamApply()
{
    if (!SI->calcImportIsEnoughMemoryStream())
    {
        return;
    }

    functImportCancel();

    SI->ip->blockAllInputs();

    SI->importPartOfSampleWithDelay();

    SI->importIsLoFi = 0;
    SI->importForceStream = 1;
}

void cSampleImporter::importPartOfSample()
{
    uint16_t selStart = static_cast<uint16_t>(getSelectionStart(listFiles));

    FileManagerOperation::SampleLoadMode loadMode =
      importForceStream ? FileManagerOperation::SampleLoadMode::kStream
                        : static_cast<FileManagerOperation::SampleLoadMode>(sampleLoadMode);

    bool result = newFileManager.importSamplesToProject(browserData().currentPath,
                                                        explorerNames,
                                                        selStart,
                                                        selStart,
                                                        idOf(selectedSlot),
                                                        importStartPoint,
                                                        importEndPoint,
                                                        importIsLoFi == 1,
                                                        loadMode);

    if (result)
    {
        SI->ip->blockAllInputs();
    }
    else
    {
        SI->ip->unblockAllInputs();
    }
}

// opoznienie przetwarzania importu eliminujace laga
void cSampleImporter::importPartOfSampleWithDelay()
{
    // wykozytanie istniejacego obiektu elapsedMillis
    refreshPlayProgressValue = 0;
    importWithDelay = true;
}

static void functImportPreview(uint8_t state)
{
    static uint8_t lastState = buttonRelease;

    if (state == lastState)
    {
        return;
    }

    lastState = state;
    // Hold is set to button function with Press state . We have to handle it by rejecting
    // repetitive states if we don't want hold.

    if (state == 0)
    {
        SI->stopPreviewRefresh();
        SI->stopPlaying(0, 0, 0);
    }
    else if (state == 1)
    {
        SI->startPreviewRefresh();
        SI->playSelectedSdFile(SI->importStartPoint, SI->importEndPoint);
    }
}

static void functImportStart()
{
    SI->selectedImportPlace = 1;
    SI->points.selected = 1;
    SI->refreshPoints = 1;
}

static void functImportEnd()
{
    SI->selectedImportPlace = 2;
    SI->points.selected = 8;
    SI->refreshPoints = 1;
}

static void functImportEncoder(int16_t value)
{
    switch (SI->selectedImportPlace)
    {
        case 0: break;
        case 1: SI->modImportStartPoint(value); break;
        case 2: SI->modImportEndPoint(value); break;
    }
}

void cSampleImporter::modImportStartPoint(int16_t value)
{
    // obliczenie kroku przesuniecia w zaleznosci od ilosci widzianych probek na wyswietlaczu
    uint16_t move_step = MAX_16BIT / 600;
    value = value * move_step;

    if (SI->importStartPoint + value < SAMPLE_POINT_POS_MIN)
        SI->importStartPoint = 0;
    else if (SI->importStartPoint + value > SAMPLE_POINT_POS_MAX)
        SI->importStartPoint = SAMPLE_POINT_POS_MAX;
    else
        SI->importStartPoint += value;

    if (SI->importStartPoint >= SI->importEndPoint)
    {
        SI->importStartPoint = SI->importEndPoint - 2;
    }

    SI->refreshPoints = 1;
    showImportApplyButtonStyle();
    SI->showImportStartPointValue();
}

void cSampleImporter::modImportEndPoint(int16_t value)
{
    uint16_t move_step = MAX_16BIT / 600;
    value = value * move_step;

    if (SI->importEndPoint + value < SAMPLE_POINT_POS_MIN)
        SI->importEndPoint = 0;
    else if (SI->importEndPoint + value > SAMPLE_POINT_POS_MAX)
        SI->importEndPoint = SAMPLE_POINT_POS_MAX;
    else
        SI->importEndPoint += value;

    if (SI->importEndPoint <= SI->importStartPoint)
    {
        SI->importEndPoint = SI->importStartPoint + 2;
    }

    SI->refreshPoints = 1;
    showImportApplyButtonStyle();
    SI->showImportEndPointValue();
}

void cSampleImporter::calcPlayProgressValue()
{
    float recTimeValue = importSampleSamplesCount / 44100.0;
    float actualPreviewTimeValue = playProgresValueTim / 1000.0;
    float startPointTimeValue = (recTimeValue * importPreviewStartPoint) / MAX_16BIT;

    if (actualPreviewTimeValue > recTimeValue)
        actualPreviewTimeValue = 0;

    playProgressValue = ((startPointTimeValue + actualPreviewTimeValue) / recTimeValue) * MAX_16BIT;

    playProgressInSpectrum = (600 * playProgressValue) / MAX_16BIT;
}

void cSampleImporter::startPreviewRefresh()
{
    importPreviewStartPoint = importStartPoint;
    importPreviewEndPoint = importEndPoint;

    refreshProgressCalc = 1;
    playProgresValueTim = 0;
    display.setClearRefreshFlag(progressCursor);
}

void cSampleImporter::stopPreviewRefresh()
{
    refreshProgressCalc = 0;
    hideImportPreview();
}

void cSampleImporter::calcImportFreeMem()
{
    // everything that isn't playing or on the page can make room
    const uint32_t stays = banks::staysBytes(banks::slotOf(idOf(selectedSlot)));
    importMemoryFree = mtProject.max_memory > stays ? mtProject.max_memory - stays : 0;
}

bool cSampleImporter::calcImportIsEnoughMemoryNormal()
{
    constexpr uint32_t kSafetyMarginBytes = 10000;
    if (importMemoryFree <= kSafetyMarginBytes)
    {
        return false;
    }

    float sampleStartPoint = ((float)importSampleSamplesCount / MAX_16BIT) * importStartPoint;
    float sampleEndPoint = ((float)importSampleSamplesCount / MAX_16BIT) * importEndPoint;
    bool isStereo = (lowerData.size() >= 2 &&
                     newFileManager.getSampleMode() == FileManagerOperation::kLeftAndRight);
    uint32_t bytesPerFrame = isStereo ? 4u : 2u;

    return ((sampleEndPoint - sampleStartPoint) * bytesPerFrame) <
           (float)(importMemoryFree - kSafetyMarginBytes); // 10000B mniej dla bezpieczenstwa
}

bool cSampleImporter::calcImportIsEnoughMemoryLoFi()
{
    constexpr uint32_t kSafetyMarginBytes = 10000;
    if (importMemoryFree <= kSafetyMarginBytes)
    {
        return false;
    }

    float sampleStartPoint = ((float)importSampleSamplesCount / MAX_16BIT) * importStartPoint;
    float sampleEndPoint = ((float)importSampleSamplesCount / MAX_16BIT) * importEndPoint;
    bool isStereo = (lowerData.size() >= 2 &&
                     newFileManager.getSampleMode() == FileManagerOperation::kLeftAndRight);
    uint32_t bytesPerSourceFrame = isStereo ? 2u : 1u;

    return ((sampleEndPoint - sampleStartPoint) * bytesPerSourceFrame) <
           (float)(importMemoryFree - kSafetyMarginBytes); // 10000B mniej dla bezpieczenstwa
}

bool cSampleImporter::calcImportIsEnoughMemoryStream()
{
    float sampleStartPoint = ((float)importSampleSamplesCount / MAX_16BIT) * importStartPoint;
    float sampleEndPoint = ((float)importSampleSamplesCount / MAX_16BIT) * importEndPoint;
    float frames = sampleEndPoint - sampleStartPoint;
    if (frames <= (float)kStreamPreCacheFrames)
    {
        return false;
    }
    bool isStereo = (lowerData.size() >= 2 &&
                     newFileManager.getSampleMode() == FileManagerOperation::kLeftAndRight);
    uint32_t preCacheBytes = kStreamPreCacheFrames * (isStereo ? 4u : 2u);
    return (preCacheBytes + 10000u) < importMemoryFree;
}
//==============================================================================================================
//==============================================================================================================
//==============================================================================================================

static void functEncoder(int16_t value)
{
    if (SI->keyboardManager.getState())
    {
#ifdef TRACKER_MINI
        SI->keyboardManager.confirmKey();
#endif
        return;
    }

    switch (SI->selectedPlace)
    {
        case 0: SI->changeFileSelection(interfaceGlobals.invertValForList ? -value : value); break;
        case 1:
            SI->changeInstrumentSelection(interfaceGlobals.invertValForList ? -value : value);
            break;
        case 2: SI->changePreviewVolume(value); break;
        default: break;
    }
}

static void functEnter()
{
    switch (SI->selectedPlace)
    {
        case 0: SI->BrowseOrAdd(); break;
        case 1: SI->BrowseOrAdd(); break;
    }
}

static void functRename()
{
    if (SI->selectedPlace != 1)
    {
        return;
    }
    if (!SI->isSound(SI->selectedSlot))
    {
        return;
    }

    SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

    SI->keyboardManager.fillName(SI->soundAt(SI->selectedSlot).sample.file_name);
    SI->keyboardManager.activateKeyboard(SAMPLE_NAME_SIZE);

    SI->ip->clearButtonsRange(interfaceButton0, interfaceButton7);

    SI->ip->setButtonObj(interfaceButtonInsert, buttonPress, functConfirmKey);
    SI->ip->setButtonObj(interfaceButton0, buttonPress, functConfirmKey);
    SI->ip->setButtonObj(interfaceButton1, buttonPress, functAutoNameRename);
    SI->ip->setButtonObj(interfaceButton6, buttonPress, functCancelRename);
    SI->ip->setButtonObj(interfaceButton7, buttonPress, functConfirmRename);

    SI->showRenameKeyboard();
}

static void functRenameOrSelect()
{
    if (SI->selectedPlace == 0)
    {
        SI->toggleFileMark();
    }
    else
    {
        functRename();
    }
}

static void functConfirmRename()
{
    char* const localName = SI->keyboardManager.getName();
    uint8_t length = strlen(localName);
    if (length >= 1)
    {
        uint8_t allow = 0;

        for (uint8_t i = 0; i < length; i++)
        {
            // sprawdza czy zawiera jakikolwiek logiczny znak(nie spacje)
            if (localName[i] != ' ')
            {
                allow = 1;
                break;
            }
        }

        if (allow)
        {
            banks::rename(SI->idOf(SI->selectedSlot), localName);

            SI->showFileList();

            SI->listInstrumentSlots();
            SI->showInstrumentsList();

            SI->handleMemoryBar();

            SI->activateLabelsBorder();

            SI->setDefaultScreenFunct();
            SI->showDefaultScreen();

            // SI->displayDelete(SI->selectedPlace);

            //	fileManager.setInstrumentChangeFlag(mtProject.values.lastUsedInstrument);

            SI->keyboardManager.deactivateKeyboard();
        }
    }
}

static void functCancelRename()
{
    SI->showFileList();

    SI->listInstrumentSlots();
    SI->showInstrumentsList();

    SI->handleMemoryBar();

    SI->activateLabelsBorder();
    SI->keyboardManager.deactivateKeyboard();

    SI->setDefaultScreenFunct();
    SI->showDefaultScreen();

    // SI->displayDelete(SI->selectedPlace);
}

static void functDeleteUnused()
{
    if (SI->selectionLength[listFiles] > 0)
    {
        SI->clearFileSelection();
        return;
    }

    if (SI->selectedPlace != 1)
    {
        return;
    }

    SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

    SI->firstLineDeleteInfoPopup = SI->firstLineDeleteUnusedPopupOptions;
    SI->setDeleteUnusedInstrumentsHandlerFunctions();
    SI->showInfoPopupDeleteInstrument();
}

static void functAutoNameRename()
{
    SI->keyboardManager.setRandomName();
}

static void functCopyPaste()
{
    if (SI->keyboardManager.getState())
    {
        return;
    }

    SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

    if (SI->buttons->isButtonPressed(interfaceButtonShift))
    {
        SI->pasteInstruments();
    }
    else
    {
        SI->copyInstruments();
    }
}

void cSampleImporter::copyInstruments()
{
    if (SI->selectedPlace == 1)
    {
        SI->instrCopyStart = SI->idOf(SI->getSelectionStart(listInstruments));
        SI->copyElementsCount =
          SI->selectionLength[listInstruments] > 0 ? SI->selectionLength[listInstruments] : 1;
    }
}

void cSampleImporter::pasteInstruments()
{
    // One at a time (update() starts the next one), from the end that isn't written over.
    const int dest = idOf(selectedSlot);
    if (!copyElementsCount || instrCopyStart == dest || !getActiveInstrInSelection())
    {
        return;
    }
    copyElementsCount = std::min<int>(copyElementsCount, kSampleInstrumentsCount - selectedSlot);
    pasteStart = dest;
    pasteLeft = copyElementsCount;
    if (pasteNext())
    {
        SI->ip->blockAllInputs();
    }
}

bool cSampleImporter::pasteNext()
{
    while (pasteLeft > 0)
    {
        const int i = pasteStart > instrCopyStart ? pasteLeft - 1 : copyElementsCount - pasteLeft;
        pasteLeft--;
        if (banks::active(instrCopyStart + i) &&
            newFileManager.copyInstrument(instrCopyStart + i, pasteStart + i))
        {
            return true;
        }
    }
    return false;
}

static void functShift(uint8_t state)
{
    if (SI->keyboardManager.getState() == 1)
    {
        if (state == 1)
        {
            functConfirmKey();
        }
        return;
    }

    // select
    if (state == buttonPress)
    {
        // cancelAnotherSelect();

        SI->selectionActive[SI->selectedPlace] = 1;
        SI->showAddOrEnter(true);

        //		if(SI->currSelectPlace != SI->selectedPlace)
        //		{
        //			if(SI->selectedPlace == 1)
        //			{
        //				SI->cancelSelect(listFiles);
        //			}
        //			else
        //			{
        //				SI->cancelSelect(listInstruments);
        //			}
        //
        //			SI->currSelectPlace = SI->selectedPlace;
        //			SI->selectionLength[SI->selectedPlace] = 1;
        //		}

        //		if(SI->selectedPlace == 0)
        //		{
        //			if(SI->explorerNames != nullptr && *SI->explorerNames[SI->selectedFile] != '/')
        //			{
        //				SI->selectionTab[SI->selectedPlace][SI->selectedFile] = 1;
        //			}
        //		}
        //		else
        //		{
        //			SI->selectionActive[SI->selectedPlace] = 1;
        //			SI->selectionTab[SI->selectedPlace][SI->selectedSlot] = 1;
        //		}

        //		SI->updateSelection();
    }
    else if (state == buttonRelease)
    {
        SI->selectionActive[SI->selectedPlace] = 0;
        SI->showAddOrEnter(false);
    }
}

static void functLeft()
{
    if (SI->keyboardManager.getState())
    {
        SI->keyboardManager.makeMove('a');
        return;
    }

    SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

    if (SI->selectedPlace == 1)
    {
        SI->selectedPlace = 0;
        SI->handleMemoryBar();
        SI->resetInstrSel();

        // clear instrument list selection
        memset(SI->instrumentSelectionTab, 0, sizeof(SI->instrumentSelectionTab));
        SI->selectionLength[listInstruments] = 0;
    }
    else if (SI->selectedPlace == 0)
    {
        SI->rewindListToBeggining();
        if (!SI->filesMarked)
        {
            SI->cancelSelect(listFiles);
        }
        SI->handleMemoryBar();
    }
    else if (SI->selectedPlace == 2)
    {
        SI->selectedPlace = 1;
    }

    SI->refreshActionButtons();
    SI->activateLabelsBorder();
}

static void functRight()
{
    if (SI->keyboardManager.getState())
    {
        SI->keyboardManager.makeMove('d');
        return;
    }

    if (SI->selectedPlace == 2)
    {
        return;
    }

    SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

    if (SI->selectedPlace == 0)
    {
        SI->selectedPlace = 1;
        //        memset(&SI->selectionTab[listFiles][0], 0, SI->maxListLength);
        //        SI->selectionLength[listFiles] = 0;
    }
    else if (SI->selectedPlace == 1)
    {
        SI->selectedPlace = 2;
        SI->selectedPlaceBeforePreviewVolume = 1;
    }

    SI->refreshActionButtons();
    SI->activateLabelsBorder();
}

static void functUp()
{
    if (SI->keyboardManager.getState())
    {
        SI->keyboardManager.makeMove('w');
        return;
    }

    switch (SI->selectedPlace)
    {
        case 0: SI->changeFileSelection(-1); break;
        case 1: SI->changeInstrumentSelection(-1); break;
        case 2: SI->changePreviewVolume(1); break;
        default: SI->stopPlayingAll();
    }
}

static void functDown()
{
    if (SI->keyboardManager.getState())
    {
        SI->keyboardManager.makeMove('s');
        return;
    }

    switch (SI->selectedPlace)
    {
        case 0: SI->changeFileSelection(1); break;
        case 1: SI->changeInstrumentSelection(1); break;
        case 2: SI->changePreviewVolume(-1); break;
        default: SI->stopPlayingAll();
    }
}

static void functPlayAction()
{
    // Tracker Cycles: Play on this screen does nothing; it used to stop the
    // sequencer, which hushed every Tidal pattern (user 2026-11-27). The
    // Tidal editor's Play / Shift+Play evaluate and silence.
}

static void functSwitchModule(uint8_t button)
{
    SI->eventFunct(eventSwitchModule, SI, &button, 0);
}

//======================================================================================================================
/*uint8_t cSampleImporter::changeFolderSelection(int16_t value)
{
    if(selectedFolder+value < 0) selectedFolder = 0;
    else if(selectedFolder+value > locationFolderCount-1) selectedFolder = locationFolderCount-1;
    else  selectedFolder += value;

    AddEnterOrRename();

    display.setControlValue(folderListControl, selectedFolder);
    display.refreshControl(folderListControl);

    return 1;
}*/

uint8_t cSampleImporter::changeFileSelection(int16_t value)
{
    // An empty list has no entry to move to; the clamp below would wrap around.
    if (locationExplorerCount == 0 || fileSelectionTab == nullptr)
    {
        return 1;
    }

    value = clamp<int>(value, -5, 5);

    if (filesMarked)
    {
        const uint16_t target =
          static_cast<uint16_t>(clamp<int>(selectedFile + value, 0, locationExplorerCount - 1));

        if (selectionActive[selectedPlace])
        {
            // Shift marks the files the cursor passes.
            const int direction = target < selectedFile ? -1 : 1;
            bool isRoom = markFile(selectedFile);
            while (isRoom && selectedFile != target)
            {
                selectedFile += direction;
                isRoom = markFile(selectedFile);
            }
            updateFileOrder();
            showAddOrEnter(true);
        }
        selectedFile = target;
        renameColorControl();
    }
    else if (selectionActive[selectedPlace])
    {
        if (fileSelectionTab[selectedFile] != 1 && checkIfValidSelection(selectedFile))
        {
            fileSelectionTab[selectedFile] = 1;
            selectionLength[listFiles]++;
        }
        selectedFile = handleSelecting(selectedFile, locationExplorerCount, value, 1);
        setFileOrderFromList();
        updateSelection();
        showAddOrEnter(buttons->isButtonPressed(interfaceButtonShift));
    }
    else
    {
        selectedFile =
          static_cast<uint16_t>(clamp<int>(selectedFile + value, 0, locationExplorerCount - 1));
        memset(fileSelectionTab, 0, locationExplorerCount);
        SI->selectionLength[listFiles] = 0;
        updateFileOrder();
    }

    browserData().browserListPosition = selectedFile;
    display.setControlValue(explorerListControl, selectedFile);
    display.refreshControl(explorerListControl);

    refreshGuiAfterDelay();

    if (SI->buttons->isButtonPressed(commonPreviewButton))
    {
        SI->playSelectedSdFile(0, MAX_16BIT);
    }

    return 1;
}

uint8_t cSampleImporter::changeInstrumentSelection(int16_t value)
{
    value = clamp<int>(value, -5, 5);

    if (selectionActive[selectedPlace])
    {
        if (instrumentSelectionTab[selectedSlot] != 1)
        {
            instrumentSelectionTab[selectedSlot] = 1;
            selectionLength[listInstruments]++;
        }
        selectedSlot = static_cast<uint8_t>(
          handleSelecting(selectedSlot, kSampleInstrumentsCount, value, 0));
    }
    else
    {
        selectedSlot =
          static_cast<uint8_t>(clamp<int>(selectedSlot + value, 0, kSampleInstrumentsCount - 1));
        memset(instrumentSelectionTab, 0, sizeof(instrumentSelectionTab));
        selectionLength[listInstruments] = 0;
    }

    banks::setCurrent(idOf(selectedSlot));

    display.setControlValue(instrumentListControl, selectedSlot);
    display.refreshControl(instrumentListControl);

    refreshGuiAfterDelay();

    if (SI->buttons->isButtonPressed(commonPreviewButton))
    {
        SI->playSampleFromBank(INTERFACE_BUTTON_PREVIEW, buttonPress, -1);
    }

    return 1;
}

void cSampleImporter::changePreviewVolume(int16_t value)
{
    mtConfig.general.previewVolume = clamp((int)mtConfig.general.previewVolume + value,
                                           (int)PREVIEW_VOLUME_MIN,
                                           (int)PREVIEW_VOLUME_MAX);
    engine.setPreviewVolume(mtConfig.general.previewVolume);
    saveConfig();
    showPreviewVolume();
}

void cSampleImporter::setDefaultPreviewVolume()
{
    mtConfig.general.previewVolume = PREVIEW_VOLUME_DEFAULT;
    engine.setPreviewVolume(mtConfig.general.previewVolume);
    saveConfig();
    showPreviewVolume();
}

void cSampleImporter::refreshGuiAfterDelay()
{
    delayRefreshGUI = true;
    guiRefreshDelay = 0;
}

//======================================================================================================================

void cSampleImporter::refreshActionButtons()
{
    showAddOrEnter(buttons->isButtonPressed(interfaceButtonShift));

    renameColorControl();
    addNextColorControl();
    previewColorControl();
    importColorControl();
    deleteUnusedColorControl();
    updateMemoryButtonLabel();
}

void cSampleImporter::BrowseOrAdd()
{
    if (isFolderRow(selectedFile))
    {
        if (selectedPlace == 0)
        {
            SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

            const char* rowName = explorerRowName(selectedFile);
            if (rowName != nullptr && strcmp(rowName, "/..") != 0)
            {
                size_t curLen = strlen(browserData().currentPath);
                size_t addLen = strlen(rowName); // includes leading '/'
                if (curLen + addLen >= kMaxFilePathLen)
                {
                    return;
                }
            }

            browserData().browserListPosition = selectedFile;
            fileBrowser.browse();

            locationExplorerCount = static_cast<uint16_t>(browserData().browserListLength);
            selectedFile = (locationExplorerCount > 0)
                             ? static_cast<uint16_t>(clamp<int>(
                                 browserData().browserListPosition, 0, locationExplorerCount - 1))
                             : 0;
            browserData().browserListPosition = selectedFile;
            dirGeneration++;
            memUsageCacheFileIdx = 0xFFFF;

            if (filesMarked)
            {
                showMarksOfOpenFolder();
            }
            else
            {
                cancelSelect(listFiles);
            }
            setSelect();
            showFilesTree();
            handleMemoryBar();
            refreshActionButtons();
        }
    }
    else if (isFileRow(selectedFile))
    {
        if (SI->buttons->isButtonPressed(interfaceButtonShift) &&
            SI->selectionLength[listFiles] == 0)
        {
            auto firstEmptyInstrumentSlot = SI->getFirstEmptyInstrumentSlot();

            if (!firstEmptyInstrumentSlot)
            {
                mtPopups.show(0, "This bank is full");
                return;
            }

            SI->cancelSelect(listInstruments);
            SI->selectedSlot = *firstEmptyInstrumentSlot;
            banks::setCurrent(SI->idOf(SI->selectedSlot));
            SI->refreshInstrumentsList();
            SI->handleMemoryBar();
        }

        functInstrumentAdd();
    }
}

void cSampleImporter::importSamples()
{
    if (!fullMemoryFlag)
    {
        const uint16_t filesCount = collectFilesToImport();

        bool result = newFileManager.importSamplesToProject(
          getImportDirectory(),
          fileOrderNames,
          0,
          filesCount - 1,
          idOf(selectedSlot),
          0,
          MAX_16BIT,
          false,
          static_cast<FileManagerOperation::SampleLoadMode>(sampleLoadMode));
        addNextOffset = static_cast<uint8_t>(filesCount);

        if (result)
        {
            SI->ip->blockAllInputsExcept(interfaceButtonShift);
        }
    }
    else
    {
        mtPopups.show(0, "Not enough sample memory");
    }
}

// Marks the file under the cursor, or removes its mark. The files after it move up in the order.
void cSampleImporter::toggleFileMark()
{
    if (fileSelectionTab == nullptr || !isFileRow(selectedFile))
    {
        return;
    }

    const int order = getFileOrder(selectedFile);

    // Files selected with Shift are kept as marks.
    if (!filesMarked)
    {
        for (int i = 0; i < selectionLength[listFiles]; i++)
        {
            buildEntryPath(fileOrder[i], fileOrderPaths[i], PATCH_SIZE);
        }
        filesMarked = true;
    }

    if (order < 0)
    {
        markFile(selectedFile);
    }
    else
    {
        fileSelectionTab[selectedFile] = 0;
        selectionLength[listFiles]--;
        for (int i = order; i < selectionLength[listFiles]; i++)
        {
            fileOrder[i] = fileOrder[i + 1];
            memcpy(fileOrderPaths[i], fileOrderPaths[i + 1], PATCH_SIZE);
            fileOrderMemory[i] = fileOrderMemory[i + 1];
            fileOrderIsStereo[i] = fileOrderIsStereo[i + 1];
        }
        filesMarked = selectionLength[listFiles] > 0;
    }

    updateFileOrder();
    updateSelection();
    refreshActionButtons();
    refreshGuiAfterDelay();
}

// Returns false when there is no room for another file. Folders are passed over.
bool cSampleImporter::markFile(uint16_t row)
{
    if (!isFileRow(row) || getFileOrder(row) >= 0)
    {
        return true;
    }
    if (strlen(browserData().currentPath) + strlen(explorerRowName(row)) + 2 >= PATCH_SIZE)
    {
        mtPopups.show(0, "The file path is too long");
        return false;
    }
    if (selectionLength[listFiles] >= MAX_SELECT)
    {
        mtPopups.show(0, "Up to 48 files can be selected");
        return false;
    }

    const uint8_t order = selectionLength[listFiles]++;
    fileOrder[order] = row;
    buildEntryPath(row, fileOrderPaths[order], PATCH_SIZE);
    fileOrderMemory[order] = kFileMemoryUnknown;
    fileSelectionTab[row] = 1;
    return true;
}

int cSampleImporter::getFileOrder(uint16_t row) const
{
    for (int i = 0; i < selectionLength[listFiles]; i++)
    {
        if (fileOrder[i] == row)
        {
            return i;
        }
    }
    return -1;
}

void cSampleImporter::setFileOrderFromList()
{
    const uint16_t end = static_cast<uint16_t>(getSelectionEnd(listFiles));
    uint8_t count = 0;

    for (uint16_t row = getSelectionStart(listFiles); row <= end && count < MAX_SELECT; row++)
    {
        if (fileSelectionTab[row] == 1)
        {
            fileOrder[count] = row;
            fileOrderMemory[count] = kFileMemoryUnknown;
            count++;
        }
    }
    selectionLength[listFiles] = count;
    updateFileOrder();
}

void cSampleImporter::updateFileOrder()
{
    explorerList.numberedRows = fileOrder;
    explorerList.numberedRowsCount = selectionLength[listFiles];
}

// Returns the number of names in fileOrderNames.
uint16_t cSampleImporter::collectFilesToImport()
{
    if (selectionLength[listFiles] == 0)
    {
        fileOrderNames[0] = explorerNames[selectedFile];
        return 1;
    }

    for (uint8_t i = 0; i < selectionLength[listFiles]; i++)
    {
        fileOrderNames[i] = filesMarked ? fileOrderPaths[i] : explorerNames[fileOrder[i]];
    }
    return selectionLength[listFiles];
}

const char* cSampleImporter::getImportDirectory() const
{
    return filesMarked ? "" : browserData().currentPath;
}

bool cSampleImporter::hasFilesToImport() const
{
    return filesMarked || isFileRow(selectedFile);
}

const char* cSampleImporter::getImportFileName() const
{
    if (filesMarked)
    {
        return fileOrderPaths[0];
    }
    return isFileRow(selectedFile) ? explorerRowName(selectedFile) : nullptr;
}

// Is a marked file somewhere inside this folder? For "/..": somewhere outside the open folder.
bool cSampleImporter::hasMarksInside(uint16_t folderRow) const
{
    const char* const openPath = browserData().currentPath;
    const size_t openLen = strlen(openPath);
    const char* const folderName = explorerRowName(folderRow) + 1;
    const size_t folderLen = strlen(folderName);
    const bool isParent = strcmp(folderName, "..") == 0;

    for (int i = 0; i < selectionLength[listFiles]; i++)
    {
        const char* path = fileOrderPaths[i];
        const bool isInOpenFolder =
          openLen == 0 || (strncmp(path, openPath, openLen) == 0 && path[openLen] == '/');

        if (isParent)
        {
            if (!isInOpenFolder)
            {
                return true;
            }
        }
        else if (isInOpenFolder)
        {
            path += openLen > 0 ? openLen + 1 : 0;
            if (strncmp(path, folderName, folderLen) == 0 && path[folderLen] == '/')
            {
                return true;
            }
        }
    }
    return false;
}

// Finds the marked files in the list after another folder was opened.
void cSampleImporter::showMarksOfOpenFolder()
{
    // Names of the marked files that are in the open folder; the list can be long.
    const char* names[MAX_SELECT];
    const char* const openPath = browserData().currentPath;
    const size_t openLen = strlen(openPath);

    memset(fileSelectionTab, 0, kFileSelectionBytes);
    for (int i = 0; i < selectionLength[listFiles]; i++)
    {
        const char* const path = fileOrderPaths[i];
        const char* const slash = strrchr(path, '/');
        const size_t folderLen = slash != nullptr ? slash - path : 0;

        const bool isInOpenFolder = folderLen == openLen && strncmp(path, openPath, openLen) == 0;
        names[i] = !isInOpenFolder ? nullptr : (slash != nullptr ? slash + 1 : path);
        fileOrder[i] = kNoRow;
    }

    for (uint16_t row = 0; row < locationExplorerCount; row++)
    {
        if (isFolderRow(row))
        {
            fileSelectionTab[row] = hasMarksInside(row) ? kListRowStarred : 0;
            continue;
        }

        const char* const name = explorerRowName(row);
        for (int i = 0; i < selectionLength[listFiles]; i++)
        {
            if (names[i] != nullptr && strcmp(names[i], name) == 0)
            {
                fileOrder[i] = row;
                fileSelectionTab[row] = 1;
                break;
            }
        }
    }

    updateFileOrder();
    updateSelection();
}

// Moves the cursor to the first marked file.
bool cSampleImporter::openFolderOfFirstMark()
{
    if (fileOrder[0] == kNoRow)
    {
        char* const openPath = browserData().currentPath;
        snprintf(openPath, sizeof(browserData().currentPath), "%s", fileOrderPaths[0]);
        char* const slash = strrchr(openPath, '/');
        openPath[slash != nullptr ? slash - openPath : 0] = '\0';

        refreshExplorerList(false);
        showMarksOfOpenFolder();
        if (fileOrder[0] == kNoRow)
        {
            showFilesTree();
            return false;
        }
    }

    selectedFile = fileOrder[0];
    browserData().browserListPosition = selectedFile;
    showFilesTree();
    return true;
}

void cSampleImporter::clearFileSelection()
{
    cancelSelect(listFiles);
    handleMemoryBar();
    refreshActionButtons();
}

bool cSampleImporter::canImportBeatSlices() const
{
    return selectionLength[listFiles] > 1;
}

void cSampleImporter::importBeatSlices()
{
    addNextFlag = 0;
    isBeatSliceImport = newFileManager.importBeatSlicesToProject(
      getImportDirectory(), fileOrderNames, 0, collectFilesToImport() - 1, idOf(selectedSlot));

    if (isBeatSliceImport)
    {
        ip->blockAllInputsExcept(interfaceButtonShift);
    }
}

void cSampleImporter::showBeatSliceResult()
{
    const BeatSliceImport& import = newFileManager.getBeatSliceImport();
    const char* message = nullptr;

    switch (import.getResult())
    {
        case BeatSliceImport::Result::kOk:
            if (import.getSkippedFilesCount() == 0)
            {
                return;
            }
            snprintf(beatSliceMessage,
                     sizeof(beatSliceMessage),
                     "%d slices, %d files skipped",
                     import.getSliceCount(),
                     import.getSkippedFilesCount());
            break;
        case BeatSliceImport::Result::kNoUsableFiles: message = "No usable WAV files"; break;
        case BeatSliceImport::Result::kNotEnoughMemory: message = "Not enough sample memory"; break;
        case BeatSliceImport::Result::kReadError: message = "Can't read the samples"; break;
        case BeatSliceImport::Result::kSaveError: message = "Can't save the instrument"; break;
    }

    if (message != nullptr)
    {
        snprintf(beatSliceMessage, sizeof(beatSliceMessage), "%s", message);
    }
    beatSliceMessagePending = true;
    beatSliceMessageDelay = 0;
}

//==============================================================================================

void cSampleImporter::listInstrumentSlots()
{
    for (uint8_t i = 0; i < kSampleInstrumentsCount; i++)
    {
        const bool used = isSound(i);
        snprintf(&interfaceGlobals.intrumentsNames[i][0],
                 sizeof(interfaceGlobals.intrumentsNames[i]),
                 "%d.%s%s",
                 i + 1,
                 used && isStreamed(i) ? "[S] " : "",
                 used ? soundAt(i).sample.file_name : "");
        interfaceGlobals.ptrIntrumentsNames[i] = &interfaceGlobals.intrumentsNames[i][0];
    }
    listLoaded();
}

// The instruments whose audio is only on the card are drawn dim. True if the list changed.
bool cSampleImporter::listLoaded()
{
    bool changed = false;
    for (uint8_t i = 0; i < kSampleInstrumentsCount; i++)
    {
        const uint8_t dim = isSound(i) && !banks::loaded(idOf(i));
        changed |= dim != instrumentDimTab[i];
        instrumentDimTab[i] = dim;
    }
    shownVersion = banks::version();
    return changed;
}

int cSampleImporter::idOf(int slot) const
{
    return tc::soundId(bank, slot);
}

bool cSampleImporter::isSound(int slot) const
{
    return slot < kSampleInstrumentsCount && banks::active(idOf(slot));
}

const strInstrument& cSampleImporter::soundAt(int slot) const
{
    return banks::info(idOf(slot));
}

bool cSampleImporter::isStreamed(int slot) const
{
    const int id = idOf(slot);
    return banks::loaded(id) ? mtProject.sampleMemory[banks::slotOf(id)].isStreamed
                             : soundAt(slot).isStreamPreferred();
}

void cSampleImporter::showBank(int newBank)
{
    bank = newBank;
    banks::setCurrent(idOf(selectedSlot));
    cancelSelect(listInstruments);
    listInstrumentSlots();
    showInstrumentsList();
    showBankTitle();
    handleMemoryBar();
}

// The question before deleting says which pages use the sounds.
void cSampleImporter::warnUsed(uint8_t from, uint8_t to)
{
    for (int slot = from; slot <= to; slot++)
    {
        char pages[48];
        if (!isSound(slot) || !banks::pagesNaming(idOf(slot), pages, sizeof(pages)))
        {
            continue;
        }
        snprintf(usedOnPages, sizeof(usedOnPages), "%s is used on: %s", banks::name(idOf(slot)), pages);
        firstLineDeleteInfoPopup = usedOnPages;
        return;
    }
}

// A second sound with a name gets a number: the name is what the code calls it by.
void cSampleImporter::showNumberedName()
{
    char token[16];
    const int id = banks::takeNumbered(token, sizeof(token));
    const int other = id < 0 ? -1 : banks::find(token);
    if (other < 0 || !banks::active(id))
    {
        return;
    }
    snprintf(beatSliceMessage,
             sizeof(beatSliceMessage),
             "%s is in bank %c",
             token,
             tc::bankLetter(tc::bankOf(other)));
    snprintf(messageLine2, sizeof(messageLine2), "this one is %s", banks::name(id));
    beatSliceMessagePending = true;
    beatSliceMessageDelay = 0;
}

std::optional<uint8_t> cSampleImporter::getFirstEmptyInstrumentSlot()
{
    for (uint8_t i = 0; i < kSampleInstrumentsCount; i++)
    {
        if (!isSound(i))
        {
            return i;
        }
    }

    return std::nullopt;
}

void cSampleImporter::handleMemoryBar()
{

    if (checkIfValidSelection(selectedFile) || filesMarked)
    {
        calculateFileMemUsage();
    }
    else
    {
        currentSelectMemorySize = 0;
        fullMemoryFlag = 0;
    }

    calculateMemUsage();
    showMemoryUsage();
}

void cSampleImporter::calculateFileMemUsage()
{
    uint32_t tempSelectMemorySize = 0;
    uint32_t largest = 0; // the files are added one by one, so each has to fit alone
    uint8_t tempSelectionLength;

    auto estimateFileRamUsage = [this](uint32_t rawBytes, bool isStereo) -> uint32_t {
        uint32_t preCacheBytes = kStreamPreCacheFrames * (isStereo ? 4u : 2u);
        if (sampleLoadMode == enSampleLoadMode::kStream && rawBytes > preCacheBytes)
        {
            return preCacheBytes;
        }
        if (sampleLoadMode == enSampleLoadMode::kAuto && rawBytes >= kStreamThresholdBytes &&
            rawBytes > preCacheBytes)
        {
            return preCacheBytes;
        }
        return rawBytes;
    };

    if (selectionLength[listFiles] && (selectedPlace == 0 || filesMarked))
    {
        if (selectedSlot + selectionLength[listFiles] > kSampleInstrumentsCount)
        {
            tempSelectionLength =
              selectionLength[listFiles] -
              (selectedSlot + selectionLength[listFiles] - kSampleInstrumentsCount);
        }
        else
        {
            tempSelectionLength = selectionLength[listFiles];
        }

        // get file selection size
        for (uint16_t i = 0; i < tempSelectionLength; i++)
        {
            if (fileOrderMemory[i] == kFileMemoryUnknown)
            {
                fileOrderMemory[i] =
                  filesMarked ? newFileManager.getSampleFileMemoryUsage(fileOrderPaths[i],
                                                                        &fileOrderIsStereo[i])
                              : getEntryMemoryUsage(fileOrder[i], &fileOrderIsStereo[i]);
            }
            const uint32_t size = estimateFileRamUsage(fileOrderMemory[i], fileOrderIsStereo[i]);
            tempSelectMemorySize += size;
            largest = std::max(largest, size);
        }

        currentSelectMemorySize = tempSelectMemorySize;
    }
    else
    {
        bool entryStereo = false;
        uint32_t rawBytes = getEntryMemoryUsage(selectedFile, &entryStereo);
        largest = estimateFileRamUsage(rawBytes, entryStereo);
        currentSelectMemorySize = largest;
    }
    fullMemoryFlag =
      largest > 0 && banks::staysBytes(banks::slotOf(idOf(selectedSlot))) + largest > mtProject.max_memory;
}

// White: what plays and what the page names. Grey: loaded, but it can make room. The rest: the
// files to add.
void cSampleImporter::calculateMemUsage()
{
    const auto percent = [](uint32_t bytes)
    { return (int)std::min<uint64_t>(100, (uint64_t)bytes * 100 / mtProject.max_memory); };
    const uint32_t stays = banks::staysBytes();

    memoryUsage = percent(stays);
    memoryUsageAdd.loaded = percent(mtProject.used_memory);
    memoryUsageAdd.value = percent(stays + currentSelectMemorySize);
}

/*void cSampleImporter::calculateCurrentSelectMemorySize()
{
//	if(!isWavFile(&locationFileList[selectedFile][0])) return;

    char file_path[255];

    strcpy(file_path, actualPath);
    if(dirLevel > 0)strcat(file_path, "/");
    strcat(file_path, &locationExplorerList[selectedFile][0]);

    currentSelectMemorySize = 2* fileManager.samplesLoader.waveLoader.getInfoAboutWave(file_path);
    if(isSound(selectedSlot)) currentSelectMemorySize -=
2*mtProject.instrument[selectedSlot].sample.length;
}*/

void cSampleImporter::calculateLoadProgress()
{
    // loadProgress = fileManager.samplesLoader.getCurrentProgress();//todo
}

void cSampleImporter::calculateCopyingProgress()
{
    // copyingProgress = fileManager.samplesImporter.getProgress();///todo
}

//==============================================================================================
void cSampleImporter::playSelectedSdFile(uint16_t from, uint16_t to)
{

    //	if(sequencer.getSeqState() != Sequencer::SEQ_STATE_STOP)
    //	{
    //		showStopPatternPopup();
    //		setStopPatternFunction();
    //		stopPatternAction = enStopPatternAction::previewSD;
    //		return;
    //	}

    stopPlayingAll();

    char filePath[PATCH_SIZE];
    if (!buildEntryPath(selectedFile, filePath, sizeof(filePath)))
    {
        return;
    }

    if (newFileManager.previevSamplefromSD(filePath, from, to))
    {
        //		ip->blockAllInputsExcept(interfaceButton4);
        //		ip->unblockPads();
    }

    playMode = playModeSdFile;
}

void cSampleImporter::playSampleFromBank(uint8_t pad, uint8_t state, int16_t velo)
{
    if (currentCopyStatusFlag || currentLoadStatusFlag)
        return;
    if (!isSound(selectedSlot))
        return;

    //	if(sequencer.getSeqState() != Sequencer::SEQ_STATE_STOP)
    //	{
    //		showStopPatternPopup();
    //		setStopPatternFunction();
    //		stopPatternAction = enStopPatternAction::previewBank;
    //		return;
    //	}
    //
    //	stopPlaying();

    const int id = idOf(selectedSlot);
    banks::setCurrent(id);
    if (!banks::loaded(id))
    {
        // its audio is only on the card
        char filePath[PATCH_SIZE];
        uint32_t offset = 0;
        uint32_t bytes = 0;
        stopPlayingAll();
        if (banks::audioFile(id, filePath, sizeof(filePath), offset, bytes))
        {
            newFileManager.previevSamplefromSD(filePath, 0, MAX_16BIT);
            playMode = playModeSdFile;
        }
        return;
    }
    mtProject.values.lastUsedInstrument = banks::slotOf(id);
    playMode = playModeSampleBank;

    uint8_t noteFromPad = mtPadBoard.getNoteFromPad(pad);

    if (SI->buttons->isButtonPressed(commonPreviewButton))
    {

        sequencer.handleNoteOff(Sequencer::GRID_OUTSIDE_PATTERN, noteFromPad, -1, pad);
    }

    sequencer.handleNoteOn(Sequencer::GRID_OUTSIDE_PATTERN, noteFromPad, -1, pad);
}

void cSampleImporter::stopPlaying(uint8_t pad, uint8_t state, int16_t velo)
{
    if (playMode == playModeSdFile)
    {
        newFileManager.stopPrevievSamplefromSD();
        SI->ip->unblockAllInputs();
    }
    else if (playMode == playModeSampleBank)
    {
        //		mtPadBoard.stopInstrument(pad);
        uint8_t noteFromPad = mtPadBoard.getNoteFromPad(pad);
        sequencer.handleNoteOff(Sequencer::GRID_OUTSIDE_PATTERN, noteFromPad, 0, pad);
    }

    //	playMode = playModeStop;
}

void cSampleImporter::stopPlayingAll()
{

    if (playMode == playModeSdFile)
    {
        stopPlaying(0, 0, 0);
    }
    else if (playMode == playModeSampleBank)
    {
        sequencer.stopManualNotes();
    }
}

static void functPreviewFile(uint8_t state)
{
    SI->playFromPads(INTERFACE_BUTTON_PREVIEW, state, -1);
}

void cSampleImporter::playFromPads(uint8_t pad, uint8_t state, int16_t velo)
{
    if (state == 0)
    {
        stopPlaying(pad, state, velo);
    }
    else if (state == 1)
    {
        int placeToSelectPreviewSource =
          selectedPlace == 2 ? selectedPlaceBeforePreviewVolume : selectedPlace;

        switch (placeToSelectPreviewSource)
        {
            case 0: SI->playSelectedSdFile(0, MAX_16BIT); break;
            case 1: SI->playSampleFromBank(pad, state, velo); break;
        }
    }
}

void cSampleImporter::updateSelection()
{
    display.refreshControl(explorerListControl);
    display.refreshControl(instrumentListControl);
}

uint8_t* cSampleImporter::getSelectionTab(uint8_t whichSelect)
{
    return (whichSelect == listFiles) ? fileSelectionTab : instrumentSelectionTab;
}

uint16_t cSampleImporter::getSelectionLimit(uint8_t whichSelect) const
{
    return (whichSelect == listFiles) ? locationExplorerCount
                                      : static_cast<uint16_t>(kSampleInstrumentsCount);
}

uint16_t cSampleImporter::handleSelecting(uint16_t selectStart,
                                          uint16_t selectMax,
                                          int16_t value,
                                          uint8_t fileCheck)
{
    if (selectedPlace > 1)
    {
        return selectStart;
    }

    uint8_t* tab = getSelectionTab(selectedPlace);
    if (tab == nullptr)
    {
        return selectStart;
    }

    int8_t sign = 1;
    int32_t position;

    if (value < 0)
    {
        sign = -1;
        value *= -1;
    }

    position = selectStart;

    for (int i = 0; i < value; i++)
    {
        if ((position + (1 * sign)) >= 0 && (position + (1 * sign)) < selectMax)
        {
            position += (1 * sign);

            if (!fileCheck || checkIfValidSelection(static_cast<uint16_t>(position)))
            {
                if (tab[position] == 1)
                {
                    uint8_t flag = 1;
                    if (sign < 0)
                    {
                        tab[position + 1] = 0;
                    }
                    else if (sign > 0)
                    {
                        if (tab[position - 1] == 1)
                        {
                            tab[position - 1] = 0;
                        }
                        else
                        {
                            flag = 0;
                        }
                    }

                    if (selectionLength[selectedPlace] && flag)
                    {
                        selectionLength[selectedPlace]--;
                    }
                }
                else
                {
                    if (selectionLength[selectedPlace] < MAX_SELECT)
                    {
                        selectionLength[selectedPlace]++;
                        tab[position] = 1;
                    }
                    else
                    {
                        break;
                    }
                }
            }
            else
            {
                break;
            }
        }
        else
        {
            break;
        }
    }

    return static_cast<uint16_t>(position);
}

bool cSampleImporter::checkIfAnyInstrActive()
{
    uint8_t selectionStart = getSelectionStart(listInstruments);
    bool isActive = false;

    for (uint32_t i = selectionStart; i < (selectionStart + selectionLength[listInstruments]); i++)
    {
        if (isSound(i))
        {
            isActive = true;
            break;
        }
    }

    return isActive;
}

void cSampleImporter::cancelSelect(uint8_t placeToCancel)
{
    if (placeToCancel == listFiles)
    {
        if (fileSelectionTab != nullptr)
        {
            memset(fileSelectionTab, 0, kFileSelectionBytes);
        }
        filesMarked = false;
    }
    else
    {
        memset(instrumentSelectionTab, 0, sizeof(instrumentSelectionTab));
    }
    selectionLength[placeToCancel] = 0;

    updateFileOrder();
    updateSelection();
}

int16_t cSampleImporter::getSelectionStart(uint8_t whichSelect)
{
    const uint8_t* tab = getSelectionTab(whichSelect);
    const uint16_t limit = getSelectionLimit(whichSelect);

    if (tab != nullptr)
    {
        for (uint16_t i = 0; i < limit; i++)
        {
            if (tab[i] == 1)
            {
                return static_cast<int16_t>(i);
            }
        }
    }

    if (whichSelect == listFiles)
    {
        return static_cast<int16_t>(selectedFile);
    }
    else
    {
        return static_cast<int16_t>(selectedSlot);
    }
}

int16_t cSampleImporter::getSelectionEnd(uint8_t whichSelect)
{
    const uint8_t* tab = getSelectionTab(whichSelect);
    const uint16_t limit = getSelectionLimit(whichSelect);

    if (tab != nullptr && limit > 0)
    {
        for (int32_t i = static_cast<int32_t>(limit) - 1; i >= 0; i--)
        {
            if (tab[i] == 1)
            {
                return static_cast<int16_t>(i);
            }
        }
    }

    if (whichSelect == listFiles)
    {
        return static_cast<int16_t>(selectedFile);
    }
    else
    {
        return static_cast<int16_t>(selectedSlot);
    }
}

bool cSampleImporter::checkIfValidSelection(uint16_t positionToCheck)
{
    return isFileRow(positionToCheck);
}

bool cSampleImporter::buildEntryPath(uint16_t row, char* out, size_t outSize) const
{
    const char* name = explorerRowName(row);
    if (name == nullptr || name[0] == '\0' || name[0] == '/')
    {
        return false;
    }

    if (browserData().currentPath[0] == '\0')
    {
        snprintf(out, outSize, "%s", name);
    }
    else
    {
        snprintf(out, outSize, "%s/%s", browserData().currentPath, name);
    }
    return true;
}

uint32_t cSampleImporter::getEntryMemoryUsage(uint16_t row, bool* outIsStereo)
{
    if (memUsageCacheDirGen == dirGeneration && memUsageCacheFileIdx == row)
    {
        if (outIsStereo != nullptr)
        {
            *outIsStereo = memUsageCacheIsStereo;
        }
        return memUsageCacheRawBytes;
    }

    char filePath[PATCH_SIZE];
    if (!buildEntryPath(row, filePath, sizeof(filePath)))
    {
        if (outIsStereo != nullptr)
        {
            *outIsStereo = false;
        }
        return 0;
    }

    bool isStereo = false;
    uint32_t rawBytes = newFileManager.getSampleFileMemoryUsage(filePath, &isStereo);
    memUsageCacheDirGen = dirGeneration;
    memUsageCacheFileIdx = row;
    memUsageCacheRawBytes = rawBytes;
    memUsageCacheIsStereo = isStereo;
    if (outIsStereo != nullptr)
    {
        *outIsStereo = isStereo;
    }
    return rawBytes;
}

const char* cSampleImporter::explorerRowName(uint16_t row) const
{
    if (explorerNames == nullptr || row >= locationExplorerCount)
    {
        return nullptr;
    }

    return explorerNames[row];
}

bool cSampleImporter::isFolderRow(uint16_t row) const
{
    const char* name = explorerRowName(row);
    return name != nullptr && *name == '/';
}

bool cSampleImporter::isFileRow(uint16_t row) const
{
    const char* name = explorerRowName(row);
    return name != nullptr && *name != '/';
}

char* cSampleImporter::parseNewName(uint8_t num)
{
    sprintf(instrToCreate, "instr%02d.wav", num);

    return instrToCreate;
}

uint8_t cSampleImporter::getActiveInstrInSelection()
{
    uint8_t activeInstr = 0;

    for (int instr = instrCopyStart; instr < (instrCopyStart + copyElementsCount); instr++)
    {
        if (banks::active(instr))
        {
            activeInstr++;
        }
    }

    return activeInstr;
}

void cSampleImporter::resetInstrSel()
{
    instrCopyStart = 0;
    copyElementsCount = 0;
}

void cSampleImporter::setStopPatternFunction()
{
    ip->clearButton(interfaceButton6);
    ip->clearButton(interfaceButton7);

    ip->setButtonObj(interfaceButton6, buttonPress, functStopPatternNo);
    ip->setButtonObj(interfaceButton7, buttonPress, functStopPatternYes);
    ip->blockAllInputsExcept(interfaceButton6, interfaceButton7);
}
void cSampleImporter::clearStopPatternFunction()
{
    ip->clearButton(interfaceButton6);
    ip->clearButton(interfaceButton7);

    ip->setButtonObj(interfaceButton6, functSelectPreviewVolume);
    ip->setButtonObj(interfaceButton7, buttonPress, functMemoryModeOrToggle);

    ip->unblockAllInputs();
}

void cSampleImporter::setDeleteInstrumentHandlerFunctions()
{
    ip->clearButton(interfaceButton6);
    ip->clearButton(interfaceButton7);

    ip->setButtonObj(interfaceButton6, buttonPress, functDeleteInstrumentDeny);
    ip->setButtonObj(interfaceButton7, buttonPress, functDeleteInstrumentConfirm);

    ip->blockAllInputsExcept(interfaceButton6, interfaceButton7);
}

void cSampleImporter::setDeleteUnusedInstrumentsHandlerFunctions()
{
    ip->clearButton(interfaceButton6);
    ip->clearButton(interfaceButton7);

    ip->setButtonObj(interfaceButton6, buttonPress, functDeleteInstrumentDeny);
    ip->setButtonObj(interfaceButton7, buttonPress, functDeleteUnusedInstrumentsConfirm);

    ip->blockAllInputsExcept(interfaceButton6, interfaceButton7);
}

void cSampleImporter::setReplaceInstrumentHandlerFunctions()
{
    ip->clearButton(interfaceButton6);
    ip->clearButton(interfaceButton7);

    ip->setButtonObj(interfaceButton6, buttonPress, functReplaceInstrumentDeny);

    if (replaceSource == 0)
    {
        ip->setButtonObj(interfaceButton7, buttonPress, functReplaceInstrumentConfirm);
    }
    else if (replaceSource == 2)
    {
        ip->setButtonObj(interfaceButton7, buttonPress, functReplaceWithBeatSlicesConfirm);
    }
    else
    {
        ip->setButtonObj(interfaceButton7, buttonPress, functImportAndReplaceInstrumentConfirm);
    }

    ip->blockAllInputsExcept(interfaceButton6, interfaceButton7);
}
void cSampleImporter::clearInfoPopupHandlerFunctions()
{
    ip->clearButton(interfaceButton6);
    ip->clearButton(interfaceButton7);

    ip->setButtonObj(interfaceButton6, functSelectPreviewVolume);
    ip->setButtonObj(interfaceButton7, buttonPress, functMemoryModeOrToggle);

    ip->unblockAllInputs();
}

static void functMemoryModeOrToggle()
{
    SI->handleMemoryModeOrToggle();
}

void cSampleImporter::handleMemoryModeOrToggle()
{
    if (selectedPlace == 1 && selectedSlot < kSampleInstrumentsCount &&
        isSound(selectedSlot))
    {
        playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);

        uint8_t selStart = getSelectionStart(listInstruments);
        uint8_t selEnd = getSelectionEnd(listInstruments);
        if (selStart >= kSampleInstrumentsCount || selEnd >= kSampleInstrumentsCount ||
            selEnd < selStart)
        {
            selStart = selectedSlot;
            selEnd = selectedSlot;
        }

        bool targetStream = !isStreamed(selectedSlot);
        bool anyChanged = false;

        for (uint8_t i = selStart; i <= selEnd; i++)
        {
            if (!isSound(i))
            {
                continue;
            }
            if (!banks::loadNow(idOf(i)))
            {
                mtPopups.show(0, "Not enough sample memory");
                break;
            }
            const int idx = banks::slotOf(idOf(i));

            if (targetStream && !mtProject.sampleMemory[idx].isStreamed)
            {
                char instrPath[PATCH_SIZE];
                snprintf(instrPath, sizeof(instrPath), cWorkspaceInstrumentFileFormatNew, idOf(i) + 1);
                if (newFileManager.demoteRamInstrumentToStream(
                      idx, instrPath, sizeof(strInstrumentFile), true))
                {
                    newFileManager.saveInstrumentStructToWorkspace(idx);
                    anyChanged = true;
                }
            }
            else if (!targetStream && mtProject.sampleMemory[idx].isStreamed)
            {
                if (newFileManager.promoteStreamedInstrumentToRam(idx))
                {
                    newFileManager.saveInstrumentStructToWorkspace(idx);
                    anyChanged = true;
                }
                else
                {
                    mtPopups.show(0, "Not enough sample memory");
                    break;
                }
            }
        }

        if (anyChanged)
        {
            listInstrumentSlots();
            showInstrumentsList();
            handleMemoryBar();
        }
        updateMemoryButtonLabel();
        display.synchronizeRefresh();
    }
    else
    {
        if (sampleLoadMode == enSampleLoadMode::kRam)
        {
            sampleLoadMode = enSampleLoadMode::kAuto;
        }
        else if (sampleLoadMode == enSampleLoadMode::kAuto)
        {
            sampleLoadMode = enSampleLoadMode::kStream;
        }
        else
        {
            sampleLoadMode = enSampleLoadMode::kRam;
        }
        updateMemoryButtonLabel();
        handleMemoryBar();
        display.synchronizeRefresh();
    }
}

static void functConfirmKey()
{
    SI->keyboardManager.confirmKey();
}

static void functDeleteBackspace(uint8_t state)
{
    if ((state == buttonPress) || (state == buttonHold))
    {
        SI->keyboardManager.makeBackspace();
    }
}

//==============================================================================================================
// tracker mini middle button
static void functMiniMiddle(uint8_t state)
{
    if (state != buttonPress)
    {
        return;
    }

    // oblsuga klawiatury
    if (SI->keyboardManager.getState())
    {
        SI->keyboardManager.confirmKey();
        return;
    }

    functEnter();
}

//==============================================================================================================
static void functPads(uint8_t pad, uint8_t state, int16_t velo)
{
    if (SI->keyboardManager.getState())
    {
        SI->keyboardManager.onPadChange(pad, state);
    }
    else if (SI->bankKeysShown)
    {
        if (state == buttonPress && pad < kSampleInstrumentsCount)
        {
            SI->jumpToSlot(pad);
        }
    }
    else
    {
        // xxx playback wylaczony na zlecenie Piotrka - 1.1.17
        //		if((state == 1) || (state == 0))
        //		{
        //			SI->playFromPads(pad,state,velo);
        //			if(state) padsBacklight.setFrontLayer(1,mtConfig.values.padsLightFront, pad);
        //			else padsBacklight.setFrontLayer(0,0,pad);
        //		}
    }
}

static void functStopPatternYes()
{
    sequencer.stop();
    SI->hideStopPatternPopup();
    SI->clearStopPatternFunction();

    switch (SI->stopPatternAction)
    {
        case cSampleImporter::enStopPatternAction::previewBank: break;
        case cSampleImporter::enStopPatternAction::previewSD: break;
        case cSampleImporter::enStopPatternAction::instrAdd: functInstrumentAdd(); break;
        case cSampleImporter::enStopPatternAction::instrAddNext: functInstrumentAddNext(); break;
        case cSampleImporter::enStopPatternAction::instrCopy: functCopyPaste(); break;
        case cSampleImporter::enStopPatternAction::instrDelete: functInstrumentDelete(); break;
        default: break;
    }

    return;
}

static void functStopPatternNo()
{
    SI->hideStopPatternPopup();
    SI->clearStopPatternFunction();
}

static void functDeleteInstrumentConfirm()
{
    SI->clearInfoPopupHandlerFunctions();

    uint8_t deleteStart = SI->getSelectionStart(listInstruments);
    uint8_t deleteEnd = SI->getSelectionEnd(listInstruments);

    if (deleteStart >= kSampleInstrumentsCount || deleteEnd >= kSampleInstrumentsCount ||
        deleteEnd < deleteStart)
    {
        return;
    }

    uint8_t instrToDeleteCount = 0;
    for (uint8_t i = deleteStart; i <= deleteEnd; i++)
    {
        if (SI->isSound(i))
        {
            instrToDeleteCount++;
        }
    }

    if (instrToDeleteCount > 0)
    {
        if (newFileManager.deleteInstruments(SI->idOf(deleteStart), SI->idOf(deleteEnd)))
        {
            SI->ip->blockAllInputs();
        }
    }

    SI->hideStopPatternPopup();
}

void cSampleImporter::initDeleteUnusedInstruments()
{
    // the instruments of this bank that no page's code names
    for (int i = 0; i < kSampleInstrumentsCount; i++)
    {
        instrUseMap[i] = banks::named(idOf(i));
    }

    stepDelete = true;
}

bool cSampleImporter::stepDeleteUnusedInstruments()
{
    int8_t unusedInstrIdx = -1;
    for (int instrIdx = 0; instrIdx < kSampleInstrumentsCount; instrIdx++)
    {
        if (!instrUseMap[instrIdx] && isSound(instrIdx))
        {
            unusedInstrIdx = instrIdx;
            newFileManager.deleteInstruments(idOf(instrIdx), idOf(instrIdx));
            break; // only delete one at a time
        }
    }

    return (unusedInstrIdx > -1);
}

static void functDeleteUnusedInstrumentsConfirm()
{
    SI->initDeleteUnusedInstruments();

    if (SI->stepDeleteUnusedInstruments())
    {
        SI->ip->blockAllInputs();
        SI->hideStopPatternPopup();
        return;
    }
    else
    {
        SI->clearInfoPopupHandlerFunctions();
        SI->hideInfoPopup();
        return;
    }
}

static void functDeleteInstrumentDeny()
{
    SI->clearInfoPopupHandlerFunctions();
    SI->hideInfoPopup();
}

static void functReplaceInstrumentConfirm()
{
    if (SI->hasFilesToImport())
    {
        SI->sampleType = mtSampleTypeWaveFile;
        SI->addNextFlag = SI->addNextOperationWantReplaceInstrument ? 1 : 0;
        SI->importSamples();
    }

    SI->clearInfoPopupHandlerFunctions();
    SI->hidePopupButtons();

    SI->addNextOperationWantReplaceInstrument = false;
}

static void functReplaceInstrumentDeny()
{
    SI->clearInfoPopupHandlerFunctions();
    SI->hideInfoPopup();

    SI->addNextOperationWantReplaceInstrument = false;
}

static void functMenu(uint8_t state)
{
    if (state == buttonPress)
    {
        mtMenuPopup.showModulePopup(SI);
    }
    else if (state == buttonRelease)
    {
        mtMenuPopup.hideModulePopup(SI);
    }
}

static void functBankKey(uint8_t button)
{
    SI->showBank(button);
    SI->showBankKeys();
}

// Held: the screen keys pick the bank, a pad jumps to its slot.
static void functBank(uint8_t state)
{
    if (SI->keyboardManager.getState() || mtPopups.isInfoPopupShown())
    {
        return;
    }
    if (state == buttonPress)
    {
        SI->playFromPads(INTERFACE_BUTTON_PREVIEW, buttonRelease, -1);
        SI->bankKeysShown = true;
        SI->showBankKeys();
        for (uint8_t i = 0; i < tc::kBanks; i++)
        {
            SI->ip->setButtonObj(interfaceButton0 + i, buttonPress, functBankKey);
        }
    }
    else if (state == buttonRelease && SI->bankKeysShown)
    {
        SI->bankKeysShown = false;
        SI->setDefaultScreenFunct();
        SI->showDefaultScreen();
        SI->handleMemoryBar();
    }
}

void cSampleImporter::jumpToSlot(uint8_t slot)
{
    selectedSlot = slot;
    selectedPlace = 1;
    banks::setCurrent(idOf(slot));
    cancelSelect(listInstruments);
    showInstrumentsList();
    activateLabelsBorder();
}

static void functSelectPreviewVolume(uint8_t state)
{
    if (state == buttonPress)
    {
        SI->wasPreviewVolumeHeld = false;

        if (SI->selectedPlace != 2)
        {
            SI->selectedPlaceBeforePreviewVolume = SI->selectedPlace;
            SI->blockReturningToPreviousPlace = false;
        }
        else
        {
            SI->blockReturningToPreviousPlace = true;
        }

        SI->selectedPlace = 2;
        SI->activateLabelsBorder();
    }
    else if (state == buttonHold)
    {
        SI->wasPreviewVolumeHeld = true;
    }
    else if (state == buttonRelease)
    {
        if (SI->selectedPlaceBeforePreviewVolume == 0 && SI->wasPreviewVolumeHeld &&
            !SI->blockReturningToPreviousPlace)
        {
            SI->selectedPlace = SI->selectedPlaceBeforePreviewVolume;
            SI->activateLabelsBorder();
        }
    }
}
