#include "SampleImport.h"
#include "AudioDataUtilities.h"
#include "Platform.h"
#include "VoiceStreamManager.h"
#include "../tidal/tidal_banks.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"
#include "mtAudioEngine.h"
#include "util_string.h"

#include "log.h"

#include <algorithm>
#include <cstring>

constexpr uint32_t lofiSampleRate = targetSampleRate / 2;

__NOINIT(EXTERNAL_RAM)
static FileManagerOperation::SampleLoadData importData;
__NOINIT(EXTERNAL_RAM) static char s_singleImportPath[PATCH_SIZE];
__NOINIT(EXTERNAL_RAM) static char s_singleImportName[kMaxFileNameLen + 1];
static char* s_singleImportNamePtr = s_singleImportName;

// The instrument at hand gets no sample: its slot is emptied, as after a delete.
void SampleImport::dropCurrent()
{
    if (currentInstrument >= 0)
    {
        engine.clearBlockedInstrument(currentInstrument);
    }
    banks::drop(currentId);
}

void SampleImport::nextFile()
{
    currentId++;
    fileTransfer.clearBytesComplited();
    operationStep = currentId <= importEndSlot ? SampleImportStep::prepareFile : SampleImportStep::finishStep;
}

// Tracker Cycles: file by file. Each instrument is saved before the next one is read, so a bank
// can take more than fits in memory: what nothing needs makes room (banks::stays).
void SampleImport::update() // fmImportSamplesToWorkspace
{
    switch (operationStep)
    {
        case SampleImportStep::initStep:
        {
            currentId = importStartSlot;
            fileTransfer.clearBytesComplited();
            operationStep = SampleImportStep::prepareFile;
            break;
        }
        case SampleImportStep::prepareFile:
        {
            currentInstrument = banks::take(currentId);
            if (currentInstrument < 0)
            {
                nextFile(); // every engine slot is playing
                break;
            }
            engine.setBlockedInstrument(currentInstrument);
            newFileManager.releaseSampleMemory(currentInstrument); // the new sample may need its room
            memset(&importData, 0, sizeof(importData));
            if (prepareCurrentFile(&importData))
            {
                operationStep = SampleImportStep::loadSampleData;
            }
            else
            {
                dropCurrent(); // left empty, like a file that cannot be read
                nextFile();
            }
            break;
        }
        case SampleImportStep::loadSampleData:
        {
            const bool result = mtProject.sampleMemory[currentInstrument].isStreamed ||
                                loadSampleDataToMemeory(currentInstrument, &importData);
            if (result && operationStep == SampleImportStep::loadSampleData)
            {
                operationStep = SampleImportStep::saveInstrumentStructToWorkspace;
            }
            break;
        }
        case SampleImportStep::saveInstrumentStructToWorkspace:
        {
            char path[PATCH_SIZE];
            snprintf(path, sizeof(path), cWorkspaceInstrumentFileFormatNew, currentId + 1);
            fileSystem->remove(path); // a longer sample may have been in it
            newFileManager.setInstrumentStructChanged(currentInstrument);
            newFileManager.saveInstrumentStructToWorkspace(currentInstrument);
            operationStep = SampleImportStep::saveInstrumentSampleToWorkspace;
            break;
        }
        case SampleImportStep::saveInstrumentSampleToWorkspace:
        {
            const bool result = mtProject.sampleMemory[currentInstrument].isStreamed
                                  ? saveStreamedImportSampleToWorkspace(currentInstrument, &importData)
                                  : newFileManager.saveSampleDataToWorkspace(currentInstrument);
            if (result && operationStep == SampleImportStep::saveInstrumentSampleToWorkspace)
            {
                engine.clearBlockedInstrument(currentInstrument);
                finishCurrentFile();
                nextFile();
            }
            else if (newFileManager.getCurrentOperation() != fmImportSamplesToWorkspace)
            {
                // the save failed and ended the import; this sample is loaded, the rest is not
                engine.clearBlockedInstrument(currentInstrument);
                banks::changed();
            }
            break;
        }
        case SampleImportStep::finishStep:
        {
            banks::changed();
            newFileManager.refreshUsedMemory();
            newFileManager.setStatus(fmImportSamplesEnd);
            newFileManager.setCurrentOperation(fmNoOperation);
            break;
        }
        default: stopOperationWithError(fmImportSamplesError); break;
    }
}

float SampleImport::getProgress()
{
    const int count = importEndSlot - importStartSlot + 1;
    return operationStep == initStep ? 0.01f : std::min(0.99f, (currentId - importStartSlot + 0.5f) / count);
}

//=================================================================================================
//=================================================================================================
// A sample that streams leaves only its start in memory.
void SampleImport::finishCurrentFile()
{
    strInstrument& instrument = mtProject.instrument[currentInstrument];

    banks::audioChanged(currentId);
    if (!importData.shouldStream)
    {
        instrument.setStreamPreferred(false);
    }
    else if (!mtProject.sampleMemory[currentInstrument].isStreamed)
    {
        char path[PATCH_SIZE];
        snprintf(path, sizeof(path), cWorkspaceInstrumentFileFormatNew, currentId + 1);
        if (newFileManager.demoteRamInstrumentToStream(
              currentInstrument, path, sizeof(strInstrumentFile), true))
        {
            newFileManager.saveInstrumentStructToWorkspace(currentInstrument);
        }
    }
}

//=================================================================================================
//=================================================================================================
bool SampleImport::importSamplesToProject(const char* sourceDirPath,
                                          char* const* sourceFileList,
                                          uint16_t fileFrom,
                                          uint16_t fileTo,
                                          int instrument,
                                          uint16_t dataFrom,
                                          uint16_t dataTo,
                                          bool isLofi,
                                          SampleChannelMode sampleMode,
                                          SampleLoadMode loadMode)
{
    if (newFileManager.getStatus() != fmIdle)
        return false;
    if (newFileManager.getCurrentOperation() != fmNoOperation)
        return false;
    if (sourceDirPath == nullptr || sourceFileList == nullptr)
        return false;
    if (dataFrom >= dataTo || dataFrom > std::numeric_limits<uint16_t>::max() ||
        dataTo > std::numeric_limits<uint16_t>::max())
        return false;
    if (instrument < 0 || instrument >= tc::kBankSounds)
        return false;

    // the files that have no slot left in the bank are not imported
    const int slotsAfterFirst = tc::kBankSlots - 1 - tc::bankSlot(instrument);
    if (fileTo - fileFrom > slotsAfterFirst)
    {
        fileTo = fileFrom + slotsAfterFirst;
    }

    importSourcePath = sourceDirPath;
    importSourceList = sourceFileList;
    sampleChannelMode = sampleMode;
    importLoadMode = loadMode;
    importDataFrom = dataFrom;
    importDataTo = dataTo;
    importIsLofi = isLofi;

    importExplorerSlotFrom = fileFrom;
    importExplorerSlotTo = fileTo;

    currentId = instrument;
    importStartSlot = instrument;
    importEndSlot = instrument + ((fileTo > fileFrom) ? (fileTo - fileFrom) : 0);

    // sprawdzenie czy wystarczy pamieci xxx

    newFileManager.setStatus(fmImportingSamplesToWorkspace);
    operationStep = SampleImportStep::initStep;
    newFileManager.setCurrentOperation(fmImportSamplesToWorkspace);
    return true;
}

// importowanie dowolnego wavaprzez podanie jego sciezki na dowolny slot instrumentu
bool SampleImport::importSampleToProject(char* filePath,
                                         char* fileName,
                                         int instrument,
                                         SampleChannelMode sampleMode)
{
    if (newFileManager.getStatus() != fmIdle)
        return false;
    if (newFileManager.getCurrentOperation() != fmNoOperation)
        return false;

    // sprawdz czy plik istnieje
    char test_path[PATCH_SIZE];
    snprintf(test_path, sizeof(test_path), "%s/%s.wav", filePath, fileName);
    if (!fileSystem->exists(test_path))
        return false;

    if (instrument < 0 || instrument >= tc::kBankSounds)
    {
        return false;
    }

    strWavFileHeader sampleHead{};
    uint32_t fileWaveDataSize = newFileManager.getWaveSizeAndHederIfValid(test_path, sampleHead);
    if (fileWaveDataSize == 0 || sampleHead.bitsPerSample < 8 || sampleHead.numChannels == 0 ||
        sampleHead.sampleRate == 0)
    {
        return false;
    }

    uint32_t sourceAllChannelBytesPerSample =
      (sampleHead.bitsPerSample / 8) * sampleHead.numChannels;
    if (sourceAllChannelBytesPerSample == 0)
    {
        return false;
    }

    uint32_t sourceSizeBytes = (fileWaveDataSize <= sampleHead.subchunk2Size)
                                 ? fileWaveDataSize
                                 : sampleHead.subchunk2Size;
    uint32_t sourceTotalFrames = sourceSizeBytes / sourceAllChannelBytesPerSample;
    uint64_t framesInRam = ((uint64_t)sourceTotalFrames * targetSampleRate) / sampleHead.sampleRate;
    if (framesInRam == 0 || framesInRam > EDIT_BUFF_SIZE / 2)
    {
        return false;
    }

    uint16_t destChannels =
      ((sampleMode == FileManagerOperation::kLeftAndRight) && (sampleHead.numChannels > 1)) ? 2 : 1;
    if (banks::staysBytes(banks::slotOf(instrument)) + framesInRam * destChannels * sizeof(int16_t) >
        mtProject.max_memory)
    {
        return false;
    }

    snprintf(s_singleImportName, sizeof(s_singleImportName), "%s.wav", fileName);
    polystrncpy(s_singleImportPath, filePath, sizeof(s_singleImportPath));
    importSourcePath = s_singleImportPath;
    importSourceList = &s_singleImportNamePtr;

    // default parametry importu
    sampleChannelMode = sampleMode;
    importLoadMode = SampleLoadMode::kRam;
    importDataFrom = 0;
    importDataTo = std::numeric_limits<uint16_t>::max();
    importIsLofi = false;

    importExplorerSlotTo = 0;
    importExplorerSlotFrom = 0;

    currentId = instrument;
    importStartSlot = instrument;
    importEndSlot = instrument;

    newFileManager.setStatus(fmImportingSamplesToWorkspace);
    operationStep = SampleImportStep::initStep;
    newFileManager.setCurrentOperation(fmImportSamplesToWorkspace);
    return true;
}

//=================================================================================================
//=================================================================================================
// A place for the sample: all of it, or for one that streams at least its start.
bool SampleImport::placeImportedSample(FileManagerOperation::SampleLoadData* sampleImportData,
                                       uint32_t fullFrames,
                                       bool isStereo)
{
    strSampleMemory& memory = mtProject.sampleMemory[currentInstrument];
    const uint16_t channels = isStereo ? 2 : 1;

    if (newFileManager.setInstrumentSampleAddress(currentInstrument, channels, fullFrames))
    {
        return true;
    }
    if (!sampleImportData->shouldStream ||
        !newFileManager.setInstrumentSampleAddress(currentInstrument, channels, kStreamPreCacheFrames))
    {
        return false;
    }
    mtProject.instrument[currentInstrument].sample.length = fullFrames;
    memory.isStreamed = true;
    memory.isStereo = isStereo;
    return true;
}

bool SampleImport::prepareCurrentFile(FileManagerOperation::SampleLoadData* sampleImportData)
{
    strInstrument& instrument = mtProject.instrument[currentInstrument];
    char srcSamplePath[PATCH_SIZE];
    char name[SAMPLE_NAME_SIZE + 1];

    sampleImportData->filePath = importSourcePath;
    sampleImportData->fileName = importSourceList[importExplorerSlotFrom + currentId - importStartSlot];
    snprintf(srcSamplePath,
             sizeof(srcSamplePath),
             "%s/%s",
             sampleImportData->filePath,
             sampleImportData->fileName);

    // The sound that was in the slot, if code uses its name: the new one keeps it.
    char oldName[SAMPLE_NAME_SIZE + 1] = "";
    if (instrument.isActive == 1 && banks::named(currentId))
    {
        snprintf(oldName, sizeof(oldName), "%s", instrument.sample.file_name);
    }

    uint32_t fullFrames = 0;
    bool isStereo = false;
    if (newFileManager.isFilePtiInstrument(srcSamplePath))
    {
        sampleImportData->ptiFile = true;

        strInstrumentFile instrumentFileBuff;
        const uint32_t fileSize = fileSystem->getFileSize(srcSamplePath);
        if (fileTransfer.loadFileToMemory(srcSamplePath,
                                          (uint8_t*)&instrumentFileBuff,
                                          sizeof(strInstrumentFile),
                                          fileWholeOnce) != fileTransferEnd ||
            !newFileManager.loadInstrumentFormFileStruct(
              &instrument, &instrumentFileBuff, fileSize, sampleImportData->fileOffset))
        {
            return false;
        }
        instrument.sample.address = nullptr;
        instrument.isActive = 1;
        newFileManager.removeWavExtensionFromName(instrument.sample.file_name);
        snprintf(name, sizeof(name), "%s", instrument.sample.file_name);

        // a file without audio data
        if (fileSize <= sampleImportData->fileOffset)
        {
            return false;
        }
        // instruments with length != sample_data_size exception handling
        const uint32_t dataSize = fileSize - sampleImportData->fileOffset;
        if (instrument.sample.length == 0 ||
            (instrument.sample.length * 2 != dataSize && instrument.sample.length * 4 != dataSize))
        {
            instrument.sample.length = dataSize / 2;
        }
        fullFrames = instrument.sample.length;

        newFileManager.isPtiFileValid(srcSamplePath, isStereo, sampleImportData->fileOffset, fullFrames);
        isStereo = isStereo && newFileManager.getSampleMode() == FileManagerOperation::kLeftAndRight;
    }
    else
    {
        sampleImportData->ptiFile = false;

        auto [isOpen, fileHandle] =
          fileSystem->openFile(srcSamplePath, FileSystem::FileOpenMode::kRead);
        if (!isOpen)
        {
            return false;
        }
        strWavFileHeader sampleHead;
        const bool isValid = readHeader(&sampleHead, fileHandle) && checkSampleValid(sampleHead);
        const uint32_t fileAvailableBytes = fileSystem->getFileAvailable(fileHandle);
        sampleImportData->fileOffset = fileSystem->getFileSize(fileHandle) - fileAvailableBytes;
        fileSystem->closeFile(fileHandle);
        if (!isValid)
        {
            return false;
        }

        if (instrument.isActive == 0)
        {
            newFileManager.setDefaultActiveInstrument(&instrument);
        }

        if (importIsLofi)
        {
            instrument.tuneResample = -12;

            // trigger resampling in convertAudioData to target sampleRate
            // by faking source rate in inverse proportions
            sampleHead.sampleRate = (uint64_t)sampleHead.sampleRate * targetSampleRate / lofiSampleRate;
            sampleHead.byteRate = (uint64_t)sampleHead.byteRate * targetSampleRate / lofiSampleRate;
        }

        fillImportStruct(sampleImportData,
                         &sampleHead,
                         fileAvailableBytes,
                         sampleChannelMode,
                         importDataFrom,
                         importDataTo);
        newFileManager.copySampleNameWithoutExtension(name, sampleImportData->fileName, SAMPLE_NAME_SIZE);
        name[SAMPLE_NAME_SIZE] = 0;
        fullFrames = sampleImportData->destSampleCountPerChannel;
        isStereo = sampleImportData->destChannelCount == 2;
        newFileManager.completeLoadedInstrumentStruct(currentInstrument, true, fullFrames);
        if (fullFrames == 0)
        {
            return false;
        }
    }

    if (oldName[0] != 0)
    {
        snprintf(instrument.sample.file_name, sizeof(oldName), "%s", oldName);
    }
    else
    {
        banks::freeName(instrument.sample.file_name, SAMPLE_NAME_SIZE + 1, name, currentId);
    }

    const uint32_t totalBytes = fullFrames * (isStereo ? 4 : 2);
    sampleImportData->shouldStream =
      fullFrames > kStreamPreCacheFrames && isPlayModeStreamable(instrument.playMode) &&
      (importLoadMode == SampleLoadMode::kStream ||
       (importLoadMode == SampleLoadMode::kAuto && totalBytes >= kStreamThresholdBytes) ||
       (sampleImportData->ptiFile && instrument.isStreamPreferred()));
    instrument.setStreamPreferred(sampleImportData->shouldStream);

    return placeImportedSample(sampleImportData, fullFrames, isStereo);
}

void SampleImport::fillImportStruct(FileManagerOperation::SampleLoadData* sampleImportData,
                                    strWavFileHeader* sampleHead,
                                    uint32_t fileWaveDataSize,
                                    SampleChannelMode channelMode,
                                    uint16_t dataFrom,
                                    uint16_t dataTo)
{
    sampleImportData->sourceFormat = sampleHead->AudioFormat;
    sampleImportData->sourceChannelCount = sampleHead->numChannels;
    sampleImportData->sourceBitsPerSample = sampleHead->bitsPerSample;
    sampleImportData->sourceSampleRate = sampleHead->sampleRate;

    sampleImportData->sourceAllChannelBytesPerSample =
      (sampleHead->bitsPerSample / 8) * sampleHead->numChannels;

    sampleImportData->sourceBytesPerSec =
      sampleHead->sampleRate * sampleImportData->sourceAllChannelBytesPerSample;

    sampleImportData->highQualitySource =
      (sampleImportData->sourceBytesPerSec >= targetSampleRate * 1 * 2);

    uint32_t sourceSizeBytes = (fileWaveDataSize <= sampleHead->subchunk2Size)
                                 ? fileWaveDataSize
                                 : sampleHead->subchunk2Size;

    sampleImportData->sourceTotalSamplesCountPerChannel =
      sourceSizeBytes / sampleImportData->sourceAllChannelBytesPerSample;

    // import sample range implementation
    if ((dataFrom > 0 || dataTo < std::numeric_limits<uint16_t>::max()) && dataTo > dataFrom)
    {
        float start = (float)dataFrom / std::numeric_limits<uint16_t>::max();
        float end = (float)dataTo / std::numeric_limits<uint16_t>::max();

        sampleImportData->fileOffset +=
          ((uint32_t)(sampleImportData->sourceTotalSamplesCountPerChannel * start)) *
          sampleImportData->sourceAllChannelBytesPerSample;

        sampleImportData->sourceTotalSamplesCountPerChannel =
          sampleImportData->sourceTotalSamplesCountPerChannel * (end - start);
    }

    // conversion is always set if sample is not mono because even correct rate/format stereo
    // also need convert to two different buffers
    // TODO: optimize later conversion if sample is stereo but has correct other parameters to
    // only split between two buffers
    sampleImportData->conversion =
      sampleHead->bitsPerSample != 16 || sampleHead->numChannels != 1 ||
      sampleHead->AudioFormat != 1 || sampleHead->sampleRate != targetSampleRate;

    uint64_t samplesCount = (uint64_t)sampleImportData->sourceTotalSamplesCountPerChannel *
                            targetSampleRate / sampleHead->sampleRate;

    sampleImportData->destSampleCountPerChannel = (uint32_t)samplesCount;

    sampleImportData->destChannelCount =
      ((channelMode == kLeftAndRight) && (sampleHead->numChannels > 1)) ? 2 : 1;
}

bool SampleImport::loadSampleDataToMemeory(int idx,
                                           FileManagerOperation::SampleLoadData* sampleImportData)
{
    if (mtProject.instrument[idx].isActive != 1)
    {
        return true;
    }

    char srcSamplePath[PATCH_SIZE];
    snprintf(srcSamplePath,
             sizeof(srcSamplePath),
             "%s/%s",
             sampleImportData->filePath,
             sampleImportData->fileName);

    uint8_t loadStatus = fileTransferIdle;
    uint32_t currentSampleSamplesCount = 0;

    if (sampleImportData->ptiFile)
    {
        uint32_t offsetFromStruct =
          sampleImportData->fileOffset; // + (sizeof(strInstrumentFile) - sizeof(strInstrument));
        uint32_t sizeLimit =
          mtProject.instrument[idx].sample.length *
          ((newFileManager.isInstrumentStereo(idx) &&
            newFileManager.getSampleMode() == FileManagerOperation::kLeftAndRight)
             ? 4
             : 2);

        loadStatus = fileTransfer.loadInstrumentRawSampleDataToMemory(
          srcSamplePath,
          offsetFromStruct,
          (uint8_t*)mtProject.instrument[idx].sample.address,
          sizeLimit,
          currentSampleSamplesCount);
    }
    else
    {
        loadStatus = fileTransfer.loadSampleDataToMemory(
          sampleImportData, mtProject.instrument[idx].sample.address, targetSampleRate);
    }

    if (loadStatus == fileTransferEnd)
    {
        return true;
    }
    else if (loadStatus == fileTransferFileNoExist || loadStatus == fileTransferFileNoValid)
    {
        dropCurrent();
        nextFile();
        return true;
    }
    else if (loadStatus >= fileTransferError)
    {
        dropCurrent();
        stopOperationWithError(fmImportSamplesError);
    }

    return false;
}

bool SampleImport::saveStreamedImportSampleToWorkspace(
  int idx, FileManagerOperation::SampleLoadData* sampleImportData)
{
    if (mtProject.instrument[idx].isActive != 1)
    {
        return true;
    }

    char srcSamplePath[PATCH_SIZE];
    snprintf(srcSamplePath,
             sizeof(srcSamplePath),
             "%s/%s",
             sampleImportData->filePath,
             sampleImportData->fileName);

    char destPtiPath[PATCH_SIZE];
    snprintf(destPtiPath, sizeof(destPtiPath), cWorkspaceInstrumentFileFormatNew, currentId + 1);

    uint8_t transferStatus = fileTransferIdle;
    bool stereo = mtProject.sampleMemory[idx].isStereo;

    if (sampleImportData->ptiFile)
    {
        uint32_t sizeBytes = mtProject.instrument[idx].sample.length * (stereo ? 4 : 2);
        transferStatus = fileTransfer.copyRawDataBetweenFiles(srcSamplePath,
                                                              sampleImportData->fileOffset,
                                                              destPtiPath,
                                                              sizeof(strInstrumentFile),
                                                              sizeBytes);
    }
    else
    {
        transferStatus = fileTransfer.convertWaveToInstrumentFile(
          sampleImportData, destPtiPath, sizeof(strInstrumentFile), targetSampleRate);
    }

    if (transferStatus == fileTransferEnd)
    {
        voiceStreamManager.setupInstrumentStream(idx,
                                                 destPtiPath,
                                                 sizeof(strInstrumentFile),
                                                 mtProject.instrument[idx].sample.length,
                                                 stereo);
        return true;
    }
    else if (transferStatus == fileTransferFileNoExist ||
             transferStatus == fileTransferFileNoValid)
    {
        dropCurrent();
        nextFile();
        return true;
    }
    else if (transferStatus >= fileTransferError)
    {
        dropCurrent();
        stopOperationWithError(fmImportSamplesError);
    }

    return false;
}
