#include "Platform.h"
#include "fileManagerDefs.h"
#include "log.h"
#include "mtAudioEngine.h"
#include "mtConfig.h"
#include "mtStructs.h"

#include "mtSequencer.h"

#include "fileManager.h"
#include "fileTransfer.h"
#include "instrumentFileValidation.h"

#include "projectEditor/projectEditor.h"

#include "../tidal/tidal_editor.h"
#include "../tidal/tidal_banks.h"
#include "util_string.h"

__NOINIT(EXTERNAL_RAM) uint8_t externalRamFileManagerSrcBuff[READ_WRITE_BUFOR_SIZE]; // 32768
__NOINIT(EXTERNAL_RAM) uint8_t externalRamFileManagerBuffL[READ_WRITE_BUFOR_SIZE];   // 32768
//__NOINIT(EXTERNAL_RAM) uint8_t externalRamFileManagerBuffR[READ_WRITE_BUFOR_SIZE];   // 32768

__NOINIT(EXTERNAL_RAM) char* cFileManager::projectsList[cFileManager::list_length_max];
__NOINIT(EXTERNAL_RAM) char* cFileManager::firmwaresList[cFileManager::list_length_max];
__NOINIT(EXTERNAL_RAM) char* cFileManager::modsList[cFileManager::list_length_max];
__NOINIT(EXTERNAL_RAM) cFileManager::strImportFileDataCommon cFileManager::impFileData;

cFileManager newFileManager;

FileSystem::FileHandle wavfile = nullptr;

elapsedMillis autoSaveTimer;

#ifdef FILEMANAGER_DEBUGLOG
static char errorText[100];
#endif
//==========================================================================================================
//==========================================================================================================
//==========================================================================================================

void cFileManager::init(FileSystem* fileSystem, Synth* synth, bool stereoSampleMode)
{
    this->fileSystem = fileSystem;
    this->synth = synth;

    memset(projectsList, 0, sizeof(projectsList));
    memset(firmwaresList, 0, sizeof(firmwaresList));
    memset(modsList, 0, sizeof(modsList));
    memset(&impFileData, 0, sizeof(impFileData));

    fileTransfer.init(fileSystem);
    patternsMetadata.init(fileSystem);
    FileManagerOperation::init(fileSystem);

    this->stereoSampleMode = stereoSampleMode;
    banks::init();
}

void cFileManager::setCurrentOperation(uint8_t operation)
{
    if (operation != fmNoOperation)
    {
        banks::cancel();
    }
    currentOperation = operation;
}

void cFileManager::update()
{
    if (currentOperation == fmNoOperation && !sequencer.isRenderMode())
    {
        autoSaveProjectToWorkspace();

        return;
    }

    switch (currentOperation)
    {
        case fmLoadWorkspaceProject: workspaceProjectLoad.update(); break;
        case fmSaveWorkspaceProject: workspaceProjectSave.update(); break;
        case fmOpenProject: projectOpen.update(); break;
        case fmCopyWorkspaceToProjects: projectSave.update(); break;

        case fmBrowseFirmwares: updateBrowseFirmwares(); break;

        case fmImportSamplesToWorkspace: sampleImport.update(); break;
        case fmImportBeatSlices:
            // Tracker Cycles: Tidal's queries run on this main loop, they go first
            if (tidalLoadingAllowed())
            {
                beatSliceImport.update();
            }
            break;
        case fmCopyInstrumentsInWorkspace: instrumentCopy.update(); break;
        case fmPreviewSamplesFromSD: break;
        case fmDeleteInstruments: instrumentDelete.update(); break;

        case fmSaveRecordedSound: sampleExport.update(); break;
        case fmImportSampleFromSampleEditor: sampleMemorySave.update(); break;


        case fmReloadSamples: sampleMemoryReload.update(); break;

        case fmDrawSampleWaveform: updateDrawSampleWaveform(); break;

        default: break;
    }
}

uint8_t cFileManager::getProgress()
{
    if (status >= fmLoadEnd)
    {
        return 100;
    }

    switch (status)
    {
        case fmSavingProjectToProjects:
        {
            if (currentOperation == fmSaveWorkspaceProject)
            {
                return 10;
            }
            else if (currentOperation == fmCopyWorkspaceToProjects)
            {
                return 10 + projectSave.getProgress() * 90;
            }
            return 100;
        }
        case fmLoadingProjectfromWorkspace: return workspaceProjectLoad.getProgress() * 100;
        case fmLoadingProjectFromProjects:
        {
            if (currentOperation == fmOpenProject)
            {
                return projectOpen.getProgress() * 50;
            }
            else if (currentOperation == fmLoadWorkspaceProject)
            {
                return 50 + workspaceProjectLoad.getProgress() * 50;
            }
            return 100;
        }
        case fmImportingSamplesToWorkspace: return sampleImport.getProgress() * 100;
        case fmImportingBeatSlices: return beatSliceImport.getProgress() * 100;
        case fmCopyingInstrumentsInWorkspace: return instrumentCopy.getProgress() * 100;
        case fmSavingRecordedSound: return sampleExport.getProgress() * 100;
        default: return 100;
    }

    return (actualMemoryTransfered < totalMemoryToTranfser)
             ? (actualMemoryTransfered * 100) / totalMemoryToTranfser
             : 100;
}

//====================================================================================
//====================================================================================
//====================================================================================

// forceSaveAll - jak narazie nigdzie nie uzywane force=true
bool cFileManager::saveProjectToWorkspace(bool forceSaveAll)
{
    if (workspaceSaveSuspended)
    {
        // The change flags stay set, so the save happens after the suspension.
        return false;
    }

    changesFlags.save_asap = 0;
    return workspaceProjectSave.saveProjectToWorkspace(forceSaveAll);
}

bool cFileManager::flushWorkspaceSave()
{
    bool autosaving =
      currentOperation == fmSaveWorkspaceProject && status == fmSavingProjectToWorkspace;

    if (currentOperation != fmNoOperation && !autosaving)
    {
        return false;
    }

    // An autosave already under way may have passed the newest changes, so
    // it is followed by one more save.
    for (int pass = 0; pass < 2; pass++)
    {
        if (currentOperation == fmNoOperation && !saveProjectToWorkspace())
        {
            break;
        }
        while (currentOperation == fmSaveWorkspaceProject)
        {
            update();
        }
    }

    return true;
}

void cFileManager::setWorkspaceSaveSuspended(bool suspended)
{
    workspaceSaveSuspended = suspended;
}

bool cFileManager::openProjectFromWorkspace()
{
    stopAutosave();

    return workspaceProjectLoad.openProjectFromWorkspace();
}

bool cFileManager::openProject(char* path, char* name)
{
    stopAutosave();

    return projectOpen.openProject(path, name);
}

bool cFileManager::importSamplesToProject(const char* sourceDirPath,
                                          char* const* sourceFileList,
                                          uint16_t fileFrom,
                                          uint16_t fileTo,
                                          int instrument,
                                          uint16_t dataFrom,
                                          uint16_t dataTo,
                                          bool isLofi,
                                          FileManagerOperation::SampleLoadMode loadMode)
{
    stopAutosave();

    return sampleImport.importSamplesToProject(
      sourceDirPath,
      sourceFileList,
      fileFrom,
      fileTo,
      instrument,
      dataFrom,
      dataTo,
      isLofi,
      stereoSampleMode ? FileManagerOperation::kLeftAndRight : FileManagerOperation::kLeft,
      loadMode);
}

bool cFileManager::importSampleToProject(char* filePath, char* fileName, int instrument)
{
    stopAutosave();

    return sampleImport.importSampleToProject(filePath,
                                              fileName,
                                              instrument,
                                              stereoSampleMode ? FileManagerOperation::kLeftAndRight
                                                               : FileManagerOperation::kLeft);
}

bool cFileManager::importBeatSlicesToProject(const char* sourceDirPath,
                                             char* const* sourceFileList,
                                             uint16_t fileFrom,
                                             uint16_t fileTo,
                                             int instrument)
{
    stopAutosave();

    return beatSliceImport.start(sourceDirPath, sourceFileList, fileFrom, fileTo, instrument);
}

// Tracker Cycles (plan 4a): MOD / IT import and IT export are removed; the
// project screen's remaining calls get these no-ops until 4e replaces it.
bool cFileManager::importModAfterLoadNewProject(char*, char*) { return false; }
float cFileManager::importMod_getProgress() { return 0.0f; }
uint8_t cFileManager::exportItFile_getProgress() { return 0; }
uint8_t cFileManager::exportItFile() { return 0; }


bool cFileManager::exportSample(const char* dirPath,
                                const char* fileName,
                                const int16_t* leftChannel,
                                const int16_t* rightChannel,
                                uint32_t length)
{
    stopAutosave();

    return sampleExport.start(dirPath, fileName, leftChannel, rightChannel, length);
}

bool cFileManager::saveProject(char* projectPathToSave, char* projectNameToSave)
{
    stopAutosave();

    return projectSave.saveProject(projectPathToSave, projectNameToSave);
}

bool cFileManager::copyInstrument(int from, int to)
{
    flushWorkspaceSave(); // the copy is made from the files

    return instrumentCopy.copyInstrument(from, to);
}

bool cFileManager::deleteInstruments(int instrumentSlotFrom, int instrumentSlotTo)
{
    stopAutosave();

    return instrumentDelete.deleteInstruments(instrumentSlotFrom, instrumentSlotTo);
}


bool cFileManager::deleteProjectOrFolder(char* projectPath)
{
    if (status != fmIdle && status != fmSavingProjectToWorkspace)
        return false;
    if (currentOperation != fmNoOperation && currentOperation != fmSaveWorkspaceProject)
        return false;

    fileSystem->removeDirWithFiles(projectPath);

    return true;
}

bool cFileManager::deleteMod(char* modPathWithName)
{
    if (status != fmIdle && status != fmSavingProjectToWorkspace)
        return false;
    if (currentOperation != fmNoOperation && currentOperation != fmSaveWorkspaceProject)
        return false;

    fileSystem->remove(modPathWithName);

    return true;
}

bool cFileManager::importSampleFromSampleEditor(int16_t* memoryAddressL,
                                                int16_t* memoryAddressR,
                                                uint32_t samplesCount,
                                                uint8_t instrumentIdx)
{
    stopAutosave();

    return sampleMemorySave.saveSampleFromSampleEditor(
      memoryAddressL, memoryAddressR, samplesCount, instrumentIdx);
}

bool cFileManager::reloadSamplesFromWorkspace()
{
    stopAutosave();

    return sampleMemoryReload.reload();
}

//=================================================================================================
//=================================================================================================
void cFileManager::autoSaveProjectToWorkspace()
{
    // not between the parts of a sample that is being loaded
    if ((autoSaveTimer > 10000 || changesFlags.save_asap) && !banks::busy())
    {
        autoSaveTimer = 0;
        saveProjectToWorkspace();
    }
}

void cFileManager::stopAutosave()
{
    workspaceProjectSave.stop();
}

void cFileManager::moveToNextOperationStep()
{
    currentOperationStep++;
}

void cFileManager::moveToPrevOperationStep()
{
    currentOperationStep--;
}

void cFileManager::stopOperationWithError(uint8_t error)
{
#ifdef FILEMANAGER_DEBUGLOG
    LOGF("File manager error (%d)(%d)(%d)", currentOperation, currentOperationStep, error);

    debugLog.setMaxLineCount(3);
    snprintf(errorText,
             100,
             "File manager error (%d)(%d)(%d)",
             currentOperation,
             currentOperationStep,
             error);
    debugLog.addLine(errorText);
    debugLog.forceRefresh();
#endif

    currentInstrument = 0;
    currentPattern = 1;

    startAudioEngine();

    if (error < fmError)
    {
        error = fmError;
    }

    status = error;
    currentOperationStep = 0;
    currentOperation = fmNoOperation;
}

//-----------------------------------------------------------------------------------------------------
//-------------------------------------   FLAGI ZMIAN
//-----------------------------------------------
//-----------------------------------------------------------------------------------------------------

void cFileManager::clearChangeFlags()
{
    changesFlags.project = 0;
    for (uint16_t i = 0; i < PATTERN_INDEX_MAX + 1; i++)
    {
        changesFlags.pattern[i] = 0;
    }
    for (uint8_t i = 0; i < kSampleInstrumentsCount; i++)
    {
        changesFlags.instrument[i] = 0;
        changesFlags.sample[i] = 0;
    }
}

bool cFileManager::isProjectChanged()
{
    if (changesFlags.project)
    {
        return true;
    }
    for (uint16_t i = 0; i < PATTERN_INDEX_MAX + 1; i++)
    {
        if (changesFlags.pattern[i])
        {
            return true;
        }
    }
    for (uint8_t i = 0; i < kSampleInstrumentsCount; i++)
    {
        if (changesFlags.instrument[i])
        {
            return true;
        }
    }
    for (uint8_t i = 0; i < kSampleInstrumentsCount; i++)
    {
        if (changesFlags.sample[i])
        {
            return true;
        }
    }

    return false;
}

void cFileManager::setAllChangeFlags()
{
    changesFlags.project = 1;
    for (uint16_t i = 0; i < PATTERN_INDEX_MAX + 1; i++)
    {
        changesFlags.pattern[i] = 1;
    }
    for (uint8_t i = 0; i < kSampleInstrumentsCount; i++)
    {
        changesFlags.instrument[i] = 1;
    }
}

void cFileManager::autosaveProjectStruct_ASAP()
{
    changesFlags.save_asap = 1;
}

void cFileManager::setActualPatternStructChanged()
{
    setPatternStructChanged(mtProject.values.actualPattern);
}

bool cFileManager::isPatternStructChanged(uint8_t pattern)
{
    return changesFlags.pattern[pattern] > 0;
}

void cFileManager::setPatternStructChanged(uint8_t pattern)
{
    changesFlags.pattern[pattern] = 1;
}

void cFileManager::setInstrumentStructChanged(uint8_t instrument)
{
    // Screens pass the current instrument, which can be a MIDI or synth instrument. Those have
    // no slot here; their settings are saved with the project.
    if (instrument >= kSampleInstrumentsCount)
    {
        return;
    }

    changesFlags.instrument[instrument] = 1;
}

bool cFileManager::isInstrumentStructChanged(uint8_t instrument)
{
    return changesFlags.instrument[instrument] > 0;
}

void cFileManager::setInstrumentSampleChanged(uint8_t instrument)
{
    changesFlags.sample[instrument] = 1;
}

bool cFileManager::isInstrumentSampleChanged(uint8_t instrument)
{
    return changesFlags.sample[instrument] > 0;
}

bool cFileManager::isProjectStructChanged()
{
    return changesFlags.project > 0;
}

void cFileManager::setProjectStructChanged()
{
    changesFlags.project = 1;
}

void cFileManager::clearProjectChangedFlag()
{
    changesFlags.project = 0;
}

void cFileManager::clearPatternChanged(uint8_t pattern)
{
    changesFlags.pattern[pattern] = 0;
}

void cFileManager::clearInstrumentChanged(uint8_t instrument)
{
    changesFlags.instrument[instrument] = 0;
}

void cFileManager::clearSampleChanged(uint8_t instrument)
{
    changesFlags.sample[instrument] = 0;
}

//-----------------------------------------------------------------------------------------------------
//------------------------------------- -----------------------------------------------
//-----------------------------------------------------------------------------------------------------

void cFileManager::stopAudioEngine()
{
    engine.muteHeadphones();

    engine.cutAllVolumeEnvelopes();

    engine.detachUpdateTimer();
    // muteAudioOutByKey();

    // engine.endAllFx();
    engine.clearDelay();
    engine.clearReverb();

    AudioNoInterrupts();
}

void cFileManager::startAudioEngine()
{

    AudioInterrupts();

    engine.attachUpdateTimer();

    // unmuteAudioOutByKey();

    engine.enableLineInImpact();

    engine.endAllFx();
    engine.clearDelay();
    engine.clearReverb();

    engine.unmuteHeadphones();
}

//-----------------------------------------------------------------------------------------------------
//------------------------------------- -----------------------------------------------
//-----------------------------------------------------------------------------------------------------

bool cFileManager::projectExist(char* path, char* name)
{
    char projFilePath[PATCH_SIZE];
    snprintf(projFilePath, PATCH_SIZE, cProjectFileInProjectsFormat, path, name);

    if (fileSystem->exists(projFilePath))
    {
        return true;
    }

    return false;
}

void cFileManager::loadProjectValues()
{
    projectEditor.loadProjectValues();
}

bool cFileManager::isInstrumentStereo(int idx)
{
    assert(idx >= 0 && idx < kSampleInstrumentsCount);

    if (mtProject.instrument[idx].sample.length == 0)
    {
        return false;
    }

    if (mtProject.sampleMemory[idx].isStreamed)
    {
        return mtProject.sampleMemory[idx].isStereo;
    }

    uint32_t ramFrames = mtProject.sampleMemory[idx].ramFrames > 0
                           ? mtProject.sampleMemory[idx].ramFrames
                           : mtProject.instrument[idx].sample.length;

    if (mtProject.sampleMemory[idx].address[strSampleMemory::Channel::kRight] ==
          mtProject.sampleMemory[idx].address[strSampleMemory::Channel::kLeft] + ramFrames ||
        mtProject.sampleMemory[idx].address[strSampleMemory::Channel::kRight] ==
          mtProject.sampleMemory[idx].address[strSampleMemory::Channel::kLeft] +
            mtProject.instrument[idx].sample.length)
    {
        return true;
    }
    return false;
}

bool cFileManager::isWorkspaceInstrumentPtiFileValid(int idx)
{
    char instrFilePath[PATCH_SIZE];
    volatile int pathSize = sizeof(instrFilePath);
    snprintf(instrFilePath, pathSize, cWorkspaceInstrumentFileFormatNew, banks::fileNumber(idx));

    bool stereo = false;

    if (isPtiFileValid(
          instrFilePath, stereo, sizeof(strInstrumentFile), mtProject.instrument[idx].sample.length))
    {
        return true;
    }

    if (!isInstrumentSampleChanged(idx))
    {
        if (status == fmSavingProjectToProjects && fileSystem->exists(instrFilePath))
        {
            return true;
        }

        uint32_t backingOffset = sizeof(strInstrumentFile);
        if (resolveProjectInstrumentPtiPath(idx, instrFilePath, pathSize) &&
            getPtiFileDataOffset(instrFilePath, backingOffset))
        {
            return isPtiFileValid(
              instrFilePath, stereo, backingOffset, mtProject.instrument[idx].sample.length);
        }
    }

    return false;
}

bool cFileManager::getPtiFileDataOffset(const char* path, uint32_t& dataOffsetOut)
{
    if (!fileSystem->exists(path))
    {
        return false;
    }

    auto [isOpen, fileHandle] = fileSystem->openFile(path, FileSystem::FileOpenMode::kRead);
    if (!isOpen)
    {
        return false;
    }

    strInstrumentFile instrumentFile;
    memset(&instrumentFile, 0, sizeof(instrumentFile));
    uint32_t fileSize = fileSystem->getFileSize(fileHandle);
    int32_t bytesRead =
      fileSystem->readFile(&instrumentFile, sizeof(instrumentFile), fileHandle);
    fileSystem->closeFile(fileHandle);

    if (bytesRead < 0)
    {
        return false;
    }

    InstrumentFileValidation::Result validation;
    if (!InstrumentFileValidation::validate((const uint8_t*)&instrumentFile,
                                            bytesRead,
                                            fileSize,
                                            sizeof(strInstrument),
                                            INSTRUMENT_FILE_VERSION,
                                            validation))
    {
        return false;
    }

    dataOffsetOut = validation.dataOffset;
    return true;
}

bool cFileManager::resolveProjectInstrumentPtiPath(int idx, char* outPath, size_t maxLen)
{
    return resolveProjectSoundPath(banks::held(idx), outPath, maxLen);
}

void cFileManager::getProjectSoundFolder(int bank, char* outPath, size_t maxLen, const char* path, const char* name)
{
    snprintf(outPath,
             maxLen,
             "%s/%s/instruments%s",
             path != nullptr ? path : currentProjectPatch,
             name != nullptr ? name : currentProjectName,
             tc::bankFolder(bank));
}

// The file of an instrument in a project's folder: of the open project, or of the one at
// `path` / `name` (a save under another name copies from there).
bool cFileManager::resolveProjectSoundPath(int id, char* outPath, size_t maxLen, const char* path, const char* name)
{
    if (id < 0)
    {
        return false;
    }
    if (path == nullptr && (currentProjectName[0] == 0 || currentProjectPatch[0] == 0 ||
                            (mtProject.values.projectNotSavedFlag & 2) != 0))
    {
        return false;
    }

    const int number = tc::bankSlot(id) + 1;
    const char* const fileName = banks::info(id).sample.file_name;
    char folder[PATCH_SIZE];
    getProjectSoundFolder(tc::bankOf(id), folder, sizeof(folder), path, name);

    if (fileName[0] != 0)
    {
        for (const char* format : { "%s/%d %s.pti", "%s/%02d %s.pti" })
        {
            snprintf(outPath, maxLen, format, folder, number, fileName);
            if (fileSystem->exists(outPath))
            {
                return true;
            }
        }
    }

    // renamed since the last save: the file with its number
    if (!fileSystem->exists(folder))
    {
        return false;
    }
    char found[SAMPLE_NAME_SIZE + 12] = "";
    char unused[1];
    char* list[1];
    int count = 1;
    fileSystem->listDirContents(
      folder,
      FileSystem::kFiles,
      [&](const char* file)
      {
          if (*file == '/')
          {
              file++;
          }
          const char* const space = strchr(file, ' ');
          if (space != nullptr && atoi(file) == number && hasFileExtension(file, "pti") && strlen(file) < sizeof(found))
          {
              strcpy(found, file);
          }
          return false; // only looking
      },
      unused,
      sizeof(unused),
      sizeof(found),
      count,
      list);
    if (found[0] == 0)
    {
        return false;
    }
    snprintf(outPath, maxLen, "%s/%s", folder, found);
    return true;
}

// check if pti file contains audio data
bool cFileManager::isPtiFileValid(char* path,
                                  bool& stereo,
                                  uint32_t instrumentFileDataOffset,
                                  uint32_t expectedSamplesCountPerChannel)
{
    if (!fileSystem->exists(path))
    {
        return false;
    }

    uint32_t instrumentFileSize = fileSystem->getFileSize(path);

    // check if contains audio data
    if (instrumentFileSize <= instrumentFileDataOffset)
    {
        return false;
    }

    uint32_t instrumentSampleDataSize = instrumentFileSize - instrumentFileDataOffset;

    if (instrumentSampleDataSize == expectedSamplesCountPerChannel * 4 &&
        expectedSamplesCountPerChannel > 0)
    {
        stereo = true;
    }
    else
    {
        stereo = false;
    }

    return true;
}

void cFileManager::setCrcCalculator(CrcCalculator* crcCalculator)
{
    cFileManager::crcCalculator = crcCalculator;
}

//-----------------------------------------------------------------------------------------------------
//-------------------------------------------     ERRORS ------------------------------------------
//-----------------------------------------------------------------------------------------------------

void cFileManager::report(const char* text, const char* text2)
{
#ifdef FILEMANAGER_DEBUGLOG

    debugLog.setMaxLineCount(1);
    snprintf(errorText, 100, "File manager: %s %s", text, text2);
    debugLog.addLine(errorText);
    debugLog.forceRefresh();
    // Serial.printf("%s\r\n", errorText);

#endif
}

void cFileManager::report(const char* text, [[maybe_unused]] uint8_t value)
{
#ifdef FILEMANAGER_DEBUGLOG
    debugLog.setMaxLineCount(1);
    if (value > 0)
        snprintf(errorText, 100, "File manager: %s (%d)", text, value);
    else
        snprintf(errorText, 100, "File manager: %s", text);
    debugLog.addLine(errorText);
    debugLog.forceRefresh();
    // Serial.printf("%s\r\n", errorText);
#endif
}
