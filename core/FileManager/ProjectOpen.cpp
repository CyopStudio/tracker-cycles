#include "../tidal/tidal_editor.h"
#include "../tidal/tidal_banks.h"
#include "ProjectOpen.h"

#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"

#if FILEMANAGER_HANDLE_SYNTH == 1
#include "Synth.h"
#endif

#include "log.h"

#include <cstring>

void ProjectOpen::update()
{
    ProjectOpenStep nextStep = operationStep;

    switch (operationStep)
    {
        case ProjectOpenStep::initStep:
        {
            openProjectInit();
            nextStep = ProjectOpenStep::loadProjectFile;
            break;
        }
        case ProjectOpenStep::loadProjectFile:
        {
            if (!loadProjectFileFromSd())
            {
                return;
            }
            // clean flag because project is always updated in this moment
            mtProject.values.projectNotSavedFlag = 0;
            nextStep = ProjectOpenStep::saveProjectFile;
            break;
        }
        case ProjectOpenStep::saveProjectFile:
        {
            newFileManager.saveProjectFileToWorkspace();
            nextStep = ProjectOpenStep::copyPatternFiles;
            break;
        }
        case ProjectOpenStep::copyPatternFiles:
        {
            copyPaterns(currentPattern);
            currentPattern++;
            if (currentPattern > PATTERN_INDEX_MAX)
            {
                nextStep = ProjectOpenStep::copyInstrumentFiles;
            }
            break;
        }
        case ProjectOpenStep::copyInstrumentFiles:
        {
            // empty slots of banks B to H take no time
            bool isEmpty = true;
            while (isEmpty && copyInstruments(currentInstrument, copyStep))
            {
                currentInstrument++;
                copyStep = 0;
                if (currentInstrument >= tc::kBankSounds)
                {
                    currentInstrument = 0;
                    nextStep = ProjectOpenStep::copySampleFiles;
                    break;
                }
                if (tc::bankSlot(currentInstrument) == 0)
                {
                    listProjectNewInstruments(tc::bankOf(currentInstrument));
                }
                isEmpty = tc::bankOf(currentInstrument) != 0 &&
                          (instrumentsList == nullptr ||
                           instrumentsList[tc::bankSlot(currentInstrument)] == nullptr);
            }
            break;
        }
        case ProjectOpenStep::copySampleFiles:
        {
            // old instruments/samples support
            if (copySamples(currentInstrument, copyStep))
            {
                currentInstrument++;
                copyStep = 0;
                if (currentInstrument >= kSampleInstrumentsCount)
                {
                    nextStep = ProjectOpenStep::finishStep;
                }
            }
            break;
        }
        case ProjectOpenStep::finishStep:
        {
            openProjectFinish();
            break;
        }
        default: operationError(); break;
    }

    operationStep = nextStep;
}

float ProjectOpen::getProgress()
{
    float progress = 0;

    switch (operationStep)
    {
        case initStep:
        case loadProjectFile:
        case saveProjectFile:
        {
            progress = 0.05;
            break;
        }
        case copyPatternFiles: progress = 0.05f; break;
        case copyInstrumentFiles: progress = 0.1f + 0.8f * currentInstrument / tc::kBankSounds; break;
        case copySampleFiles: progress = 0.9f + 0.1f * currentInstrument / kSampleInstrumentsCount; break;
        default: break;
    }

    // LOGF("ProjectOpen - op: %d, pr: %.2f\n", operationStep, progress);

    return progress < 1.0f ? progress : 1.0f;
}

//=================================================================================================
//=================================================================================================
void ProjectOpen::openProjectInit()
{
    currentInstrument = 0;
    currentPattern = 1;
    sampleMemoryCopied = 0;
    copyStep = 0;

    newFileManager.stopAudioEngine();
    banks::clear();

    listProjectNewInstruments(0);

    newFileManager.clearWorkspace();
    newFileManager.createWorkspaceDirs();
}

bool ProjectOpen::loadProjectFileFromSd()
{
    char projectFilePath[PATCH_SIZE];
    strProjectFile fileManagerProjectBuffer;
    volatile int pathSize = sizeof(projectFilePath);

    snprintf(projectFilePath,
             pathSize,
             cProjectFileInProjectsFormat,
             newFileManager.getCurrentProjectPath(),
             newFileManager.getCurrentProjectName());

    uint8_t loadStatus = fileTransfer.loadFileToMemory(
      projectFilePath, (uint8_t*)&fileManagerProjectBuffer, sizeof(strProjectFile), fileWholeOnce);

    if (loadStatus == fileTransferEnd &&
        newFileManager.loadProjectFileFormFileStruct(&mtProject, &fileManagerProjectBuffer))
    {
        return true;
    }
    operationError();
    return false;
}

bool ProjectOpen::copyPaterns(int& idx)
{
    char srcPatternFilePath[PATCH_SIZE];
    char destPatternFilePath[PATCH_SIZE];
    volatile int pathSize = sizeof(srcPatternFilePath);

    uint8_t loadStatus = fileTransferIdle;

    while (idx <= PATTERN_INDEX_MAX &&
           (loadStatus == fileTransferIdle || loadStatus == fileTransferFileNoExist))
    {
        snprintf(srcPatternFilePath,
                 pathSize,
                 cProjectsPatternFileFormat,
                 newFileManager.getCurrentProjectPath(),
                 newFileManager.getCurrentProjectName(),
                 idx);
        snprintf(destPatternFilePath, pathSize, cWorkspacePatternFileFormat, idx);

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

bool ProjectOpen::copyInstruments(int idx, uint8_t& copyState)
{
    static char srcInstrFilePath[PATCH_SIZE];
    static char destInstrFilePath[PATCH_SIZE];
    const char* const name = instrumentsList != nullptr ? instrumentsList[tc::bankSlot(idx)] : nullptr;
    bool isNewPtiInstrument = name != nullptr;

    if (copyState == 0)
    {
        volatile int pathSize = sizeof(srcInstrFilePath);

        if (isNewPtiInstrument)
        {
            char folder[PATCH_SIZE];
            newFileManager.getProjectSoundFolder(tc::bankOf(idx), folder, sizeof(folder));
            snprintf(srcInstrFilePath, pathSize, "%s/%d %s.pti", folder, tc::bankSlot(idx) + 1, name);
            if (!fileSystem->exists(srcInstrFilePath))
            {
                snprintf(srcInstrFilePath, pathSize, "%s/%02d %s.pti", folder, tc::bankSlot(idx) + 1, name);
            }

            snprintf(destInstrFilePath, pathSize, cWorkspaceInstrumentFileFormatNew, idx + 1);
        }
        else if (tc::bankOf(idx) != 0)
        {
            return true;
        }
        else
        {
            snprintf(srcInstrFilePath,
                     pathSize,
                     cProjectsInstrumentFileFormatOld,
                     newFileManager.getCurrentProjectPath(),
                     newFileManager.getCurrentProjectName(),
                     idx + 1);

            snprintf(destInstrFilePath, pathSize, cWorkspaceInstrumentFileFormatOld, idx + 1);
        }

        copyState = 1;
    }

    uint8_t loadStatus =
      isNewPtiInstrument ? fileTransfer.copyInstrumentHeader(srcInstrFilePath, destInstrFilePath)
                         : fileTransfer.copyFile(srcInstrFilePath, destInstrFilePath);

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
        operationError();
    }
    return false;
}

bool ProjectOpen::copySamples(int idx, uint8_t& copyState)
{
    char srcSampleFilePath[PATCH_SIZE];
    char destSampleFilePath[PATCH_SIZE];

    if (copyState == 0)
    {
        volatile int pathSize = sizeof(srcSampleFilePath);

        snprintf(srcSampleFilePath,
                 pathSize,
                 cProjectsSamplesFilesFormat,
                 newFileManager.getCurrentProjectPath(),
                 newFileManager.getCurrentProjectName(),
                 idx + 1);
        snprintf(destSampleFilePath, pathSize, cWorkspaceSamplesFilesFormat, idx + 1);

        copyState = 1;
    }

    uint8_t loadStatus = fileTransfer.copySample(srcSampleFilePath,
                                                 destSampleFilePath,
                                                 0,
                                                 std::numeric_limits<uint16_t>::max(),
                                                 defaultSampleRate);

    if (loadStatus == fileTransferEnd)
    {
        return true;
    }
    else if (loadStatus == fileTransferFileNoExist)
    {
        // if no exist just skip
        return true;
    }
    else if (loadStatus >= fileTransferError)
    {
        // incorrect or damaged wav file = skip
        return true;
    }
    return false;
}

void ProjectOpen::openProjectFinish()
{
    clearInstrumentList();
    tidalProjectOpened();  // Tracker Cycles (plan 4e): the project's code into the workspace

    //------------ patterns metadata
    char srcFilePath[PATCH_SIZE];
    volatile int pathSize = sizeof(srcFilePath);

    snprintf(srcFilePath,
             pathSize,
             cProjectsPatternsMetadataFileFormat,
             newFileManager.getCurrentProjectPath(),
             newFileManager.getCurrentProjectName());

    newFileManager.getPatternsMetadata()->copyPatternsMetadata(srcFilePath,
                                                               cWorkspacePatternsMetadataFilePath);
    //------------ synth patches

#if FILEMANAGER_HANDLE_SYNTH == 1
    snprintf(srcFilePath,
             pathSize,
             cProjectsPathFormat,
             newFileManager.getCurrentProjectPath(),
             newFileManager.getCurrentProjectName());

    newFileManager.getSynth()->copyWorkspacePatches(srcFilePath, cWorkspacePath);
#endif

    //-----------------------------------

    newFileManager.setStatus(fmIdle);
    newFileManager.setCurrentOperation(fmNoOperation);

    if (!newFileManager.openProjectFromWorkspace())
    {
        newFileManager.createNewProjectInWorkspace();
        newFileManager.openProjectFromWorkspace();
    }

    newFileManager.setStatus(fmLoadingProjectFromProjects); // force right status
}

//=================================================================================================
//=================================================================================================
bool ProjectOpen::openProject(char* path, char* name)
{
    if (newFileManager.getStatus() != fmIdle)
        return false;
    if (newFileManager.getCurrentOperation() != fmNoOperation)
        return false;

    // Tracker Cycles: the project that is open stays as it is, and the screen says why
    if (strlen(name) >= PROJECT_NAME_SIZE || !newFileManager.projectCanBeOpened(path, name))
    {
        newFileManager.setStatus(fmLoadError);
        return true;
    }

    newFileManager.addCurrentProjectToRecentList();

    // load project name here
    strcpy(newFileManager.getCurrentProjectName(), name);
    strcpy(newFileManager.getCurrentProjectPath(), path);
    newFileManager.getCurrentProjectName()[PROJECT_NAME_SIZE - 1] = 0;
    newFileManager.getCurrentProjectPath()[PATCH_SIZE - 1] = 0;

    newFileManager.setStatus(fmLoadingProjectFromProjects);
    newFileManager.setCurrentOperation(fmOpenProject);
    operationStep = ProjectOpenStep::initStep;
    return true;
}

//=================================================================================================
//=================================================================================================

void ProjectOpen::listProjectNewInstruments(int bank)
{
    clearInstrumentList();

    instrumentsList = new char*[kSampleInstrumentsCount];
    for (int idx = 0; idx < kSampleInstrumentsCount; idx++)
    {
        instrumentsList[idx] = nullptr;
    }

    instrumentsSizeOut = 0;
    char projectInstrumentPath[PATCH_SIZE];
    newFileManager.getProjectSoundFolder(bank, projectInstrumentPath, sizeof(projectInstrumentPath));

    int instrumentsFound = fileSystem->createInstrumentsList(
      projectInstrumentPath, instrumentsList, kSampleInstrumentsCount, &instrumentsSizeOut);

    if (instrumentsFound == FileSystem::kListError)
    {
        // todo: handle error
        return;
    }
}

void ProjectOpen::clearInstrumentList()
{
    if (instrumentsList != nullptr)
    {
        for (int idx = 0; idx < kSampleInstrumentsCount; idx++)
        {
            if (instrumentsList[idx] != nullptr)
            {
                delete[] instrumentsList[idx];
                instrumentsList[idx] = nullptr;
            }
        }

        delete[] instrumentsList;
        instrumentsList = nullptr;
    }
}

void ProjectOpen::operationError()
{
    clearInstrumentList();
    // Tracker Cycles: the working copy is gone by now, and the name is the new project's. With
    // the code of the one before still in the editor, a save would write it into the new one.
    newFileManager.getCurrentProjectName()[0] = 0;
    newFileManager.createNewProjectInWorkspace();
    newFileManager.loadProjectValues();
    stopOperationWithError(fmError);
}

//=================================================================================================
//=================================================================================================
