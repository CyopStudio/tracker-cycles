#pragma once
// The synth module's screen (SYNTH_MODULE images only), in place of the pattern editor.
// See docs/synth_module.md.
#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "SynthModule.h"
#include "core/modulesBase.h"
#include "display.h"

#include <array>

class SynthModuleScreen : public ModuleBase
{
  public:
    void update() override;
    void start(uint32_t options) override;
    void stop() override;
    void initDisplayControls() override;
    void destroyDisplayControls() override {}

    void moveRow(int by);
    void moveColumn(int by);
    void change(int by);
    void save();
    void allNotesOff();
    void testNote(bool on);

  private:
    enum Column
    {
        kEngine,
        kChannel,
        kPatch,
        kVoices,
        kLevel,
        kNotes,
        kColumns
    };
    static constexpr int kEditable = kNotes; // the last column only shows
    static constexpr int kTextLength = 48;

    void writeCells();
    void showColumn(int column);
    void showSelection();
    void showTitle();

    hControl lists[kColumns];
    hControl headers[kColumns];
    hControl label[8];
    hControl bgLabel;
    hControl frameControl;
    strFrameData frameData;
    strList listData[kColumns];
    char text[kColumns][SynthModule::kSlots][kTextLength];
    char* lines[kColumns][SynthModule::kSlots];
    char title[48];

    int row = 0;
    int column = kPatch;
    int testing = -1; // the engine that plays the test note
    bool unsaved = false;
    std::array<uint32_t, SynthModule::kSlots> notesSeen{};
    std::array<uint32_t, SynthModule::kSlots> noteMs{};
    float cpu = 0; // percent of the time between audio blocks
    uint32_t cellsMs = 0;
    uint32_t titleMs = 0;
};

extern SynthModuleScreen synthModuleScreen;
#endif
