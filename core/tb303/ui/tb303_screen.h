#pragma once

// The screen of the TB303, instead of the instrument editor while the synth is the current
// instrument (Interface::activateModule). Arrows pick a parameter, the jog changes it, Delete
// resets it, the pads play. Screen keys: Load and Save a patch; Params = back from the patches.
#ifdef FEATURE_TB303

#include "core/modulesBase.h"
#include "elapsedMillis.h"

class Tb303Screen : public ModuleBase
{
  public:
    void update() override;
    void start(uint32_t options) override;
    void stop() override;
    void initDisplayControls() override;
    void destroyDisplayControls() override {}

    void onJog(int value);
    void onArrow(uint8_t button);
    void onScreenButton(uint8_t button);
    void onDelete();
    void onInstrument(uint8_t state);
    void onParams();

  private:
    void refresh();
    void change(int steps);
    void setButtons();

    hControl label[8] = {};
    hControl background = -1;
    hControl grid = -1;
    hControl graphs = -1;
    elapsedMillis timer;
};

extern Tb303Screen tb303Screen;

#endif
