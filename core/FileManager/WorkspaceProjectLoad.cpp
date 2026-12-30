#include "WorkspaceProjectLoad.h"

#include "../tidal/tidal_banks.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"

#if FILEMANAGER_HANDLE_SYNTH == 1
#include "Synth.h"
#endif

#include "log.h"

#include <cstring>

void WorkspaceProjectLoad::update()
{
    WorkspaceProjectLoadStep nextStep = operationStep;

    switch (operationStep)
    {
        case WorkspaceProjectLoadStep::initStep:
        {
            loadProjectFromWorkspaceInit();
            nextStep = WorkspaceProjectLoadStep::loadProjectFile;
            break;
        }
        case WorkspaceProjectLoadStep::loadProjectFile:
        {
            loadProjectFileFromWorkspace();
            nextStep = WorkspaceProjectLoadStep::loadInstrumentStruct;
            break;
        }
        case WorkspaceProjectLoadStep::loadInstrumentStruct:
        {
            // Tracker Cycles: the settings of every instrument. Their samples are loaded in the
            // background when something needs them (core/tidal/tidal_banks.h).
            for (int files = 0; files < 4 && currentInstrument < tc::kBankSounds; currentInstrument++)
            {
                if (!(present[currentInstrument / 8] >> (currentInstrument % 8) & 1))
                {
                    continue;
                }
                files++;
                if (loadInstrStruct(currentInstrument) && hasOldSample(currentInstrument))
                {
                    currentSlot = banks::take(currentInstrument);
                    nextStep = WorkspaceProjectLoadStep::loadInstrumentSample;
                    break;
                }
            }
            if (currentInstrument >= tc::kBankSounds)
            {
                nextStep = WorkspaceProjectLoadStep::loadPatternFile;
            }
            break;
        }
        case WorkspaceProjectLoadStep::loadInstrumentSample:
        {
            // a sample in a .wav file (very old projects): into its instrument's file
            if (currentSlot < 0 ||
                newFileManager.loadSampleData(currentSlot, sampleLoadStep, currentInstrumentFileDataOffset, false))
            {
                currentInstrument++;
                sampleLoadStep = 0;
                nextStep = WorkspaceProjectLoadStep::loadInstrumentStruct;
            }
            break;
        }
        case WorkspaceProjectLoadStep::loadPatternFile:
        {
            // Tracker Cycles (plan 4a): no patterns in RAM (the files stay
            // on the card, copied with the project)
            nextStep = WorkspaceProjectLoadStep::finishStep;
            break;
        }
        case WorkspaceProjectLoadStep::finishStep:
        {
            loadProjectFromWorkspaceFinish();
            break;
        }
        default: stopOperationWithError(fmLoadError); break;
    }

    operationStep = nextStep;
}

float WorkspaceProjectLoad::getProgress()
{
    float progress = 0;

    switch (operationStep)
    {
        case initStep:
        {
            progress = 0.05;
            break;
        }
        case loadProjectFile:
        {
            progress = 0.1;
            break;
        }
        case loadInstrumentSample:
        case loadInstrumentStruct:
        {
            progress = 0.1f + 0.9f * currentInstrument / tc::kBankSounds;
            break;
        }
        default: break;
    }

    return progress < 1.0f ? progress : 1.0f;
}

//=================================================================================================
//=================================================================================================
void WorkspaceProjectLoad::loadProjectFromWorkspaceInit()
{
    // tu czysci flagi zmian plikow bo podczas ladowania moga one zostac ustawione
    // jezeli np ladowany jest starsza wersja pliku i struktura jest modyfikwoana
    newFileManager.clearChangeFlags();

    currentInstrument = 0;
    sampleLoadStep = 0;

    banks::clear();
    listInstruments();
}

void WorkspaceProjectLoad::loadProjectFromWorkspaceFinish()
{
    if (newFileManager.getCurrentProjectName()[0] == 0)
    {
        // jezeli projekt jest otwierany bezposrednio z workspace np. na start urzadzenia to
        // pobierz nazwe z pliku projektu
        strcpy(newFileManager.getCurrentProjectName(),
               newFileManager.getProjectNamefromProjectFile());
        strcpy(newFileManager.getCurrentProjectPath(),
               newFileManager.getProjectPathfromProjectFile());
    }

    banks::changed();
    newFileManager.startAudioEngine();

#if FILEMANAGER_HANDLE_SYNTH == 1
    // updateToSettings() hands the voice count from the project file to the synth as it is,
    // and loadProjectValues() below validates the synth settings only after that.
    for (int part = 0; part < kSynthParts; part++)
    {
        newFileManager.getSynth()->validateSynthPartSettings(part,
                                                             mtProject.values.synthPart[part]);
    }
    newFileManager.getSynth()->updateToSettings(mtProject.values, true);
    for (int part = 0; part < kSynthParts; part++)
    {
        if (!newFileManager.getSynth()->loadPatchFromWorkspace(part))
        {
            newFileManager.getSynth()->initSynthPartMacrosValues(part,
                                                                 mtProject.values.synthPart[part]);
        }
    }
#endif

    newFileManager.loadProjectValues();

    newFileManager.setStatus(fmLoadEnd);
    newFileManager.setCurrentOperation(fmNoOperation);
}

//=================================================================================================
//=================================================================================================
bool WorkspaceProjectLoad::openProjectFromWorkspace()
{
    if (newFileManager.getStatus() != fmIdle)
        return false;
    if (newFileManager.getCurrentOperation() != fmNoOperation)
        return false;

    if (!fileSystem->exists(cWorkspacePath))
        return false;
    if (!fileSystem->exists(cProjectFileNameInWorkspace))
        return false;

    newFileManager.clearCurrentProjectName();
    newFileManager.clearCurrentProjectPath();

    operationStep = WorkspaceProjectLoad::initStep;
    newFileManager.setStatus(fmLoadingProjectfromWorkspace);
    newFileManager.setCurrentOperation(fmLoadWorkspaceProject);

    return true;
}

//=================================================================================================
//=================================================================================================
void WorkspaceProjectLoad::loadProjectFileFromWorkspace()
{
    strProjectFile* fileManagerProjectBuffer = new strProjectFile{};

    uint8_t loadStatus = fileTransfer.loadFileToMemory(cProjectFileNameInWorkspace,
                                                       (uint8_t*)fileManagerProjectBuffer,
                                                       sizeof(strProjectFile),
                                                       fileWholeOnce); // fileDivIntoParts

    if (loadStatus == fileTransferEnd)
    {
        if (!newFileManager.loadProjectFileFormFileStruct(&mtProject, fileManagerProjectBuffer))
        {
            stopOperationWithError(fmLoadError);
        }
        else
        {
            if (newFileManager.getCurrentProjectName()[0] == 0)
            {
                strcpy(newFileManager.getCurrentProjectName(),
                       newFileManager.getProjectNamefromProjectFile());
                strcpy(newFileManager.getCurrentProjectPath(),
                       newFileManager.getProjectPathfromProjectFile());
            }
        }
    }
    else if (loadStatus >= fileTransferError)
    {
        stopOperationWithError(fmLoadError);
    }

    delete fileManagerProjectBuffer;
}

//=================================================================================================
//=================================================================================================
// Which instruments have a file in the working copy (one look through the folder).
void WorkspaceProjectLoad::listInstruments()
{
    memset(present, 0, sizeof(present));
    char unused[1];
    char* list[1];
    int count = 1;
    fileSystem->listDirContents(
      cWorkspaceInstrumentsPath,
      FileSystem::kFiles,
      [this](const char* file)
      {
          constexpr char kStart[] = "instrument_";
          file += *file == '/';
          if (strncmp(file, kStart, sizeof(kStart) - 1) == 0)
          {
              const int id = atoi(file + sizeof(kStart) - 1) - 1;
              if (id >= 0 && id < tc::kBankSounds)
              {
                  present[id / 8] |= 1 << (id % 8);
              }
          }
          return false; // only looking
      },
      unused,
      sizeof(unused),
      sizeof(unused),
      count,
      list);
}

bool WorkspaceProjectLoad::hasOldSample(int id)
{
    char path[PATCH_SIZE];
    snprintf(path, sizeof(path), cWorkspaceSamplesFilesFormat, id + 1);
    return tc::bankOf(id) == 0 && fileSystem->exists(path);
}

// return value: true = success, false = fail
bool WorkspaceProjectLoad::loadInstrStruct(int id)
{
    char instrumentToLoad[PATCH_SIZE];
    volatile int pathSize = sizeof(instrumentToLoad);

    snprintf(instrumentToLoad, pathSize, cWorkspaceInstrumentFileFormatNew, id + 1);

    if (!fileSystem->exists(instrumentToLoad))
    {
        char instrumentToConvert[PATCH_SIZE];
        sprintf(instrumentToConvert, cWorkspaceInstrumentFileFormatOld, id + 1);

        if (fileSystem->exists(instrumentToConvert))
        {
            fileSystem->rename(instrumentToConvert, instrumentToLoad);
        }
    }

    strInstrumentFile fileManagerInstrumentBuffer;
    uint32_t instrumentFileSize = fileSystem->getFileSize(instrumentToLoad);

    uint8_t loadStatus = fileTransfer.loadFileToMemory(instrumentToLoad,
                                                       (uint8_t*)&fileManagerInstrumentBuffer,
                                                       sizeof(strInstrumentFile),
                                                       fileWholeOnce);

    if (loadStatus == fileTransferEnd)
    {
        strInstrument& instrument = banks::stored(id);
        if (newFileManager.loadInstrumentFormFileStruct(
              &instrument, &fileManagerInstrumentBuffer, instrumentFileSize, currentInstrumentFileDataOffset))
        {
            newFileManager.removeWavExtensionFromName(instrument.sample.file_name);
            instrument.sample.address = nullptr;
            instrument.isActive = 1;
            return true;
        }
    }

    return false;
}
