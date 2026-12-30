#ifndef FILEMANAGER_SAMPLEIMPORT_H_
#define FILEMANAGER_SAMPLEIMPORT_H_

#include "FileManagerOperation.h"
#include "wavHeaderReader.h"

#include <stdint.h>

class SampleImport : public FileManagerOperation
{
  public:
    virtual void update() override;
    virtual float getProgress() override;

    bool importSamplesToProject(const char* sourceDirPath,
                                char* const* sourceFileList,
                                uint16_t fileFrom,
                                uint16_t fileTo,
                                int instrument,
                                uint16_t dataFrom,
                                uint16_t dataTo,
                                bool isLofi,
                                SampleChannelMode sampleMode,
                                SampleLoadMode loadMode = SampleLoadMode::kRam);
    bool importSampleToProject(char* filePath,
                               char* fileName,
                               int instrument,
                               SampleChannelMode sampleMode);

  private:
    enum SampleImportStep
    {
        initStep,
        prepareFile,
        loadSampleData,
        saveInstrumentStructToWorkspace,
        saveInstrumentSampleToWorkspace,
        finishStep,
    };

    SampleImportStep operationStep;
    SampleLoadMode importLoadMode = SampleLoadMode::kRam;

    int currentInstrument;

    const char* importSourcePath = nullptr;
    char* const* importSourceList = nullptr;

    uint16_t importExplorerSlotFrom;
    uint16_t importExplorerSlotTo;

    // ids (core/tidal/tidal_banks.h); currentInstrument is the engine slot of currentId
    int importStartSlot;
    int importEndSlot;
    int currentId;

    uint16_t importDataFrom;
    uint16_t importDataTo;
    bool importIsLofi;
    SampleChannelMode sampleChannelMode;



    void nextFile();
    void finishCurrentFile();
    void dropCurrent();
    bool prepareCurrentFile(FileManagerOperation::SampleLoadData* sampleImportData);
    bool placeImportedSample(FileManagerOperation::SampleLoadData* sampleImportData, uint32_t fullFrames, bool isStereo);
    void fillImportStruct(
                          FileManagerOperation::SampleLoadData* sampleImportData,
                          strWavFileHeader* sampleHead,
                          uint32_t fileWaveDataSize,
                          SampleChannelMode channelMode,
                          uint16_t dataFrom,
                          uint16_t dataTo);

    bool loadSampleDataToMemeory(int idx, FileManagerOperation::SampleLoadData* sampleImportData);
    bool saveStreamedImportSampleToWorkspace(
      int idx, FileManagerOperation::SampleLoadData* sampleImportData);
};

#endif /* FILEMANAGER_SAMPLEIMPORT_H_ */
