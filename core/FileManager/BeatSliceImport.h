#ifndef FILEMANAGER_BEATSLICEIMPORT_H_
#define FILEMANAGER_BEATSLICEIMPORT_H_

#include "FileManagerOperation.h"
#include "Platform.h"

#include <stdint.h>

// Joins several WAV files into the sample of one instrument, with a slice at the start of each
// file, and sets the instrument to Beat Slice.
//
// The files are checked and the room for them is calculated before anything in the project is
// changed, so a selection that cannot be used leaves the target slot as it was.
class BeatSliceImport : public FileManagerOperation
{
  public:
    enum class Result : uint8_t
    {
        kOk,
        kNoUsableFiles,
        kNotEnoughMemory,
        kReadError,
        kSaveError,
    };

    virtual void update() override;
    virtual float getProgress() override;

    // The list and the path have to stay valid until the operation ends.
    bool start(const char* sourceDirPath,
               char* const* sourceFileList,
               uint16_t fileFrom,
               uint16_t fileTo,
               int instrument);

    Result getResult() const { return result; }
    uint8_t getSliceCount() const { return usedFilesCount; }
    uint8_t getSkippedFilesCount() const { return listedFilesCount - usedFilesCount; }

  private:
    enum class Step : uint8_t
    {
        kScanFiles,
        kPrepareInstrument,
        kLoadFiles,
        kSaveInstrument,
        kSaveSample,
    };

    Step step = Step::kScanFiles;
    Result result = Result::kOk;

    const char* dirPath = nullptr;
    char* const* fileList = nullptr;
    uint16_t firstFile = 0;
    uint8_t listedFilesCount = 0;
    uint8_t usedFilesCount = 0;
    uint8_t currentFile = 0;
    int id = 0;
    int slot = 0;

    bool stereo = false;
    uint32_t totalFrames = 0;
    uint32_t writtenFrames = 0;
    uint32_t sourceBytesLeft = 0;
    FileSystem::FileHandle sourceFile = nullptr;

    void scanNextFile();
    bool calculateLayout();
    void prepareInstrument();
    void loadNextPart();
    void finishFile();
    void saveSample();

    void setInstrumentName();
    void setSlices();
    void fail(Result reason);
    void releaseInstrument();
};

#endif /* FILEMANAGER_BEATSLICEIMPORT_H_ */
