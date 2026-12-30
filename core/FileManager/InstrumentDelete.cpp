#include "InstrumentDelete.h"

#include "../tidal/tidal_banks.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"

#include <cstring>

void InstrumentDelete::update()
{
    InstrumentDeleteStep nextStep = operationStep;

    switch (operationStep)
    {
        case InstrumentDeleteStep::initStep:
        {
            deleteInstrumentInit();
            nextStep = InstrumentDeleteStep::deleteSampleFiles;
            break;
        }
        case InstrumentDeleteStep::deleteSampleFiles:
        {
            deleteSamples();
            nextStep = InstrumentDeleteStep::manageMemory;
            break;
        }
        case InstrumentDeleteStep::manageMemory:
        {
            for (int id = deleteStartIdx; id <= deleteEndIdx; id++)
            {
                banks::drop(id);
            }

            nextStep = InstrumentDeleteStep::finishStep;
            break;
        }

        case InstrumentDeleteStep::finishStep:
        {
            deleteInstrumentFinish();
            break;
        }
        default: stopOperationWithError(fmDeleteInstrumentsError); break;
    }

    operationStep = nextStep;
}

//=================================================================================================
//=================================================================================================

void InstrumentDelete::deleteInstrumentInit()
{
    char instrFilePath[WORKSPACE_INSTRUMENTS_FORMAT_MAX_LENGTH];
    volatile int pathSize = sizeof(instrFilePath);

    for (int idx = deleteStartIdx; idx <= deleteEndIdx; idx++)
    {
        snprintf(instrFilePath, pathSize, cWorkspaceInstrumentFileFormatNew, idx + 1);

        if (fileSystem->exists(instrFilePath))
        {
            fileSystem->remove(instrFilePath);
        }
    }
}

void InstrumentDelete::deleteSamples()
{
    char sampleFilePath[WORKSPACE_SAMPLES_FORMAT_MAX_LENGTH];
    volatile int pathSize = sizeof(sampleFilePath);

    for (int idx = deleteStartIdx; idx <= deleteEndIdx; idx++)
    {
        snprintf(sampleFilePath, pathSize, cWorkspaceSamplesFilesFormat, idx + 1);

        if (fileSystem->exists(sampleFilePath))
        {
            fileSystem->remove(sampleFilePath);
        }
    }
}

void InstrumentDelete::deleteInstrumentFinish()
{
    newFileManager.setStatus(fmDeleteInstrumentsEnd);
    newFileManager.setCurrentOperation(fmNoOperation);
}

//=================================================================================================
//=================================================================================================

// Instruments of any bank: ids, not engine slots.
bool InstrumentDelete::deleteInstruments(int instrumentSlotFrom, int instrumentSlotTo)
{
    if (newFileManager.getStatus() != fmIdle)
        return false;
    if (newFileManager.getCurrentOperation() != fmNoOperation)
        return false;

    deleteStartIdx = instrumentSlotFrom;
    deleteEndIdx = instrumentSlotTo;

    newFileManager.setStatus(fmDeleteingInstruments);
    newFileManager.setCurrentOperation(fmDeleteInstruments);
    operationStep = InstrumentDeleteStep::initStep;
    return true;
}

//=================================================================================================
//=================================================================================================
