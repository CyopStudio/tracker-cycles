#include "BeatSliceImport.h"

#include "AudioDataUtilities.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"
#include "mtAudioEngine.h"
#include "mtStructs.h"
#include "util_string.h"
#include "wavChunkScan.h"

#include <cr_section_macros.h>

#include <algorithm>
#include <cstring>
#include <numeric>

extern uint8_t externalRamFileManagerSrcBuff[READ_WRITE_BUFOR_SIZE];

namespace
{
struct SourceFile
{
    uint32_t dataOffset;
    uint32_t dataBytes; // whole frames only
    uint32_t sampleRate;
    uint32_t bytesPerPart; // read and converted at once
    uint32_t firstFrame;   // position in the joined sample
    uint32_t frames;       // length in the joined sample
    uint16_t channels;
    uint16_t bitsPerSample;
    uint16_t format;
    uint8_t listIndex;
};

__NOINIT(EXTERNAL_RAM) SourceFile sourceFiles[MAX_SLICE_NUMBER];

uint32_t getBytesPerFrame(const SourceFile& file)
{
    return (uint32_t)(file.bitsPerSample / 8) * file.channels;
}

uint32_t getConvertedFrames(const SourceFile& file, uint32_t sourceBytes)
{
    return (uint64_t)(sourceBytes / getBytesPerFrame(file)) * targetSampleRate / file.sampleRate;
}

// A part that is a whole number of frames at both sample rates leaves no rounding error, so the
// parts of a resampled file join without a jump. Unusual rates have no such part that fits.
uint32_t calculateBytesPerPart(const SourceFile& file)
{
    const uint32_t maxFrames = READ_WRITE_BUFOR_SIZE / getBytesPerFrame(file);
    const uint32_t exactFrames = file.sampleRate / std::gcd(file.sampleRate, targetSampleRate);
    const uint32_t frames =
      exactFrames <= maxFrames ? maxFrames - maxFrames % exactFrames : maxFrames;

    return frames * getBytesPerFrame(file);
}

uint32_t calculateFrames(const SourceFile& file)
{
    return file.dataBytes / file.bytesPerPart * getConvertedFrames(file, file.bytesPerPart) +
           getConvertedFrames(file, file.dataBytes % file.bytesPerPart);
}
} // namespace

bool BeatSliceImport::start(const char* sourceDirPath,
                            char* const* sourceFileList,
                            uint16_t fileFrom,
                            uint16_t fileTo,
                            uint8_t instrumentSlot)
{
    if (newFileManager.getStatus() != fmIdle ||
        newFileManager.getCurrentOperation() != fmNoOperation)
    {
        return false;
    }
    if (sourceDirPath == nullptr || sourceFileList == nullptr || fileTo < fileFrom ||
        fileTo - fileFrom >= MAX_SLICE_NUMBER || instrumentSlot >= kSampleInstrumentsCount)
    {
        return false;
    }

    dirPath = sourceDirPath;
    fileList = sourceFileList;
    firstFile = fileFrom;
    listedFilesCount = fileTo - fileFrom + 1;
    slot = instrumentSlot;

    usedFilesCount = 0;
    currentFile = 0;
    stereo = false;
    totalFrames = 0;
    writtenFrames = 0;
    sourceFile = nullptr;
    result = Result::kOk;
    step = Step::kScanFiles;

    newFileManager.setStatus(fmImportingBeatSlices);
    newFileManager.setCurrentOperation(fmImportBeatSlices);
    return true;
}

void BeatSliceImport::update()
{
    switch (step)
    {
        case Step::kScanFiles: scanNextFile(); break;
        case Step::kPrepareInstrument: prepareInstrument(); break;
        case Step::kLoadFiles: loadNextPart(); break;
        case Step::kSaveInstrument:
        {
            setSlices();
            newFileManager.setInstrumentStructChanged(slot);
            if (newFileManager.saveInstrumentStructToWorkspace(slot))
            {
                fileTransfer.clearBytesComplited();
                step = Step::kSaveSample;
            }
            else
            {
                fail(Result::kSaveError);
            }
            break;
        }
        case Step::kSaveSample: saveSample(); break;
        default: fail(Result::kReadError); break;
    }
}

float BeatSliceImport::getProgress()
{
    constexpr float kScanShare = 0.1f;
    constexpr float kLoadShare = 0.5f;
    constexpr float kSaveShare = 1.0f - kScanShare - kLoadShare;

    switch (step)
    {
        case Step::kScanFiles: return kScanShare * currentFile / listedFilesCount;
        case Step::kPrepareInstrument: return kScanShare;
        case Step::kLoadFiles: return kScanShare + kLoadShare * writtenFrames / totalFrames;
        case Step::kSaveInstrument: return kScanShare + kLoadShare;
        case Step::kSaveSample:
        {
            const float saved = (float)fileTransfer.getBytesComplited() /
                                ((float)totalFrames * sizeof(int16_t) * (stereo ? 2 : 1));
            return kScanShare + kLoadShare + kSaveShare * std::min(saved, 1.0f);
        }
        default: return 1.0f;
    }
}

//=================================================================================================
//=================================================================================================
void BeatSliceImport::scanNextFile()
{
    if (currentFile >= listedFilesCount)
    {
        if (usedFilesCount == 0)
        {
            fail(Result::kNoUsableFiles);
        }
        else if (!calculateLayout())
        {
            fail(Result::kNotEnoughMemory);
        }
        else
        {
            step = Step::kPrepareInstrument;
        }
        return;
    }

    const uint8_t listIndex = currentFile++;
    const char* fileName = fileList[firstFile + listIndex];
    if (!hasFileExtension(fileName, "wav"))
    {
        return;
    }

    char path[PATCH_SIZE];
    snprintf(path, sizeof(path), "%s/%s", dirPath, fileName);

    auto [isOpen, fileHandle] = fileSystem->openFile(path, FileSystem::FileOpenMode::kRead);
    if (!isOpen)
    {
        return;
    }

    wavChunkScan::Info info;
    const bool isScanned = wavChunkScan::scan(
      fileSystem->getFileSize(fileHandle),
      [this, handle = fileHandle](uint32_t offset, uint8_t* buffer, uint32_t size)
      {
          return fileSystem->seekFile(offset, handle) &&
                 fileSystem->readFile(buffer, size, handle) == (int32_t)size;
      },
      info);
    fileSystem->closeFile(fileHandle);

    strWavFileHeader header{};
    header.waveId = WAVEID;
    header.AudioFormat = info.format;
    header.numChannels = info.channels;
    header.sampleRate = info.sampleRate;
    header.bitsPerSample = info.bitsPerSample;
    if (!isScanned || !checkSampleValid(header))
    {
        return;
    }

    SourceFile& file = sourceFiles[usedFilesCount];
    file.dataOffset = info.dataOffset;
    file.sampleRate = info.sampleRate;
    file.channels = info.channels;
    file.bitsPerSample = info.bitsPerSample;
    file.format = info.format;
    file.listIndex = listIndex;
    file.dataBytes = info.dataBytes - info.dataBytes % getBytesPerFrame(file);
    file.bytesPerPart = calculateBytesPerPart(file);
    file.frames = calculateFrames(file);
    if (file.frames == 0)
    {
        return;
    }

    if (file.channels == 2 && newFileManager.getSampleMode() == kLeftAndRight)
    {
        stereo = true;
    }
    usedFilesCount++;
}

// A slice point is a 16-bit fraction of the sample length, so in a long sample it cannot point at
// every frame. Silence longer than one such step in front of each file keeps the slice point of
// the file from falling into the end of the file before it.
bool BeatSliceImport::calculateLayout()
{
    uint64_t audioFrames = 0;
    for (uint8_t i = 0; i < usedFilesCount; i++)
    {
        audioFrames += sourceFiles[i].frames;
    }

    const uint32_t bytesPerFrame = sizeof(int16_t) * (stereo ? 2 : 1);
    const uint32_t usedByOthers =
      newFileManager.getSampleMemorySize(0, kSampleInstrumentsCount - 1) -
      newFileManager.getSampleMemorySize(slot, slot);
    const uint32_t freeBytes =
      mtProject.max_memory > usedByOthers ? mtProject.max_memory - usedByOthers : 0;

    if (audioFrames * bytesPerFrame > freeBytes)
    {
        return false;
    }

    const uint32_t gapFrames = 2 * (uint32_t)(audioFrames / MAX_16BIT) + 6;
    const uint64_t allFrames = audioFrames + (uint64_t)(usedFilesCount - 1) * gapFrames;
    if (allFrames * bytesPerFrame > freeBytes)
    {
        return false;
    }

    uint32_t position = 0;
    for (uint8_t i = 0; i < usedFilesCount; i++)
    {
        sourceFiles[i].firstFrame = position;
        position += sourceFiles[i].frames + gapFrames;
    }

    totalFrames = (uint32_t)allFrames;
    return true;
}

void BeatSliceImport::prepareInstrument()
{
    engine.setBlockedInstrument(slot);

    strInstrument& instrument = mtProject.instrument[slot];
    const uint32_t oldSize = newFileManager.getSampleMemorySize(slot, slot);

    if (instrument.isActive == 0)
    {
        newFileManager.setDefaultActiveInstrument(&instrument);
    }

    instrument.playMode = playModeBeatSlice;
    instrument.sample.type = mtSampleTypeWaveFile;
    instrument.tuneResample = 0; // may be left from a low quality import
    instrument.setStreamPreferred(false);
    setInstrumentName();

    newFileManager.completeLoadedInstrumentStruct(slot, true, totalFrames);
    newFileManager.setInstrumentSampleAddress(slot, stereo ? 2 : 1, totalFrames);

    const uint32_t newSize = newFileManager.getSampleMemorySize(slot, slot);
    newFileManager.moveSampleMemory(newFileManager.calcFirstSlotToMoveInMemory(slot + 1),
                                    (int32_t)newSize - (int32_t)oldSize);
    mtProject.used_memory = newFileManager.getSampleMemorySize(0, kSampleInstrumentsCount - 1);

    currentFile = 0;
    writtenFrames = 0;
    step = Step::kLoadFiles;
}

void BeatSliceImport::loadNextPart()
{
    if (currentFile >= usedFilesCount)
    {
        step = Step::kSaveInstrument;
        return;
    }

    const SourceFile& file = sourceFiles[currentFile];
    int16_t* const left = mtProject.sampleMemory[slot].address[strSampleMemory::Channel::kLeft];
    int16_t* const right = mtProject.sampleMemory[slot].address[strSampleMemory::Channel::kRight];

    if (sourceFile == nullptr)
    {
        char path[PATCH_SIZE];
        snprintf(path, sizeof(path), "%s/%s", dirPath, fileList[firstFile + file.listIndex]);

        auto [isOpen, fileHandle] = fileSystem->openFile(path, FileSystem::FileOpenMode::kRead);
        if (!isOpen)
        {
            fail(Result::kReadError);
            return;
        }
        sourceFile = fileHandle;
        if (!fileSystem->seekFile(file.dataOffset, sourceFile))
        {
            fail(Result::kReadError);
            return;
        }

        // the silence in front of the file
        const uint32_t gapFrames = file.firstFrame - writtenFrames;
        memset(left + writtenFrames, 0, gapFrames * sizeof(int16_t));
        if (stereo)
        {
            memset(right + writtenFrames, 0, gapFrames * sizeof(int16_t));
        }
        writtenFrames = file.firstFrame;
        sourceBytesLeft = file.dataBytes;
    }

    const uint32_t bytesToRead = std::min(sourceBytesLeft, file.bytesPerPart);
    const int32_t bytesRead =
      fileSystem->readFile(externalRamFileManagerSrcBuff, bytesToRead, sourceFile);
    if (bytesRead < 0)
    {
        fail(Result::kReadError);
        return;
    }

    ConversionConfig conversion{};
    conversion.inputData = externalRamFileManagerSrcBuff;
    conversion.inputSize = bytesRead;
    conversion.outPtrL = left + writtenFrames;
    // As in a stock import, a mono project takes the left channel of a stereo file.
    conversion.outPtrR = (stereo && file.channels == 2) ? right + writtenFrames : nullptr;
    conversion.sourceChannelCount = file.channels;
    conversion.sourceBitsPerSample = file.bitsPerSample;
    conversion.sourceSampleRate = file.sampleRate;
    conversion.sourceFormat = file.format;
    conversion.destSampleRate = targetSampleRate;

    const uint32_t framesConverted = convertAudioData(conversion);
    if (stereo && file.channels == 1)
    {
        memcpy(right + writtenFrames, left + writtenFrames, framesConverted * sizeof(int16_t));
    }
    writtenFrames += framesConverted;
    sourceBytesLeft -= bytesRead;

    // A short read is the end of the file; what is missing becomes silence.
    if (sourceBytesLeft == 0 || (uint32_t)bytesRead < bytesToRead)
    {
        finishFile();
    }
}

void BeatSliceImport::finishFile()
{
    const SourceFile& file = sourceFiles[currentFile];
    const uint32_t endFrame = file.firstFrame + file.frames;

    if (writtenFrames < endFrame)
    {
        for (int16_t* channel : mtProject.sampleMemory[slot].address)
        {
            memset(channel + writtenFrames, 0, (endFrame - writtenFrames) * sizeof(int16_t));
        }
        writtenFrames = endFrame;
    }

    fileSystem->closeFile(sourceFile);
    sourceFile = nullptr;
    currentFile++;
}

void BeatSliceImport::saveSample()
{
    if (newFileManager.saveSampleDataToWorkspace(slot))
    {
        engine.clearBlockedInstrument(slot);
        newFileManager.setStatus(fmImportSamplesEnd);
        newFileManager.setCurrentOperation(fmNoOperation);
    }
    else if (newFileManager.getCurrentOperation() != fmImportBeatSlices)
    {
        // The save failed and ended the operation. The instrument is loaded and can be played.
        result = Result::kSaveError;
        engine.clearBlockedInstrument(slot);
    }
}

//=================================================================================================
//=================================================================================================
// The instrument is named after the folder of its first file. Files in the root of the card have
// no folder, so their instrument gets the name of the first file.
void BeatSliceImport::setInstrumentName()
{
    const char* const firstName = fileList[firstFile + sourceFiles[0].listIndex];

    // The names in the list can come with a path of their own.
    char folderPath[PATCH_SIZE];
    snprintf(folderPath, sizeof(folderPath), "%s/%s", dirPath, firstName);
    *strrchr(folderPath, '/') = '\0';
    const char* folderName = strrchr(folderPath, '/');
    folderName = (folderName != nullptr) ? folderName + 1 : folderPath;

    char baseName[SAMPLE_NAME_SIZE + 1];
    if (folderName[0] != '\0')
    {
        snprintf(baseName, sizeof(baseName), "%s", folderName);
    }
    else
    {
        newFileManager.copySampleNameWithoutExtension(baseName, firstName, SAMPLE_NAME_SIZE);
    }

    auto isNameTaken = [this](const char* name)
    {
        for (int i = 0; i < kSampleInstrumentsCount; i++)
        {
            if (i != slot && mtProject.instrument[i].isActive &&
                strcmp(mtProject.instrument[i].sample.file_name, name) == 0)
            {
                return true;
            }
        }
        return false;
    };

    // Several instruments can come from one folder: "kit", "kit 2", "kit 3"
    char* const name = mtProject.instrument[slot].sample.file_name;
    snprintf(name, SAMPLE_NAME_SIZE + 1, "%s", baseName);
    for (int number = 2; number <= kSampleInstrumentsCount && isNameTaken(name); number++)
    {
        constexpr int kSuffixLen = 3;
        snprintf(name,
                 SAMPLE_NAME_SIZE + 1,
                 "%.*s %d",
                 (int)SAMPLE_NAME_SIZE - kSuffixLen,
                 baseName,
                 number);
    }
}

void BeatSliceImport::setSlices()
{
    strInstrument& instrument = mtProject.instrument[slot];

    memset(instrument.slices, 0, sizeof(instrument.slices));
    for (uint8_t i = 0; i < usedFilesCount; i++)
    {
        instrument.slices[i] =
          (uint16_t)((uint64_t)sourceFiles[i].firstFrame * MAX_16BIT / totalFrames);
    }
    instrument.sliceNumber = usedFilesCount;
    instrument.selectedSlice = 0;
    instrument.slicePlayThru = 0;
}

void BeatSliceImport::fail(Result reason)
{
    if (sourceFile != nullptr)
    {
        fileSystem->closeFile(sourceFile);
        sourceFile = nullptr;
    }
    if (step == Step::kLoadFiles || step == Step::kSaveInstrument)
    {
        releaseInstrument();
    }

    result = reason;
    stopOperationWithError(fmImportSamplesError);
}

// Empties the slot and closes the gap in sample memory, as after a delete.
void BeatSliceImport::releaseInstrument()
{
    const uint32_t size = newFileManager.getSampleMemorySize(slot, slot);

    newFileManager.completeLoadedInstrumentStruct(slot, false);
    engine.clearBlockedInstrument(slot);
    newFileManager.moveSampleMemory(newFileManager.calcFirstSlotToMoveInMemory(slot + 1),
                                    -(int32_t)size);
    mtProject.used_memory = newFileManager.getSampleMemorySize(0, kSampleInstrumentsCount - 1);
}
