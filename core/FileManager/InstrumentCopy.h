#ifndef FILEMANAGER_INSTRUMENTCOPY_H_
#define FILEMANAGER_INSTRUMENTCOPY_H_

#include "FileManagerOperation.h"

#include <stdint.h>

// Tracker Cycles: copies one instrument to another place in the project, in any bank, from file
// to file. The copy is loaded like any other instrument, when something needs it.
class InstrumentCopy : public FileManagerOperation
{
  public:
    virtual void update() override;
    virtual float getProgress() override;

    bool copyInstrument(int from, int to);

  private:
    int source;
    int dest;
    bool isStarted;
    uint32_t offset;
    uint32_t bytes;

    bool start();
};

#endif /* FILEMANAGER_INSTRUMENTCOPY_H_ */
