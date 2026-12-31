#ifndef FILEMANAGER_SAMPLEMEMORYRELOAD_H_
#define FILEMANAGER_SAMPLEMEMORYRELOAD_H_

#include "FileManagerOperation.h"

#include <stdint.h>

class SampleMemoryReload : public FileManagerOperation
{
  public:
    virtual void update() override;

    bool reload();

  private:
    enum SampleMemoryReloadStep
    {
        initStep,
        loadInstrumentStruct,
        finishStep,
    };

    SampleMemoryReloadStep operationStep;

    int currentInstrument;

    void sampleMemoryReloadInit();
    bool loadInstrStruct(int idx);
    void sampleMemoryReloadFinish();
};

#endif /* FILEMANAGER_SAMPLEMEMORYRELOAD_H_ */
