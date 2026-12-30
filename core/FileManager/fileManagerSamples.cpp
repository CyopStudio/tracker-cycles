#include "fileManagerDefs.h"
#include "mtAudioEngine.h"
#include "mtStructs.h"

#include "AudioDataUtilities.h"
#include "VoiceStreamManager.h"
#include "fileManager.h"
#include "fileTransfer.h"
#include "instrumentFileValidation.h"

#include "elapsedMillis.h"
#include "log.h"

#include "../../tidal/core/sample_pool.h"
#include "../tidal/tidal_banks.h"

#include "interruptsControl.h"

#include <algorithm>
#include <string.h>

/*
#define READ_WRITE_BUFOR_SIZE 32640
extern uint8_t externalRamFileManagerSrcBuff[READ_WRITE_BUFOR_SIZE];
*/

//-------------------------------------------------------------------------------------------------
//-----------------------------------------   SAVE  -----------------------------------------------
//-------------------------------------------------------------------------------------------------
bool cFileManager::saveSampleDataToWorkspace(int idx)
{
    if (idx < 0 || idx >= kSampleInstrumentsCount)
    {
        return true;
    }
    if (mtProject.instrument[idx].isActive == 0)
    {
        return true;
    }

    if (mtProject.sampleMemory[idx].address[strSampleMemory::Channel::kLeft] == nullptr)
    {
        return true; // not in memory, so nothing in it is newer than the file
    }
    banks::audioChanged(banks::held(idx));

    sprintf(currentCopyDestPath, cWorkspaceInstrumentFileFormatNew, banks::fileNumber(idx));

    uint8_t* dataSourceAddress = (uint8_t*)mtProject.instrument[idx].sample.address;
    uint32_t dataSizeBytes = 0;

    if (isInstrumentStereo(idx))
    {
        dataSizeBytes = mtProject.instrument[idx].sample.length * 2 * 2;
    }
    else
    {
        dataSizeBytes = mtProject.instrument[idx].sample.length * 2;
    }

    if (mtProject.sampleMemory[idx].isStreamed)
    {
        const char* srcPath = voiceStreamManager.getInstrumentStreamPath(idx);
        if (srcPath && srcPath[0] != 0)
        {
            if (strcmp(srcPath, currentCopyDestPath) == 0 && isWorkspaceInstrumentPtiFileValid(idx))
            {
                return true;
            }

            if (strcmp(srcPath, currentCopyDestPath) != 0 && fileSystem->exists(srcPath))
            {
                if (!fileSystem->exists(currentCopyDestPath) ||
                    fileSystem->getFileSize(currentCopyDestPath) < sizeof(strInstrumentFile))
                {
                    changesFlags.instrument[idx] = 1;
                    saveInstrumentStructToWorkspace(idx);
                }

                auto [srcOpen, srcHandle] =
                  fileSystem->openFile(srcPath, FileSystem::FileOpenMode::kRead);
                if (srcOpen)
                {
                    auto [dstOpen, dstHandle] =
                      fileSystem->openFile(currentCopyDestPath, FileSystem::FileOpenMode::kWriteOpen);
                    if (dstOpen)
                    {
                        fileSystem->seekFile(mtProject.sampleMemory[idx].fileDataOffset, srcHandle);
                        fileSystem->seekFile(sizeof(strInstrumentFile), dstHandle);

                        uint8_t copyBuf[4096];
                        uint32_t remaining = dataSizeBytes;
                        while (remaining > 0)
                        {
                            uint32_t toRead = std::min<uint32_t>(remaining, sizeof(copyBuf));
                            int32_t bytesRead = fileSystem->readFile(copyBuf, toRead, srcHandle);
                            if (bytesRead <= 0)
                            {
                                break;
                            }
                            int32_t bytesWritten =
                              fileSystem->writeFile(copyBuf, bytesRead, dstHandle);
                            if (bytesWritten != bytesRead)
                            {
                                break;
                            }
                            remaining -= static_cast<uint32_t>(bytesRead);
                        }
                        fileSystem->closeFile(dstHandle);
                    }
                    fileSystem->closeFile(srcHandle);

                    if (mtProject.sampleMemory[idx].hasWaveformPeaks &&
                        mtProject.sampleMemory[idx].preCacheFrames > 0)
                    {
                        voiceStreamManager.rebindInstrumentStreamFile(
                          idx, currentCopyDestPath, sizeof(strInstrumentFile));
                    }
                    else
                    {
                        voiceStreamManager.setupInstrumentStream(
                          idx,
                          currentCopyDestPath,
                          sizeof(strInstrumentFile),
                          mtProject.instrument[idx].sample.length,
                          isInstrumentStereo(idx));
                    }
                    return true;
                }
            }
        }
        return true;
    }

    uint8_t saveStatus = fileTransfer.saveSampleRawDataToFile(
      dataSourceAddress, dataSizeBytes, currentCopyDestPath, sizeof(strInstrumentFile));

    if (saveStatus == fileTransferEnd)
    {
        return true;
    }
    else if (saveStatus == fileTransferFileNoValid)
    {
        changesFlags.instrument[idx] = 1;

        // do instrument struct save
        // Without the file there is nothing to write the sample into, and trying again
        // on the next update would fail the same way for ever.
        if (!saveInstrumentStructToWorkspace(idx))
        {
            stopOperationWithError(fmSaveError);
        }
    }
    else if (saveStatus >= fileTransferError)
    {
        stopOperationWithError(fmSaveError);
    }

    return false;
}

//------------------------------------------------------------------------------------------------------------------
//-----------------------------------------     XXXX
//-----------------------------------------------------------
//------------------------------------------------------------------------------------------------------------------
// Tracker Cycles: a sample can lie anywhere in sample memory (the stock code kept them packed
// in slot order). An instrument whose address is null has nothing in memory.

// Stops the notes that sound from [from, to).
void cFileManager::stopNotesFromMemory(const uint8_t* from, const uint8_t* to)
{
    for (playerEngine& track : instrumentPlayer)
    {
        for (uint8_t player = 0; player < playerEngine::kTidalPlayers; player++)
        {
            const uint8_t* address =
              reinterpret_cast<const uint8_t*>(track.tidalSampleAddress(player));
            if (address != nullptr && address >= from && address < to)
            {
                AudioNoInterrupts();
                track.tidalStop(player);
                AudioInterrupts();
            }
        }
    }
}

void cFileManager::setSampleAddress(int idx, uint8_t* address, bool stereo)
{
    int16_t* const left = reinterpret_cast<int16_t*>(address);
    int16_t* const right =
      (stereo && left != nullptr) ? left + mtProject.sampleMemory[idx].ramFrames : left;

    AudioNoInterrupts();
    mtProject.instrument[idx].sample.address = left;
    mtProject.sampleMemory[idx].address[strSampleMemory::Channel::kLeft] = left;
    mtProject.sampleMemory[idx].address[strSampleMemory::Channel::kRight] = right;
    AudioInterrupts();
}

void cFileManager::releaseSampleMemory(int idx)
{
    uint8_t* const address = reinterpret_cast<uint8_t*>(
      mtProject.sampleMemory[idx].address[strSampleMemory::Channel::kLeft]);
    const uint32_t size = getSampleMemorySize(idx, idx);

    setSampleAddress(idx, nullptr, false); // no new notes from here on
    if (address != nullptr)
    {
        stopNotesFromMemory(address, address + size);
    }
    refreshUsedMemory();
}

void cFileManager::releaseAllSampleMemory()
{
    for (int idx = 0; idx < kSampleInstrumentsCount; idx++)
    {
        setSampleAddress(idx, nullptr, false);
    }
    uint8_t* const pool = reinterpret_cast<uint8_t*>(externalRamSampleMemory);
    stopNotesFromMemory(pool, pool + SAMPLE_MEMORY_SIZE);
    mtProject.used_memory = 0;
}

void cFileManager::refreshUsedMemory()
{
    mtProject.used_memory = getSampleMemorySize(0, kSampleInstrumentsCount - 1);
}

// Gives the instrument a place in sample memory for sampleMemory[idx].ramFrames frames. Closes
// gaps when no free one is large enough, which stops the notes of the samples that are moved,
// and unloads what neither plays nor is on the page (banks::stays).
bool cFileManager::placeSample(int idx, bool stereo)
{
    uint8_t* const pool = reinterpret_cast<uint8_t*>(externalRamSampleMemory);
    const uint32_t size =
      mtProject.sampleMemory[idx].ramFrames * sizeof(int16_t) * (stereo ? 2 : 1);

    if (mtProject.sampleMemory[idx].address[strSampleMemory::Channel::kLeft] != nullptr)
    {
        releaseSampleMemory(idx);
    }

    banks::settle();
    bool stays[kSampleInstrumentsCount];
    for (int i = 0; i < kSampleInstrumentsCount; i++)
    {
        stays[i] = banks::stays(i);
    }

    while (true)
    {
        tc::PoolBlock blocks[kSampleInstrumentsCount];
        for (int i = 0; i < kSampleInstrumentsCount; i++)
        {
            blocks[i].size = getSampleMemorySize(i, i);
            blocks[i].needed = stays[i];
            blocks[i].used = banks::lastUsed(i);
            if (blocks[i].size > 0)
            {
                blocks[i].at = reinterpret_cast<uint8_t*>(
                                 mtProject.sampleMemory[i].address[strSampleMemory::Channel::kLeft]) -
                               pool;
            }
        }

        const tc::PoolStep step =
          tc::poolStep(blocks, kSampleInstrumentsCount, mtProject.max_memory, size);
        if (step.what == tc::PoolDo::Load)
        {
            setSampleAddress(idx, pool + step.at, stereo);
            refreshUsedMemory();
            return true;
        }
        if (step.what == tc::PoolDo::Evict)
        {
            banks::unload(step.block);
            continue;
        }
        if (step.what != tc::PoolDo::Copy && step.what != tc::PoolDo::Shift)
        {
            return false;
        }

        const tc::PoolBlock& moved = blocks[step.block];
        const bool movedStereo = isInstrumentStereo(step.block);
        const bool wasBlocked = isBlockedNoteOn[step.block];
        engine.setBlockedNoteOnFromInstrument(step.block);
        stopNotesFromMemory(pool + moved.at, pool + moved.at + moved.size);
        memmove(pool + step.at, pool + moved.at, moved.size);
        setSampleAddress(step.block, pool + step.at, movedStereo);
        if (!wasBlocked)
        {
            engine.clearBlockedNoteOnFromInstrument(step.block);
        }
    }
}

//------------------------------------------------------------------------------------------------------------------
//-----------------------------------------     XXXX
//-----------------------------------------------------------
//------------------------------------------------------------------------------------------------------------------
void cFileManager::completeLoadedInstrumentStruct(int idx, bool success, uint32_t samplesCount)
{
    if (success == false || samplesCount == 0)
    {
        releaseSampleMemory(idx);
        voiceStreamManager.clearInstrumentMetadata(idx);
        memset(mtProject.instrument[idx].sample.file_name, 0, SAMPLE_NAME_SIZE);
        mtProject.instrument[idx].isActive = 0;
        mtProject.instrument[idx].sample.length = 0;
        mtProject.instrument[idx].sample.wavetable_window_size = 0;
        refreshUsedMemory();

        return;
    }

    mtProject.instrument[idx].isActive = 1;
    mtProject.instrument[idx].sample.length = samplesCount;

    if (!mtProject.sampleMemory[idx].isStreamed && mtProject.sampleMemory[idx].ramFrames == 0)
    {
        mtProject.sampleMemory[idx].ramFrames = samplesCount;
        mtProject.sampleMemory[idx].preCacheFrames = samplesCount;
    }

    if (mtProject.instrument[idx].granular.grainLength > mtProject.instrument[idx].sample.length)
    {
        mtProject.instrument[idx].granular.grainLength = mtProject.instrument[idx].sample.length;
    }

    if (mtProject.instrument[idx].playMode == playModeWavetable)
    {
        mtProject.instrument[idx].sample.type = mtSampleTypeWavetable;
        uint32_t lastCurrentWindow = mtProject.instrument[idx].wavetableCurrentWindow;
        uint32_t lastWindowNumber = mtProject.instrument[idx].sample.wavetableWindowNumber;
        mtProject.instrument[idx].sample.wavetable_window_size =
          (mtProject.instrument[idx].sample.length >=
           mtProject.instrument[idx].sample.wavetable_window_size)
            ? mtProject.instrument[idx].sample.wavetable_window_size
            : mtProject.instrument[idx].sample.length;

        //*******************************wavetable window size moze byc tylko potęgą 2
        // Jezeli length nie jest potega 2 trzeba go zrownac do najwiekszej mozliwej potegi 2
        uint16_t localMask = 2048;
        // A size above the largest window, as a damaged or foreign instrument file can
        // hold, may have no bit that the mask reaches, and the loop below would not end.
        if (mtProject.instrument[idx].sample.wavetable_window_size > localMask)
        {
            mtProject.instrument[idx].sample.wavetable_window_size = localMask;
        }
        while (!(mtProject.instrument[idx].sample.wavetable_window_size & localMask))
        {
            if ((mtProject.instrument[idx].sample.wavetable_window_size == 0))
            {
                break;
            }
            localMask >>= 1;
        }

        mtProject.instrument[idx].sample.wavetable_window_size &= localMask;
        //**************************************************************************

        mtProject.instrument[idx].sample.wavetableWindowNumber =
          mtProject.instrument[idx].sample.wavetable_window_size
            ? mtProject.instrument[idx].sample.length /
                mtProject.instrument[idx].sample.wavetable_window_size
            : 0;

        mtProject.instrument[idx].wavetableCurrentWindow =
          mapClamped<int>(lastCurrentWindow,
                          0,
                          lastWindowNumber - 1,
                          0,
                          mtProject.instrument[idx].sample.wavetableWindowNumber - 1);
    }
}

uint32_t cFileManager::getSampleMemorySize(int fromSlot, int toSlot)
{
    if (fromSlot > toSlot)
    {
        return 0;
    }

    uint32_t samplesSize = 0;

    for (int instrSlot = fromSlot; instrSlot <= toSlot; instrSlot++)
    {
        if (mtProject.instrument[instrSlot].isActive == 1 &&
            mtProject.sampleMemory[instrSlot].address[strSampleMemory::Channel::kLeft] != nullptr)
        {
            uint32_t ramFrames =
              mtProject.sampleMemory[instrSlot].isStreamed
                ? mtProject.sampleMemory[instrSlot].ramFrames
                : (mtProject.sampleMemory[instrSlot].ramFrames > 0
                     ? mtProject.sampleMemory[instrSlot].ramFrames
                     : mtProject.instrument[instrSlot].sample.length);

            samplesSize += tc::poolRound(ramFrames * 2 * (isInstrumentStereo(instrSlot) ? 2 : 1));
        }
    }

    return samplesSize;
}

uint32_t cFileManager::getWaveSizeAndHederIfValid(const char* fileName, strWavFileHeader& header)
{
    header = {};

    uint8_t nameLen = strlen(fileName);
    if (nameLen < 5)
    {
        return 0;
    }

    if (((fileName[nameLen - 1] != 'V') && (fileName[nameLen - 1] != 'v')) ||
        ((fileName[nameLen - 2] != 'A') && (fileName[nameLen - 2] != 'a')) ||
        ((fileName[nameLen - 3] != 'W') && (fileName[nameLen - 3] != 'w')) ||
        (fileName[nameLen - 4] != '.'))
    {
        return 0;
    }

    if (!fileSystem->exists(fileName))
    {
        return 0;
    }

    auto [isOpen, fileHandle] = fileSystem->openFile(fileName, FileSystem::FileOpenMode::kRead);

    if (!isOpen)
    {
        return 0;
    }

    if (!readHeader(&header, fileHandle))
    {
        fileSystem->closeFile(fileHandle);
        return 0;
    }

    uint32_t fileWaveDataSize = fileSystem->getFileAvailable(fileHandle);

    fileSystem->closeFile(fileHandle);

    if (!checkSampleValid(header)) // stereo is valid too
    {
        return 0;
    }

    return fileWaveDataSize;
}

// gives raw size of data part of wave file
uint32_t cFileManager::getWaveSizeIfValid(const char* filename)
{
    strWavFileHeader sampleHeader;

    return getWaveSizeAndHederIfValid(filename, sampleHeader);
}

uint32_t cFileManager::getWaveSizeAfterConversion(const char* filename,
                                                  bool countStereo,
                                                  bool* outIsStereo)
{
    if (outIsStereo != nullptr)
    {
        *outIsStereo = false;
    }

    strWavFileHeader sampleHeader = {};

    uint32_t wavDataSize = getWaveSizeAndHederIfValid(filename, sampleHeader);
    if (wavDataSize == 0 || sampleHeader.sampleRate == 0)
    {
        return 0;
    }

    uint16_t allChannelBytesPerOneSample =
      (sampleHeader.bitsPerSample / 8) * sampleHeader.numChannels;
    if (allChannelBytesPerOneSample == 0)
    {
        return 0;
    }

    uint32_t wavDataSizeBytes =
      (wavDataSize <= sampleHeader.subchunk2Size) ? wavDataSize : sampleHeader.subchunk2Size;

    uint32_t totalSamplesCountPerChannel = wavDataSizeBytes / allChannelBytesPerOneSample;

    uint64_t samplesCount =
      (uint64_t)totalSamplesCountPerChannel * targetSampleRate / sampleHeader.sampleRate;

    bool isStereo = (countStereo && sampleHeader.numChannels >= 2);
    if (outIsStereo != nullptr)
    {
        *outIsStereo = isStereo;
    }

    return samplesCount * (isStereo ? 4 : 2);
}

uint32_t cFileManager::getInstrumentSampleSizeIfValid(const char* filename, bool* outIsStereo)
{
    if (outIsStereo != nullptr)
    {
        *outIsStereo = false;
    }

    uint8_t wav_len = strlen(filename);
    if (wav_len < 5)
        return 0;

    if (((filename[wav_len - 1] != 'I') && (filename[wav_len - 1] != 'i')) ||
        ((filename[wav_len - 2] != 'T') && (filename[wav_len - 2] != 't')) ||
        ((filename[wav_len - 3] != 'P') && (filename[wav_len - 3] != 'p')) ||
        (filename[wav_len - 4] != '.'))
        return 0;

    if (!fileSystem->exists(filename))
        return 0;

    auto [isOpen, fileHandle] =
      fileSystem->openFile(filename, FileSystem::FileOpenMode::kRead, &wavfile);
    if (!isOpen)
    {
        return 0;
    }

    uint32_t fileSize = fileSystem->getFileSize(wavfile);
    strInstrumentFile instrumentFile;
    memset(&instrumentFile, 0, sizeof(instrumentFile));
    int32_t bytesRead = fileSystem->readFile(&instrumentFile, sizeof(instrumentFile), wavfile);
    fileSystem->closeFile(wavfile, false);

    if (bytesRead < 0)
        return 0;

    InstrumentFileValidation::Result validation;
    if (!InstrumentFileValidation::validate((const uint8_t*)&instrumentFile,
                                            bytesRead,
                                            fileSize,
                                            sizeof(strInstrument),
                                            INSTRUMENT_FILE_VERSION,
                                            validation))
    {
        return 0;
    }

    uint32_t dataSize = fileSize - validation.dataOffset;
    if (outIsStereo != nullptr)
    {
        uint32_t sampleLen = instrumentFile.instrumentDataAndHeader.instrument.sample.length;
        *outIsStereo = stereoSampleMode && sampleLen > 0 && dataSize == sampleLen * 4;
    }

    return dataSize;
}
