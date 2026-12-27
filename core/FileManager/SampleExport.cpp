#include "SampleExport.h"

#include "TrackerImpl.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "mtStructs.h"

#include <algorithm>
#include <stdio.h>

static constexpr uint32_t kBlockFrames = 512;

void SampleExport::update()
{
    if (savedLength >= soundLength)
    {
        finish();
        return;
    }

    const uint32_t frames = std::min(kBlockFrames, soundLength - savedLength);
    const uint32_t bytes = frames * channelCount * sizeof(int16_t);
    uint32_t written = 0;

    if (channelCount == 1)
    {
        written = fileSystem->writeFile(&channel[0][savedLength], bytes, file);
    }
    else
    {
        int16_t* const interleaved = new int16_t[frames * 2];
        for (uint32_t i = 0; i < frames; i++)
        {
            interleaved[2 * i] = channel[0][savedLength + i];
            interleaved[2 * i + 1] = channel[1][savedLength + i];
        }
        written = fileSystem->writeFile(interleaved, bytes, file);
        delete[] interleaved;
    }

    if (written != bytes)
    {
        // Card full or pulled out.
        fileSystem->closeFile(file, false);
        stopOperationWithError(fmSaveRecordedError);
        return;
    }

    savedLength += frames;
}

void SampleExport::finish()
{
    const uint32_t dataSize = channelCount * soundLength * sizeof(int16_t);

    strWavFileHeader header{};
    header.chunkId = 0x46464952; // "RIFF"
    header.chunkSize = dataSize + 36;
    header.waveId = WAVEID;          // "WAVE"
    header.subchunk1Id = 0x20746d66; // "fmt "
    header.subchunk1Size = 16;
    header.AudioFormat = 1;
    header.numChannels = channelCount;
    header.sampleRate = 44100;
    header.bitsPerSample = 16;
    header.byteRate = header.sampleRate * header.numChannels * (header.bitsPerSample / 8);
    header.blockAlign = header.numChannels * (header.bitsPerSample / 8);
    header.subchunk2Id = 0x61746164; // "data"
    header.subchunk2Size = dataSize;

    fileSystem->seekFile(0, file);
    fileSystem->writeFile(&header, sizeof(header), file);
    fileSystem->closeFile(file, false);

    newFileManager.setStatus(fmSaveRecordedSoundEnd);
    newFileManager.setCurrentOperation(fmNoOperation);
}

float SampleExport::getProgress()
{
    return soundLength ? (float)savedLength / (float)soundLength : 1.0f;
}

bool SampleExport::start(const char* filePath,
                         const char* fileName,
                         const int16_t* leftChannel,
                         const int16_t* rightChannel,
                         uint32_t length)
{
    if (newFileManager.getStatus() != fmIdle ||
        newFileManager.getCurrentOperation() != fmNoOperation)
    {
        return false;
    }

    if (!fileSystem->exists(filePath))
    {
        fileSystem->mkdir(0, filePath);
    }

    char fullPath[PATCH_SIZE];
    snprintf(fullPath, sizeof(fullPath), "%s/%s.wav", filePath, fileName);
    if (fileSystem->exists(fullPath))
    {
        fileSystem->remove(fullPath);
    }

    auto [isOpen, fileHandle] =
      fileSystem->openFile(fullPath, FileSystem::FileOpenMode::kWriteCreateNew, &file);
    (void)fileHandle;
    if (!isOpen)
    {
        return false;
    }

    // The header is written last, when the data is complete.
    fileSystem->seekFile(sizeof(strWavFileHeader), file);

    channel[0] = leftChannel;
    channel[1] = rightChannel;
    channelCount = (leftChannel == rightChannel) ? 1 : 2;
    soundLength = length;
    savedLength = 0;

    newFileManager.setStatus(fmSavingRecordedSound);
    newFileManager.setCurrentOperation(fmSaveRecordedSound);
    return true;
}
