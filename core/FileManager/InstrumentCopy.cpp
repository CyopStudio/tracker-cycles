#include "InstrumentCopy.h"

#include "../tidal/tidal_banks.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"

#include <cstdio>

static char srcPath[PATCH_SIZE];
static char destPath[WORKSPACE_INSTRUMENTS_FORMAT_MAX_LENGTH];

// The settings under a free name, in the working copy.
bool InstrumentCopy::start()
{
    if (!banks::audioFile(source, srcPath, sizeof(srcPath), offset, bytes))
    {
        return false;
    }

    strInstrument instrument = banks::info(source);
    instrument.sample.address = nullptr;
    banks::drop(dest);
    char name[SAMPLE_NAME_SIZE + 1];
    banks::freeName(name, sizeof(name), instrument.sample.file_name, dest);
    snprintf(instrument.sample.file_name, sizeof(name), "%s", name);
    banks::stored(dest) = instrument;

    strInstrumentFile header;
    newFileManager.writeInstrumentToFileStruct(&instrument, &header);
    snprintf(destPath, sizeof(destPath), cWorkspaceInstrumentFileFormatNew, dest + 1);
    fileSystem->remove(destPath);
    uint32_t size = 0;
    return fileTransfer.saveInstrumentStructToInstrumentFile(
             (uint8_t*)&header, sizeof(header), destPath, &size) == fileTransferEnd;
}

void InstrumentCopy::update()
{
    if (!isStarted)
    {
        isStarted = true;
        fileTransfer.clearBytesComplited();
        if (!start())
        {
            banks::changed();
            stopOperationWithError(fmCopyError);
        }
        return;
    }

    const uint8_t status =
      fileTransfer.copyRawDataBetweenFiles(srcPath, offset, destPath, sizeof(strInstrumentFile), bytes);
    if (status == fileTransferEnd)
    {
        fileTransfer.clearBytesComplited();
        banks::audioChanged(dest);
        banks::changed();
        newFileManager.setProjectStructChanged();
        newFileManager.setStatus(fmCopyingInstrumentsEnd);
        newFileManager.setCurrentOperation(fmNoOperation);
    }
    else if (status >= fileTransferError)
    {
        banks::drop(dest);
        stopOperationWithError(fmCopyError);
    }
}

float InstrumentCopy::getProgress()
{
    return bytes > 0 ? (float)fileTransfer.getBytesComplited() / bytes : 0.0f;
}

bool InstrumentCopy::copyInstrument(int from, int to)
{
    if (newFileManager.getStatus() != fmIdle || newFileManager.getCurrentOperation() != fmNoOperation ||
        !banks::active(from) || from == to)
    {
        return false;
    }

    source = from;
    dest = to;
    isStarted = false;
    bytes = 0;
    newFileManager.setStatus(fmCopyingInstrumentsInWorkspace);
    newFileManager.setCurrentOperation(fmCopyInstrumentsInWorkspace);
    return true;
}
