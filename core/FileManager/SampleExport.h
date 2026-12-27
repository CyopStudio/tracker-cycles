#ifndef FILEMANAGER_SAMPLEEXPORT_H_
#define FILEMANAGER_SAMPLEEXPORT_H_

#include "FileManagerOperation.h"

#include "Platform.h"

#include <stdint.h>

// Writes a sample from memory to a 16 bit WAV file on the SD card, one block
// per update() so the UI and the audio keep running (Sample Editor, export).
// Cut down from CE's RecordingSave: the recorder it belonged to is gone.
class SampleExport : public FileManagerOperation
{
  public:
    virtual void update() override;
    virtual float getProgress() override;

    // The two addresses are the same for a mono sample.
    bool start(const char* filePath,
               const char* fileName,
               const int16_t* leftChannel,
               const int16_t* rightChannel,
               uint32_t length);

  private:
    void finish();

    FileSystem::FileHandle file = nullptr;
    const int16_t* channel[2]{};
    uint8_t channelCount = 1;
    uint32_t soundLength = 0;
    uint32_t savedLength = 0;
};

#endif /* FILEMANAGER_SAMPLEEXPORT_H_ */
