#include "../tidal/tidal_editor.h"
#include "ProjectSave.h"

#include "../tidal/tidal_banks.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"

#if FILEMANAGER_HANDLE_SYNTH == 1
#include "Synth.h"
#endif

#include "log.h"

#include <algorithm>
#include <cstring>

void ProjectSave::update()
{
    ProjectSaveStep nextStep = operationStep;

    switch (operationStep)
    {
        case ProjectSaveStep::initStep:
        {
            saveProjectInit();
            nextStep = ProjectSaveStep::copyProjectFile;
            break;
        }
        case ProjectSaveStep::copyProjectFile:
        {
            copyProject();
            nextStep = ProjectSaveStep::copyPatternFiles;
            break;
        }
        case ProjectSaveStep::copyPatternFiles:
        {
            if (copyPaterns(currentPattern))
            {
                currentPattern++;
                if (currentPattern > PATTERN_INDEX_MAX)
                {
                    nextStep = ProjectSaveStep::copyInstrumentFiles;
                }
            }
            break;
        }
        case ProjectSaveStep::copyInstrumentFiles:
        {
            // empty slots of banks B to H take no time
            bool isEmpty = true;
            while (isEmpty && copyInstruments(currentInstrument, copyStep))
            {
                currentInstrument++;
                copyStep = 0;
                if (currentInstrument >= tc::kBankSounds)
                {
                    nextStep = ProjectSaveStep::finishStep;
                    break;
                }
                isEmpty = tc::bankSlot(currentInstrument) != 0 && !banks::active(currentInstrument);
            }
            break;
        }
        case ProjectSaveStep::finishStep:
        {
            saveProjectFinish();
            break;
        }
        default: operationError(); break;
    }

    operationStep = nextStep;
}

float ProjectSave::getProgress()
{
    float progress = 0;
    switch (operationStep)
    {
        case initStep:
        {
            progress = 0.1;
            break;
        }
        case copyProjectFile:
        {
            progress = 0.1;
            break;
        }
        case copyPatternFiles:
        {
            float patternsProgress = (currentPattern * 0.0004);
            progress = 0.1 + (patternsProgress < 0.1 ? patternsProgress : 0.1);
            break;
        }
        case copyInstrumentFiles:
        {
            progress = 0.2f + 0.8f * currentInstrument / tc::kBankSounds;
            break;
        }
        default: break;
    }

    //     LOGF("Load op: %d, pr: %.2f | Done: %d / %d \n",
    //         operationStep,
    //         progress,
    //		 instrumentsSizeCopied,
    //		 instrumentsSizeTotal);

    return progress < 1.0f ? progress : 1.0f;
}

//=================================================================================================
//=================================================================================================
void ProjectSave::saveProjectInit()
{
    if (!newFileManager.createCurrentProjectFolderTree())
    {
        operationError();
        return;
    }

    char projectSavePath[PATCH_SIZE];
    volatile int pathSize = sizeof(projectSavePath);
    snprintf(projectSavePath,
             pathSize,
             cProjectsPatternsPathFormat,
             newFileManager.getCurrentProjectPath(),
             newFileManager.getCurrentProjectName());
    if (!fileSystem->exists(projectSavePath))
    {
        fileSystem->mkdir(0, projectSavePath);
    }

    clearExistingInstrumentList();
    for (int bank = tc::kBanks - 1; bank >= 0; bank--)
    {
        // Banks B to H have a folder of their own, once they have instruments.
        newFileManager.getProjectSoundFolder(bank, projectSavePath, pathSize);
        if (fileSystem->exists(projectSavePath))
        {
            if (!isIncrementalSave)
            {
                fileSystem->removeOnlyDirFiles(projectSavePath);
            }
        }
        else if (bank == 0)
        {
            fileSystem->mkdir(0, projectSavePath);
            isIncrementalSave = false;
        }
    }

    snprintf(projectSavePath,
             pathSize,
             cProjectsSamplesPathFormat,
             newFileManager.getCurrentProjectPath(),
             newFileManager.getCurrentProjectName());
    if (fileSystem->exists(projectSavePath))
    {
        fileSystem->removeDirWithFiles(projectSavePath);
    }

    currentInstrument = 0;
    currentPattern = 1;
    copyStep = 0;
}

void ProjectSave::copyProject()
{
    char destProjectFilePath[PATCH_SIZE];
    volatile int pathSize = sizeof(destProjectFilePath);

    snprintf(destProjectFilePath,
             pathSize,
             cProjectFileInProjectsFormat,
             newFileManager.getCurrentProjectPath(),
             newFileManager.getCurrentProjectName());

    uint8_t loadStatus = fileTransfer.copyFile(cProjectFileNameInWorkspace, destProjectFilePath);

    if (loadStatus != fileTransferEnd)
    {
        operationError();
    }
}

bool ProjectSave::copyPaterns(int& idx)
{
    char srcPatternFilePath[PATCH_SIZE];
    char destPatternFilePath[PATCH_SIZE];
    volatile int pathSize = sizeof(srcPatternFilePath);
    uint8_t loadStatus = fileTransferIdle;

    while (idx <= PATTERN_INDEX_MAX &&
           (loadStatus == fileTransferIdle || loadStatus == fileTransferFileNoExist))
    {

        snprintf(srcPatternFilePath, pathSize, cWorkspacePatternFileFormat, idx);
        snprintf(destPatternFilePath,
                 pathSize,
                 cProjectsPatternFileFormat,
                 newFileManager.getCurrentProjectPath(),
                 newFileManager.getCurrentProjectName(),
                 idx);

        loadStatus = fileTransfer.copyFile(srcPatternFilePath, destPatternFilePath);

        if (loadStatus == fileTransferFileNoExist)
        {
            idx++;
        }
    }

    if (loadStatus == fileTransferEnd)
    {
        return true;
    }
    else if (loadStatus == fileTransferFileNoExist)
    {
        return true;
    }
    else if (loadStatus >= fileTransferError)
    {
        return true;
    }

    return false;
}

// One instrument of the project, in memory or not: its file is written from the working copy, or
// for a save under another name from the project it was opened from.
bool ProjectSave::copyInstruments(int id, uint8_t& copyState)
{
    static char srcPath[PATCH_SIZE];
    static char destPath[PATCH_SIZE];
    static uint32_t srcOffset;
    static uint32_t srcBytes;
    static bool srcIsOld; // the instrument's old file, moved out of the way

    if (copyState == 0)
    {
        const int bank = tc::bankOf(id);
        const int number = tc::bankSlot(id) + 1;
        const strInstrument& instrument = banks::info(id);
        char folder[PATCH_SIZE];
        newFileManager.getProjectSoundFolder(bank, folder, sizeof(folder));

        if (tc::bankSlot(id) == 0 && isIncrementalSave)
        {
            listProjectExistingInstruments(folder);
        }

        char existingPath[PATCH_SIZE] = { 0 };
        const char* const existingName =
          existingInstrumentsList != nullptr ? existingInstrumentsList[tc::bankSlot(id)] : nullptr;
        if (existingName != nullptr)
        {
            snprintf(existingPath, sizeof(existingPath), "%s/%d %s.pti", folder, number, existingName);
            if (!fileSystem->exists(existingPath))
            {
                snprintf(existingPath, sizeof(existingPath), "%s/%02d %s.pti", folder, number, existingName);
            }
        }

        if (isIncrementalSave && bank == 0)
        {
            char oldMtiPath[PATCH_SIZE];
            snprintf(oldMtiPath, sizeof(oldMtiPath), "%s/instrument_%02d.mti", folder, number);
            if (fileSystem->exists(oldMtiPath))
            {
                fileSystem->remove(oldMtiPath);
            }
        }

        if (instrument.isActive == 0)
        {
            if (existingPath[0] != 0)
            {
                fileSystem->remove(existingPath);
            }
            return true;
        }

        snprintf(destPath, sizeof(destPath), "%s/%d %s.pti", folder, number, instrument.sample.file_name);

        strInstrument settings = instrument;
        settings.sample.address = nullptr;
        strInstrumentFile header;
        newFileManager.writeInstrumentToFileStruct(&settings, &header);
        uint32_t outFileSize = 0;

        const bool hasSource = banks::audioFile(id,
                                                srcPath,
                                                sizeof(srcPath),
                                                srcOffset,
                                                srcBytes,
                                                isIncrementalSave || sourceName[0] != 0 ? sourcePath : nullptr,
                                                isIncrementalSave || sourceName[0] != 0 ? sourceName : nullptr);
        if (!hasSource)
        {
            // Nothing to write the audio from. What the project has stays.
            return true;
        }

        // the audio is there already: the name and the settings
        uint32_t existingOffset = 0;
        if (existingPath[0] != 0 && newFileManager.getPtiFileDataOffset(existingPath, existingOffset) &&
            existingOffset == sizeof(strInstrumentFile) &&
            (strcmp(srcPath, existingPath) == 0 ||
             (banks::audioIsSaved(id) &&
              fileSystem->getFileSize(existingPath) == sizeof(strInstrumentFile) + srcBytes)))
        {
            if (strcmp(existingPath, destPath) != 0)
            {
                fileSystem->remove(destPath);
                fileSystem->rename(existingPath, destPath);
            }
            strInstrumentFile oldHeader;
            if (fileTransfer.loadFileToMemory(
                  destPath, (uint8_t*)&oldHeader, sizeof(oldHeader), fileWholeOnce) != fileTransferEnd ||
                memcmp(&oldHeader, &header, sizeof(header)) != 0)
            {
                if (fileTransfer.saveInstrumentStructToInstrumentFile(
                      (uint8_t*)&header, sizeof(header), destPath, &outFileSize) >= fileTransferError)
                {
                    operationError();
                    return false;
                }
            }
            return true;
        }

        srcIsOld = false;
        if (existingPath[0] != 0)
        {
            if (strcmp(srcPath, existingPath) == 0)
            {
                snprintf(srcPath, sizeof(srcPath), "%s/old.tmp", folder);
                fileSystem->remove(srcPath);
                fileSystem->rename(existingPath, srcPath);
                srcIsOld = true;
            }
            else
            {
                fileSystem->remove(existingPath);
            }
        }
        if (bank != 0 && !fileSystem->exists(folder))
        {
            fileSystem->mkdir(0, folder);
        }
        fileSystem->remove(destPath);
        if (fileTransfer.saveInstrumentStructToInstrumentFile(
              (uint8_t*)&header, sizeof(header), destPath, &outFileSize) != fileTransferEnd)
        {
            operationError();
            return false;
        }
        copyState = 1;
    }

    const uint8_t status = fileTransfer.copyRawDataBetweenFiles(
      srcPath, srcOffset, destPath, sizeof(strInstrumentFile), srcBytes);
    if (status == fileTransferEnd)
    {
        if (srcIsOld)
        {
            fileSystem->remove(srcPath);
        }
        banks::audioSaved(id);
        return true;
    }
    if (status >= fileTransferError)
    {
        operationError();
    }
    return false;
}

void ProjectSave::saveProjectFinish()
{
    clearExistingInstrumentList();
    //------------ patterns metadata
    char destFilePath[PATCH_SIZE];
    volatile int pathSize = sizeof(destFilePath);

    snprintf(destFilePath,
             pathSize,
             cProjectsPatternsMetadataFileFormat,
             newFileManager.getCurrentProjectPath(),
             newFileManager.getCurrentProjectName());

    newFileManager.getPatternsMetadata()->copyPatternsMetadata(cWorkspacePatternsMetadataFilePath,
                                                               destFilePath);
    //------------ synth patches

#if FILEMANAGER_HANDLE_SYNTH == 1
    snprintf(destFilePath,
             pathSize,
             cProjectsPathFormat,
             newFileManager.getCurrentProjectPath(),
             newFileManager.getCurrentProjectName());

    newFileManager.getSynth()->copyWorkspacePatches(cWorkspacePath, destFilePath);
#endif

    //-----------------------------------

    mtProject.values.projectNotSavedFlag = 0;
    banks::rebindStreams();
    tidalProjectSaved();  // Tracker Cycles (plan 4e): the code into the (now saved) project folder

    newFileManager.setStatus(fmSaveEnd);
    newFileManager.setCurrentOperation(fmNoOperation);
}

//=================================================================================================
//=================================================================================================
bool ProjectSave::saveProject(char* projectPathToSave, char* projectNameToSave)
{
    if (newFileManager.getStatus() != fmIdle)
    {
        return false;
    }
    if (newFileManager.getCurrentOperation() != fmNoOperation)
    {
        return false;
    }

    bool hadSavedBackingProject =
      (mtProject.values.projectNotSavedFlag & 2) == 0 &&
      newFileManager.getCurrentProjectName()[0] != 0 &&
      newFileManager.projectExist(newFileManager.getCurrentProjectPath(),
                                  newFileManager.getCurrentProjectName());

    snprintf(sourcePath,
             sizeof(sourcePath),
             "%s",
             hadSavedBackingProject ? newFileManager.getCurrentProjectPath() : "");
    snprintf(sourceName,
             sizeof(sourceName),
             "%s",
             hadSavedBackingProject ? newFileManager.getCurrentProjectName() : "");

    // zmien nazwe otwartego projektu w pamieci i w workspace
    if (projectNameToSave != nullptr && projectPathToSave != nullptr)
    {
        if (projectNameToSave[0] == 0)
        {
            return false;
        }

        isIncrementalSave =
          hadSavedBackingProject &&
          strcmp(projectPathToSave, newFileManager.getCurrentProjectPath()) == 0 &&
          strcmp(projectNameToSave, newFileManager.getCurrentProjectName()) == 0;

        newFileManager.addCurrentProjectToRecentList();

        strncpy(newFileManager.getCurrentProjectPath(), projectPathToSave, PATCH_SIZE);
        strncpy(newFileManager.getCurrentProjectName(), projectNameToSave, PROJECT_NAME_SIZE);
        newFileManager.getCurrentProjectPath()[PATCH_SIZE - 1] = 0;
        newFileManager.getCurrentProjectName()[PROJECT_NAME_SIZE - 1] = 0;
    }
    else if (projectNameToSave == nullptr && projectPathToSave == nullptr)
    {
        isIncrementalSave = hadSavedBackingProject;
    }
    else
    {
        return false;
    }

    if (newFileManager.getCurrentProjectName()[0] == 0)
    {
        return false;
    }

    newFileManager.setStatus(fmSavingProjectToProjects);
    operationStep = ProjectSaveStep::initStep;

    // force save project file with new name
    newFileManager.setProjectStructChanged();
    if (newFileManager.saveProjectToWorkspace(false))
    {
        newFileManager.setStatus(fmSavingProjectToProjects);
        return true;
    }

    newFileManager.setStatus(fmSavingProjectToProjects);
    newFileManager.setCurrentOperation(fmCopyWorkspaceToProjects);
    return true;
}

//=================================================================================================
//=================================================================================================
void ProjectSave::listProjectExistingInstruments(const char* folder)
{
    clearExistingInstrumentList();

    existingInstrumentsList = new char*[kSampleInstrumentsCount];
    for (int idx = 0; idx < kSampleInstrumentsCount; idx++)
    {
        existingInstrumentsList[idx] = nullptr;
    }

    existingInstrumentsSizeOut = 0;
    int instrumentsFound = fileSystem->createInstrumentsList(folder,
                                                             existingInstrumentsList,
                                                             kSampleInstrumentsCount,
                                                             &existingInstrumentsSizeOut);

    if (instrumentsFound == FileSystem::kListError)
    {
        clearExistingInstrumentList();
    }
}

void ProjectSave::clearExistingInstrumentList()
{
    if (existingInstrumentsList != nullptr)
    {
        for (int idx = 0; idx < kSampleInstrumentsCount; idx++)
        {
            if (existingInstrumentsList[idx] != nullptr)
            {
                delete[] existingInstrumentsList[idx];
                existingInstrumentsList[idx] = nullptr;
            }
        }

        delete[] existingInstrumentsList;
        existingInstrumentsList = nullptr;
    }
}

void ProjectSave::operationError()
{
    clearExistingInstrumentList();
    stopOperationWithError(fmSaveError);
}
