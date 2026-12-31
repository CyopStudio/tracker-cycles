#ifndef FILEMANAGER_WORKSPACEPROJECTLOAD_H_
#define FILEMANAGER_WORKSPACEPROJECTLOAD_H_

#include "../tidal/tidal_banks.h"
#include "FileManagerOperation.h"

#include <stdint.h>

class WorkspaceProjectLoad : public FileManagerOperation
{
  public:
    virtual void update() override;
    virtual float getProgress() override;

    bool openProjectFromWorkspace();

  private:
    enum WorkspaceProjectLoadStep
    {
        initStep,
        loadProjectFile,
        loadInstrumentStruct,
        loadInstrumentSample,
        loadPatternFile,
        finishStep,
    };

    WorkspaceProjectLoadStep operationStep;

    int currentInstrument;
    uint8_t sampleLoadStep;
    uint32_t currentInstrumentFileDataOffset;

    int currentSlot; // the engine slot an old .wav sample is converted in
    uint8_t present[(tc::kBankSounds + 7) / 8]; // instruments with a file, by id

    void loadProjectFromWorkspaceInit();
    void loadProjectFromWorkspaceFinish();

    void loadProjectFileFromWorkspace();

    void listInstruments();
    bool hasOldSample(int id);
    bool loadInstrStruct(int id);
};

#endif /* FILEMANAGER_WORKSPACEPROJECTLOAD_H_ */
