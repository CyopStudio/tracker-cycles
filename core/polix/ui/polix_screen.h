// tracker-polix: the Polix screen (Shift + Pattern, plan D8). Interface::modules[14].
//
// Pads (4 rows x 12, columns 1-8 = stages 1-8):
//   row 1  pitch slider    hold pad(s) + jog = move the "slider" by scale degrees
//   row 2  pulse count     tap = +1 (wraps), hold + jog
//   row 3  gate type       tap = next type, hold + jog
//   row 4  EDIT lane       the lane picked with Up/Down (Slide, Skip, Pitch, Gate, Ratchet,
//                          Probability, Accum, CV) of the selected track: tap toggles, hold + jog
// Jog alone edits the EDIT lane of the selected stage (Left/Right; Up/Down pick the lane);
// Shift + jog = coarse. Delete clears the EDIT lane value of the selected (or held) stages.
// Play = tracker transport. Hold Note / Instr + jog = CTRL 1 / CTRL 2 knob (any page).
// Screen buttons: TRK 1, TRK 2, Stages, Track, MOD, Global, Run, Reset.
// Track / Global / MOD pages (polix_params): Up/Down pick a row, jog changes it, Delete resets it.
// MOD page pads: row 1 stage value (hold + jog; tap toggles gate lanes), row 2 ramp, row 3
// select lane 1-8, row 4 mute lane 1-8. Left/Right pick the lane.
// Function pads (row 1, columns 9-12): LOOPY, mute TRK 1, mute TRK 2, mute all MOD lanes.
// Loopy mode: pad row 1 = hold 1 or 2 stages to loop them (running), or play a stage (Stage
// Player, stopped); LOOPY again while holding (or leaving the screen) latches, LOOPY unlatches.
// Function pad row 2, column 12: PRESETS page (pads = 4 banks x 8 slots, Left/Right = banks 1-4 /
// 5-8; tap = load per Load Delay, Shift + tap = save, hold + Delete = clear).
// Shift + PRESETS: Chain page (pads = presets: tap appends a link / the same again adds a repeat,
// jog = repeats, mute pads = link mutes, Insert / Delete links, Shift + Delete clears; pads rows
// 3-4 columns 9-12 = 8 chain slots: tap load, Shift + tap save, hold + Delete clear; the RAND pad
// turns the chain on / off). SCALE pad (row 3, column 9): Scale page with a piano keyboard on
// pad rows 2-3 (user scales), Copy = copy the scale into a user slot (Left/Right pick it).
// Function pads row 2, columns 9-11: RAND, MORPH, UNDO for the current page (Stages: the EDIT
// lane, Shift = the panel rows; Track: the settings; MOD: the lane's values).
// Copy (hold): press a source pad, then target pads in the same row; Copy + TRK 1/2 copies a
// track's stage lanes (Stages page) or settings (Track page).
// Layout and gestures are a first cut (decided as we go, D4).
#pragma once

#include "core/modulesBase.h"
#include "elapsedMillis.h"

class cPolixScreen : public ModuleBase
{
  public:
    void update() override;
    void start(uint32_t options) override;
    void stop() override;
    void initDisplayControls() override;
    void destroyDisplayControls() override {}

    // input (called from the static handlers)
    void onPad(uint8_t pad, uint8_t state);
    void onJog(int16_t delta);
    void onScreenButton(uint8_t button);
    void onArrow(uint8_t button);
    void onDelete();
    void onInsert();
    void onCopyButton();

    void requestRefresh() { dirty = true; }
    uint32_t refreshStamp() const { return static_cast<uint32_t>(refreshTimer); }

  private:
    void refreshView();
    void refreshLabels();
    void refreshPads();

    hControl label[8] = {};
    hControl bgLabel = -1;
    hControl view = -1;
    elapsedMillis refreshTimer;
    bool dirty = true;
    uint32_t lastSignature = 0;
    uint32_t lastFooter = 0;
    uint32_t lastPresets = 0;
    uint8_t padLevel[48] = {};
    uint64_t heldPads = 0;
    bool jogged = false; // a pad was held while the jog moved: no tap action on release
};

extern cPolixScreen polixScreen;
