#include "SampleMemoryReload.h"

#include "../tidal/tidal_banks.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"

#include <cstring>

void SampleMemoryReload::update()
{
    SampleMemoryReloadStep nextStep = operationStep;

    switch (operationStep)
    {
        case SampleMemoryReloadStep::initStep:
        {
            sampleMemoryReloadInit();
            nextStep = SampleMemoryReloadStep::loadInstrumentStruct;
            break;
        }
        case SampleMemoryReloadStep::loadInstrumentStruct:
        {
            if (banks::held(currentInstrument) >= 0)
            {
                loadInstrStruct(currentInstrument);
            }
            if (currentInstrument < kSampleInstrumentsCount - 1)
            {
                currentInstrument++;
            }
            else
            {
                nextStep = SampleMemoryReloadStep::finishStep;
            }
            break;
        }
        case SampleMemoryReloadStep::finishStep:
        {
            sampleMemoryReloadFinish();
            break;
        }
        default: stopOperationWithError(fmReloadSamplesError); break;
    }

    operationStep = nextStep;
}

//=================================================================================================
//=================================================================================================
void SampleMemoryReload::sampleMemoryReloadInit()
{
    currentInstrument = 0;

    // The samples themselves are read again in the background, what plays first (banks::update).
    newFileManager.releaseAllSampleMemory();
    for (int slot = 0; slot < kSampleInstrumentsCount; slot++)
    {
        banks::unload(slot);
    }
}

// return value: true = success, false = fail
bool SampleMemoryReload::loadInstrStruct(int idx)
{
    if (idx >= kSampleInstrumentsCount)
    {
        return false;
    }

    uint32_t dataOffset = 0;
    char instrumentFilePath[WORKSPACE_INSTRUMENTS_FORMAT_MAX_LENGTH];
    volatile int pathSize = sizeof(instrumentFilePath);

    snprintf(instrumentFilePath, pathSize, cWorkspaceInstrumentFileFormatNew, banks::fileNumber(idx));

    strInstrumentFile fileManagerInstrumentBuffer;
    uint32_t instrumentFileSize = fileSystem->getFileSize(instrumentFilePath);

    uint8_t loadStatus = fileTransfer.loadFileToMemory(instrumentFilePath,
                                                       (uint8_t*)&fileManagerInstrumentBuffer,
                                                       sizeof(strInstrumentFile),
                                                       fileWholeOnce);

    if (loadStatus == fileTransferEnd)
    {
        if (newFileManager.loadInstrumentFormFileStruct(&mtProject.instrument[idx],
                                                        &fileManagerInstrumentBuffer,
                                                        instrumentFileSize,
                                                        dataOffset))
        {
            newFileManager.removeWavExtensionFromName(mtProject.instrument[idx].sample.file_name);
            mtProject.instrument[idx].isActive = 1;
            mtProject.instrument[idx].sample.address = nullptr;
            return true;
        }
    }

    newFileManager.completeLoadedInstrumentStruct(idx, false);
    return false;
}

void SampleMemoryReload::sampleMemoryReloadFinish()
{
    banks::changed();
    newFileManager.setStatus(fmReloadSamplesEnd);
    newFileManager.setCurrentOperation(fmNoOperation);
}

//=================================================================================================
//=================================================================================================
bool SampleMemoryReload::reload()
{
    if (newFileManager.getStatus() != fmIdle)
        return false;
    if (newFileManager.getCurrentOperation() != fmNoOperation)
        return false;

    newFileManager.setStatus(fmReloadingSamples);
    newFileManager.setCurrentOperation(fmReloadSamples);
    operationStep = SampleMemoryReload::initStep;
    return true;
}

//=================================================================================================
//=================================================================================================

//=================================================================================================
//=================================================================================================
