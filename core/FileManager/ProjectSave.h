#ifndef FILEMANAGER_PROJECTSAVE_H_
#define FILEMANAGER_PROJECTSAVE_H_

#include "FileManagerOperation.h"
#include "mtStructs.h"

#include <stdint.h>

class ProjectSave : public FileManagerOperation
{
  public:
    virtual void update() override;
    virtual float getProgress() override;

    bool saveProject(char* projectPathToSave, char* projectNameToSave);

  private:
    enum ProjectSaveStep
    {
        initStep,
        copyProjectFile,
        copyPatternFiles,
        copyInstrumentFiles,
        finishStep,
    };

    ProjectSaveStep operationStep;

    int currentInstrument;
    int currentPattern;
    uint8_t copyStep;

    // the project that was open when the save began (empty: never saved)
    char sourcePath[PATCH_SIZE] = { 0 };
    char sourceName[PROJECT_NAME_SIZE] = { 0 };

    bool isIncrementalSave = false;
    char** existingInstrumentsList = nullptr;
    uint32_t existingInstrumentsSizeOut = 0;

    void saveProjectInit();
    void copyProject();
    bool copyPaterns(int& idx);
    bool copyInstruments(int idx, uint8_t& copyState);
    void saveProjectFinish();

    void listProjectExistingInstruments(const char* folder);
    void clearExistingInstrumentList();
    void operationError();

};

#endif /* FILEMANAGER_PROJECTSAVE_H_ */
