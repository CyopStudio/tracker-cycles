#ifndef FILEMANAGER_INSTRUMENTDELETE_H_
#define FILEMANAGER_INSTRUMENTDELETE_H_

#include "FileManagerOperation.h"

#include <stdint.h>

class InstrumentDelete : public FileManagerOperation
{
  public:
    virtual void update() override;

    bool deleteInstruments(int instrumentSlotFrom, int instrumentSlotTo);

  private:
    enum InstrumentDeleteStep
    {
        initStep,
        deleteSampleFiles,
        manageMemory,
        finishStep,
    };

    InstrumentDeleteStep operationStep;

    int deleteStartIdx;
    int deleteEndIdx;

    void deleteInstrumentInit();
    void deleteSamples();
    void deleteInstrumentFinish();
};

#endif /* FILEMANAGER_INSTRUMENTDELETE_H_ */
