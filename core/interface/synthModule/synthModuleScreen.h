#pragma once
// The synth module's screens (SYNTH_MODULE images only), in place of the pattern editor: a mixer of
// the 8 synths, and a screen for one of them. See docs/synth_module.md.
#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "SynthModule.h"
#include "core/modulesBase.h"
#include "display.h"
#include "synthModuleDraw.h"

#include <array>
#include <string>

class SynthModuleScreen : public ModuleBase
{
  public:
    // For Interface::activateModule. 0 is the mixer.
    static uint32_t optionsForSynth(int slot) { return slot + 1; }

    void update() override;
    void start(uint32_t options) override;
    void stop() override;
    void initDisplayControls() override;
    void destroyDisplayControls() override {}

    // The keys Fn1 to Fn4 (0..3), on any screen.
    void shortcut(int key, uint8_t state);

  private:
    // The buttons under the synth's screen: two pages, and the last button of each goes to the other.
    enum Field
    {
        kCutoff,
        kResonance,
        kReverb,
        kDelay,
        kLevel,
        kPan,
        kLoad,
        kMore,

        kVoices,
        kChannel,
        kEngine,
        kPatch,
        kEdit,
        kSave,
        kNotesOff,
        kBack,
        kFields
    };
    static constexpr int kButtons = 8;
    static constexpr int kPictures = 5;

    void setButtons();
    void showMixer();
    void showSynth(int slot);
    void showTitle();
    void refreshMixer(bool all);
    void refreshSynth(bool all);
    void refreshButtons(bool all);
    void refreshPicture(int picture);
    void measure();

    void screenButton(int button, uint8_t state);
    void pressScreenButton(int button);
    void instrButton(uint8_t state);
    void shiftButton(uint8_t state);
    void noteButton(uint8_t state);
    void testButton(uint8_t state);
    void modeButton(uint8_t button);
    void pad(uint8_t which, uint8_t state);
    void releasePads();
    void selectSynth(int which);
    void holdButton(bool& held, uint8_t state);
    void changeVoices(int slot, int by);
    void fxButton(int which, uint8_t state);
    void arrow(int x, int y);
    void moveCursor(int x, int y);
    void moveField(int by);
    void change(int by);

    [[nodiscard]] bool canChange(int field) const;
    void fieldText(int field, synthModuleDraw::Buttons::Button& button) const;
    void act(int field);
    void chooseEngine(int by);
    void applyEngine();
    void save();
    void saveSetup(const std::string& folder);
    void saveSetupAs();
    void openSetup();
    void allNotesOff();
    void playTest(int which, int key);
    void transposeTest(int by);
    void stopTest();
    // The one that changes, or kFields for a parameter of the patch.
    [[nodiscard]] int shownField() const;
    void showField(int which, int newSpot = SynthModuleView::kNoSpot);
    void loadPatch();
    void editPatch();

    std::array<hControl, SynthModule::kSlots> strips;
    std::array<hControl, kPictures> pictures;
    hControl buttonRow;
    std::array<strCanvasData, SynthModule::kSlots> stripCanvas;
    std::array<strCanvasData, kPictures> pictureCanvas;
    strCanvasData buttonCanvas;
    std::array<synthModuleDraw::Strip, SynthModule::kSlots> stripViews;
    synthModuleDraw::Synth synthView;
    synthModuleDraw::Buttons buttonView;
    char title[80] = {};
    char load[40] = {}; // on the right of the title

    int slot = 0;           // the synth that is selected
    bool oneSynth = false;  // its own screen rather than the mixer
    int field = kCutoff;
    int spot = SynthModuleView::kNoSpot; // where the cursor is above the buttons, if it is
    std::array<int, 2> pageField = { kCutoff, kVoices }; // the last one on each page
    int mixerField = kLevel; // or kReverb, kDelay
    bool shift = false;
    bool instr = false;
    bool instrUsed = false; // together with a screen button
    bool testHeld = false; // the button for the test note: held, as the next three
    bool note = false;
    bool mute = false;
    bool solo = false;
    int fxHeld = -1;         // kReverb or kDelay
    bool fxBack = false;     // letting go of it returns to the field before
    int fxBefore = kLevel;
    int fxSpotBefore = SynthModuleView::kNoSpot;
    int testing = -1;       // the slot that plays the test note
    int testingNote = 0;
    std::array<int8_t, 48> padNotes{}; // of the pads that are held; -1 = it isn't
    int engineChoice = -1;  // about to be loaded
    uint32_t engineMs = 0;
    bool unsaved = false;
    std::array<uint32_t, SynthModule::kSlots> notesSeen{};
    std::array<uint32_t, SynthModule::kSlots> noteMs{};
    std::array<float, SynthModule::kSlots> meters{};
    float cpu = 0; // percent of the time between audio blocks
    uint32_t refreshMs = 0;
    uint32_t titleMs = 0;
};

extern SynthModuleScreen synthModuleScreen;
#endif
