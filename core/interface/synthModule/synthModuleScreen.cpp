#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "synthModuleScreen.h"

#include "Platform.h"
#include "Profiler.h"
#include "Synth.h"
#include "SynthModuleDevice.h"
#include "TrackerImpl.h"
#include "core/interface.h"
#include "core/interfaceMenuPopup.h"
#include "core/interfacePopups.h"
#include "core/songTimer.h"
#include "fileBrowser/GlobalFileBrowser.h"
#include "instrumentEditor/instrumentEditor.h"
#include "mtPadBoard.h"
#include "mtPadsBacklight.h"
#include "mtStructs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

SynthModuleScreen synthModuleScreen;

namespace
{
constexpr uint32_t kRefreshMs = 60;
constexpr uint32_t kTitleMs = 500;
constexpr uint32_t kNoteLightMs = 150;
constexpr uint32_t kEngineMs = 700; // from the last turn to loading the engine
constexpr float kMeterFall = 0.8f;  // each refresh
constexpr uint32_t kMasterEffects = 1 << 8; // the first page of Master
constexpr uint8_t kSetupNameLength = 24; // fits the title
constexpr float kMeterSteps = 95;   // no need to draw smaller changes

#ifdef TRACKER_MINI
constexpr uint8_t kTestButton = interfaceButtonMiniMiddle;
#else
constexpr uint8_t kTestButton = interfaceButtonPlay;
#endif

enum Picture
{
    kWave,
    kFilter,
    kSendLevels,
    kEnvelopes,
    kLfos,
};
constexpr void (*kDrawPicture[])(const void*) = {
    synthModuleDraw::wave,      synthModuleDraw::filter, synthModuleDraw::sends,
    synthModuleDraw::envelopes, synthModuleDraw::lfos,
};

int pictureOf(const SynthModuleView& view, int spot)
{
    return spot < SynthModuleView::kTypeSpot        ? kWave
           : spot < SynthModuleView::kReverbSpot    ? kFilter
           : spot < SynthModuleView::kEnvelopeSpots ? kSendLevels
           : spot >= SynthModuleView::kMasterSpots  ? kLfos
           : spot >= SynthModuleView::kKitDrumSpots ? kFilter
           : spot >= SynthModuleView::kPadSpots     ? kEnvelopes
           : (spot >= SynthModuleView::kLfoSpots && spot < SynthModuleView::kDrumSpots) ||
                 spot >= view.lastPanel()
             ? kLfos
             : kEnvelopes; // or the drums
}

void showMenu(uint8_t state)
{
    if (state == buttonPress)
    {
        mtMenuPopup.showModulePopup(&synthModuleScreen);
    }
    else if (state == buttonRelease)
    {
        mtMenuPopup.hideModulePopup(&synthModuleScreen);
    }
}

// The patch browser, which plays the patch under the cursor. The browser goes back to its caller
// before it says what was chosen, and leaving it ends the edit; so onConfirm and onCancel may have
// to begin another.
struct PatchChoice
{
    int slot = 0;
    std::string loaded; // the file that the synth has now; empty = its patch from before
    std::string before;
    bool modified = false;
    bool wasEdited = false;

    static Synth& synth() { return TrackerImpl::getInstance()->getSynth(); }

    bool load(const std::string& path)
    {
        if (path.empty() || synthModule().editedSlot() != slot)
        {
            return false;
        }
        if (path == loaded)
        {
            return true;
        }
        modified = true;
        loaded.clear();
        if (!synth().loadPatchByPath(0, path))
        {
            return false;
        }
        loaded = path;
        return true;
    }
    void play(bool on) { synth().triggerTestNote(0, cInstrumentEditor::kSynthPreviewNote2, on); }
    void confirm(const std::string& path)
    {
        if (path == loaded)
        {
            return;
        }
        const bool ok = synthModuleBeginEdit(slot) && load(path);
        synthModuleEndEdit();
        if (!ok)
        {
            mtPopups.show(0, "Error loading patch");
            cancel();
        }
    }
    void cancel()
    {
        if ((!modified && !wasEdited) || !synthModuleBeginEdit(slot))
        {
            return;
        }
        if (modified)
        {
            synth().loadPatchFromWorkspace(0, before);
        }
        if (wasEdited)
        {
            synth().setPatchDirty(0);
        }
        synthModuleEndEdit();
    }
};
}

// ---------------------------------------------------------------- screens

void SynthModuleScreen::initDisplayControls()
{
    static_assert(std::size(kDrawPicture) == kPictures);
    synthModuleDraw::setTheme(display.getTheme());

    auto create = [](strCanvasData& canvas, void (*draw)(const void*), const void* view)
    {
        canvas = { draw, view };
        strControlProperties properties;
        properties.style = 0;
        properties.data = &canvas;
        return display.createControl<cCanvas>(&properties);
    };
    for (int i = 0; i < SynthModule::kSlots; i++)
    {
        strips[i] = create(stripCanvas[i], synthModuleDraw::strip, &stripViews[i]);
    }
    for (int i = 0; i < kPictures; i++)
    {
        pictures[i] = create(pictureCanvas[i], kDrawPicture[i], &synthView);
    }
    buttonRow = create(buttonCanvas, synthModuleDraw::buttons, &buttonView);
}

void SynthModuleScreen::start(uint32_t options)
{
    moduleRefresh = 1;
    synthModuleStart();

    songTimer.hide();
    titleBar->show(true);
    title[0] = '\0';
    load[0] = '\0';

    shift = buttons->isButtonPressed(interfaceButtonShift);
    instr = buttons->isButtonPressed(interfaceButtonInstr);
    instrUsed = instr;
    testHeld = buttons->isButtonPressed(kTestButton); // it chose something elsewhere
    padNotes.fill(-1);
    note = false;
    mute = false;
    solo = false;
    fxHeld = -1;
    setButtons();
    if (options >= 1 && options <= SynthModule::kSlots)
    {
        showSynth(static_cast<int>(options) - 1);
    }
    else
    {
        showMixer();
    }
}

void SynthModuleScreen::stop()
{
    stopTest();
    releasePads();
    applyEngine();
    synthModule().watch(-1);
    moduleRefresh = 0;
}

void SynthModuleScreen::setButtons()
{
    ip->clearButtonsRange(interfaceButton0, interfaceButton32);
    ip->setPotObj(interfacePot0, [](int16_t value) { synthModuleScreen.change(value); });
    for (uint8_t button = interfaceButton0; button <= interfaceButton7; button++)
    {
        ip->setButtonObj(button,
                         [](uint8_t which, uint8_t state)
                         { synthModuleScreen.screenButton(which - interfaceButton0, state); });
    }
    ip->setButtonObj(interfaceButtonLeft, buttonPress, [] { synthModuleScreen.arrow(-1, 0); });
    ip->setButtonObj(interfaceButtonRight, buttonPress, [] { synthModuleScreen.arrow(1, 0); });
    ip->setButtonObj(interfaceButtonUp, buttonPress, [] { synthModuleScreen.arrow(0, 1); });
    ip->setButtonObj(interfaceButtonDown, buttonPress, [] { synthModuleScreen.arrow(0, -1); });
    ip->setButtonObj(interfaceButtonNote, [](uint8_t state) { synthModuleScreen.noteButton(state); });
    ip->setButtonObj(interfaceButtonDelete,
                     [](uint8_t state) { synthModuleScreen.holdButton(synthModuleScreen.mute, state); });
    ip->setButtonObj(interfaceButtonInsert,
                     [](uint8_t state) { synthModuleScreen.holdButton(synthModuleScreen.solo, state); });
    ip->setButtonObj(interfaceButtonFx1,
                     [](uint8_t state) { synthModuleScreen.fxButton(kReverb, state); });
    ip->setButtonObj(interfaceButtonFx2,
                     [](uint8_t state) { synthModuleScreen.fxButton(kDelay, state); });
    ip->setButtonObj(interfaceButtonInstr, [](uint8_t state) { synthModuleScreen.instrButton(state); });
    ip->setButtonObj(interfaceButtonShift, [](uint8_t state) { synthModuleScreen.shiftButton(state); });
    ip->setButtonObj(kTestButton, [](uint8_t state) { synthModuleScreen.testButton(state); });
#ifdef TRACKER_MINI
    ip->setButtonObj(interfaceButtonMiniMenu, showMenu);
#else
    for (uint8_t button : { interfaceButtonPattern,
                            interfaceButtonParams,
                            interfaceButtonSampleLoad,
                            interfaceButtonSampleEdit,
                            interfaceButtonFile,
                            interfaceButtonMaster,
                            interfaceButtonConfig })
    {
        ip->setButtonObj(
          button, buttonPress, [](uint8_t which) { synthModuleScreen.modeButton(which); });
    }
    ip->setPadsGlobal([](uint8_t which, uint8_t state, int16_t)
                      { synthModuleScreen.pad(which, state); });
#endif
}

void SynthModuleScreen::showMixer()
{
    applyEngine();
    oneSynth = false;
    synthModule().watch(-1);
    for (hControl picture : pictures)
    {
        display.setControlHide(picture);
        display.refreshControl(picture);
    }
    refreshMixer(true);
    refreshButtons(true);
    showTitle();
    display.synchronizeRefresh();
}

void SynthModuleScreen::showSynth(int newSlot)
{
    applyEngine();
    stopTest();
    releasePads();
    oneSynth = true;
    slot = newSlot;
    synthView = {};
    synthModule().watch(slot);
    for (hControl strip : strips)
    {
        display.setControlHide(strip);
        display.refreshControl(strip);
    }
    refreshSynth(true);
    if (!canChange(field))
    {
        field = canChange(kCutoff) ? kCutoff : kReverb;
    }
    refreshButtons(true);
    showTitle();
    display.synchronizeRefresh();
}

void SynthModuleScreen::update()
{
    const uint32_t now = platform->getTimer()->millis();
    Profiler::AudioProcessorUsage usage{};
    Profiler::getInstance()->getAudioProcessingUsagePercent(usage);
    cpu += (static_cast<float>(usage.last) - cpu) / 32.0f;
    if (testHeld && !buttons->isButtonPressed(kTestButton))
    {
        testButton(buttonRelease); // the menu had the buttons when it was let go
    }
    if (engineChoice >= 0 && now - engineMs >= kEngineMs)
    {
        applyEngine();
    }
    if (now - refreshMs >= kRefreshMs)
    {
        refreshMs = now;
        measure();
        if (oneSynth)
        {
            refreshSynth(false);
        }
        else
        {
            refreshMixer(false);
        }
        refreshButtons(false);
    }
    if (now - titleMs >= kTitleMs)
    {
        titleMs = now;
        showTitle();
    }
}

// ---------------------------------------------------------------- what they show

void SynthModuleScreen::measure()
{
    SynthModule& module = synthModule();
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        meters[s] = std::max(module.takePeak(s), meters[s] * kMeterFall);
        const uint32_t notes = module.noteCount(s);
        if (notes != notesSeen[s])
        {
            notesSeen[s] = notes;
            noteMs[s] = refreshMs;
        }
    }
}

// Shows only the strips on which something has changed.
void SynthModuleScreen::refreshMixer(bool all)
{
    const SynthModule& module = synthModule();
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        synthModuleDraw::Strip now;
        now.index = s;
        now.selected = s == slot;
        now.playable = module.state(s) == SynthModule::SlotState::kReady && module.voices(s) > 0;
        switch (module.state(s))
        {
            case SynthModule::SlotState::kLoading: now.status = "loading..."; break;
            case SynthModule::SlotState::kMissing: now.status = "not on the SD card"; break;
            case SynthModule::SlotState::kReady:
                now.status = module.voices(s) > 0 ? nullptr : "off";
                break;
        }
        snprintf(now.engine, sizeof(now.engine), "%s", module.name(s));
        snprintf(now.patch, sizeof(now.patch), "%s", module.patchName(s).c_str());
        now.edited = module.edited(s);
        now.muted = module.muted(s);
        now.soloed = module.soloed(s);
        now.audible = module.audible(s);
        now.bar = mixerField == kReverb  ? synthModuleDraw::Bar::kReverb
                  : mixerField == kDelay ? synthModuleDraw::Bar::kDelay
                                         : synthModuleDraw::Bar::kLevel;
        now.level = module.level(s);
        now.meter = std::round(std::min(meters[s], 1.0f) * kMeterSteps) / kMeterSteps;
        now.note = module.noteCount(s) > 0 ? module.lastNote(s) : -1;
        now.noteOn = module.noteHeld(s) || (notesSeen[s] > 0 && refreshMs - noteMs[s] < kNoteLightMs);
        now.reverb = module.reverb(s);
        now.delay = module.delay(s);
        if (all || !(now == stripViews[s]))
        {
            stripViews[s] = now;
            display.setControlShow(strips[s]);
            display.refreshControl(strips[s]);
        }
    }
}

void SynthModuleScreen::refreshPicture(int picture)
{
    display.setControlShow(pictures[picture]);
    display.refreshControl(pictures[picture]);
}

void SynthModuleScreen::refreshSynth(bool all)
{
    SynthModule& module = synthModule();
    auto& view = synthView;
    std::array<bool, kPictures> changed;
    changed.fill(all);
    auto set = [&](auto& value, auto now, int picture)
    {
        if (value != now)
        {
            value = now;
            changed[picture] = true;
        }
    };

    const uint32_t before = view.view.signature;
    view.view.choose(spot);
    view.view.read(module, slot);
    if (view.view.signature != before)
    {
        changed[kWave] = changed[kFilter] = changed[kEnvelopes] = changed[kLfos] = true;
    }
    set(view.showEngines, (spot < 0 && field == kEngine) || engineChoice >= 0, kLfos);
    if (spot >= 0 && module.state(slot) == SynthModule::SlotState::kReady &&
        synthModuleDraw::spotRect(view, spot).w == 0)
    {
        spot = SynthModuleView::kNoSpot; // the engine that came doesn't have it
    }
    if (view.spot != spot)
    {
        for (const int which : { view.spot, spot })
        {
            if (which >= 0)
            {
                changed[pictureOf(view.view, which)] = true;
            }
        }
        view.spot = spot;
    }
    float peak = 0;
    if (module.takeScope(view.wave, peak))
    {
        view.hasWave = true;
        changed[kWave] = true;
    }
    set(view.muted, module.muted(slot), kWave);
    set(view.soloed, module.soloed(slot), kWave);
    const auto lit = [&] { return view.view.kit && view.noteOn ? view.note : -1; };
    const int litBefore = lit();
    set(view.note, module.noteCount(slot) > 0 ? module.lastNote(slot) : -1, kWave);
    set(view.noteOn, module.noteHeld(slot) || (notesSeen[slot] > 0 && refreshMs - noteMs[slot] < kNoteLightMs), kWave);
    changed[kEnvelopes] = changed[kEnvelopes] || lit() != litBefore; // the pad that plays
    set(view.reverb, module.reverb(slot), kSendLevels);
    set(view.delay, module.delay(slot), kSendLevels);
    set(view.level, module.level(slot), kSendLevels);
    set(view.meter, std::round(std::min(meters[slot], 1.0f) * kMeterSteps) / kMeterSteps, kSendLevels);

    if (view.showEngines)
    {
        const int count = static_cast<int>(synth->getSynthTypes().size());
        set(view.engineCount, count, kLfos);
        int current = engineChoice;
        for (int i = 0; i < count && current < 0; i++)
        {
            if (synth->getInstrumentTypeName(i) == module.name(slot))
            {
                current = i;
            }
        }
        set(view.engine, std::max(current, 0), kLfos);
        if (changed[kLfos])
        {
            const int first = view.firstEngine();
            for (int i = 0; i < std::min(count, synthModuleDraw::Synth::kEngines); i++)
            {
                snprintf(view.engines[i],
                         sizeof(view.engines[i]),
                         "%s",
                         synth->getInstrumentTypeName(first + i).c_str());
            }
        }
    }

    for (int i = 0; i < kPictures; i++)
    {
        if (changed[i])
        {
            refreshPicture(i);
        }
    }
}

void SynthModuleScreen::refreshButtons(bool all)
{
    synthModuleDraw::Buttons now;
    const int page = field / kButtons * kButtons;
    for (int i = 0; i < kButtons; i++)
    {
        auto& button = now.buttons[i];
        if (instr)
        {
            button.name = synthModule().name(i);
            snprintf(button.value, sizeof(button.value), "open");
            button.selected = i == slot;
        }
        else if (mute || solo)
        {
            button.selected = mute ? synthModule().muted(i) : synthModule().soloed(i);
            button.name = synthModule().name(i);
            snprintf(button.value,
                     sizeof(button.value),
                     "%s",
                     mute ? (button.selected ? "unmute" : "mute") : (button.selected ? "unsolo" : "solo"));
        }
        else if (note)
        {
            const int voices = synthModule().voices(i);
            button.name = synthModule().name(i);
            snprintf(button.value, sizeof(button.value), voices == 1 ? "%d voice" : "%d voices", voices);
            button.selected = i == slot;
        }
        else if (oneSynth)
        {
            fieldText(page + i, button);
            button.selected = spot < 0 && page + i == field;
            button.enabled = page + i > kResonance || canChange(page + i);
        }
        else if (shift)
        {
            static constexpr const char* kSetupNames[] = { "Save", "Notes off", "Save as", "Load" };
            button.name = i < 4 ? kSetupNames[i] : "";
            snprintf(button.value, sizeof(button.value), "%s", i == 2 || i == 3 ? "setup" : "");
        }
        else if (mixerField != kLevel)
        {
            button.name = mixerField == kReverb ? "Reverb" : "Delay";
            snprintf(button.value,
                     sizeof(button.value),
                     "%d",
                     mixerField == kReverb ? synthModule().reverb(i) : synthModule().delay(i));
            button.selected = i == slot;
        }
        else
        {
            button.name = "Channel";
            snprintf(button.value, sizeof(button.value), "%d", synthModule().channel(i));
            button.selected = i == slot;
        }
    }
    if (all || !(now == buttonView))
    {
        buttonView = now;
        display.setControlShow(buttonRow);
        display.refreshControl(buttonRow);
    }
}

void SynthModuleScreen::fieldText(int which, synthModuleDraw::Buttons::Button& button) const
{
    static constexpr const char* kNames[kFields] = {
        "Cutoff", "Resonance", "Reverb", "Delay", "Level", "Pan",  "Load",      "More",
        "Voices", "Channel",   "Engine", "Patch", "Edit",  "Save", "Notes off", "More",
    };
    const SynthModule& module = synthModule();
    using Own = SynthModuleView::Own;
    const Own own = synthView.view.own;
    button.name = which == kCutoff && own == Own::kPiano  ? "Tone"
                  : which == kCutoff && own == Own::kFm    ? "FM"
                  : which == kResonance && own == Own::kFm ? "Feedback"
                                                           : kNames[which];
    auto number = [&](int value) { snprintf(button.value, sizeof(button.value), "%d", value); };
    auto text = [&](const char* value) { snprintf(button.value, sizeof(button.value), "%s", value); };
    switch (which)
    {
        case kCutoff: text(canChange(which) ? synthView.view.filter.cutoff.text : "-"); break;
        case kResonance: text(canChange(which) ? synthView.view.filter.resonance.text : "-"); break;
        case kMore: text("1/2"); break;
        case kBack: text("2/2"); break;
        case kReverb: number(module.reverb(slot)); break;
        case kDelay: number(module.delay(slot)); break;
        case kLevel: number(module.level(slot)); break;
        case kPan:
        {
            const int pan = module.pan(slot);
            snprintf(button.value,
                     sizeof(button.value),
                     pan == 0 ? "C" : pan < 0 ? "L%d" : "R%d",
                     std::abs(pan));
            break;
        }
        case kVoices:
            module.voices(slot) > 0 ? number(module.voices(slot)) : text("off");
            break;
        case kChannel: number(module.channel(slot)); break;
        case kEngine:
            text(engineChoice >= 0 ? synth->getInstrumentTypeName(engineChoice).c_str()
                                   : module.name(slot));
            break;
        case kPatch:
            snprintf(button.value,
                     sizeof(button.value),
                     module.patchIndex(slot) >= 0 ? "%d" : "-",
                     module.patchIndex(slot));
            break;
        default: break;
    }
}

void SynthModuleScreen::showTitle()
{
    const SynthModule& module = synthModule();
    char value[sizeof(title)];
    if (oneSynth)
    {
        const char* patch = "";
        std::string name;
        switch (module.state(slot))
        {
            case SynthModule::SlotState::kLoading: patch = "loading..."; break;
            case SynthModule::SlotState::kMissing: patch = "not on the SD card"; break;
            case SynthModule::SlotState::kReady:
                name = module.patchName(slot);
                patch = name.c_str();
                break;
        }
        snprintf(value,
                 sizeof(value),
                 "%d  %s  %.40s%s",
                 slot + 1,
                 module.name(slot),
                 patch,
                 module.edited(slot) ? "*" : "");
    }
    else
    {
        const std::string& setup = synthModuleSetup();
        snprintf(value,
                 sizeof(value),
                 "%.40s%s",
                 setup.empty() ? "Synth module" : setup.c_str() + setup.find_last_of('/') + 1,
                 unsaved ? "*" : "");
    }
    if (strcmp(title, value) != 0)
    {
        strcpy(title, value);
        titleBar->setTitle(title);
    }

    int voices = 0;
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        voices += module.voices(s);
    }
    char now[sizeof(load)];
    snprintf(now,
             sizeof(now),
             "%d voices  CPU %d%%  late %u",
             voices,
             static_cast<int>(cpu),
             static_cast<unsigned>(module.overloads()));
    if (strcmp(load, now) != 0)
    {
        strcpy(load, now);
        titleBar->setRightLabel(load);
    }
}

// ---------------------------------------------------------------- buttons

void SynthModuleScreen::instrButton(uint8_t state)
{
    if (state == buttonPress)
    {
        instr = true;
        instrUsed = false;
    }
    else if (state == buttonRelease && instr)
    {
        instr = false;
        if (oneSynth && !instrUsed)
        {
            showMixer();
            return;
        }
    }
    refreshButtons(false);
}

void SynthModuleScreen::shiftButton(uint8_t state)
{
    if (state == buttonPress || state == buttonRelease)
    {
        shift = state == buttonPress;
        refreshButtons(false);
    }
}

// Delete and Insert repeat their press while they are held.
void SynthModuleScreen::holdButton(bool& held, uint8_t state)
{
    if (state == buttonPress || state == buttonRelease)
    {
        held = state == buttonPress;
        refreshButtons(false);
    }
}

void SynthModuleScreen::noteButton(uint8_t state)
{
    if (state == buttonPress || state == buttonRelease)
    {
        note = state == buttonPress;
        refreshButtons(false);
    }
}

// Plays one note for as long as it is held. The Mini's repeats its press as well.
void SynthModuleScreen::testButton(uint8_t state)
{
    if (state == buttonPress && !testHeld)
    {
        testHeld = true;
        const auto& view = synthView.view;
        const int last = synthModule().lastNote(slot);
        // Of a kit, the drum at the top. The pitched one keeps its note.
        const bool other = oneSynth && view.kit &&
                           (view.kitDrum != SynthModuleView::kPitchedDrum || SynthModuleView::drumOf(last) >= 0);
        playTest(slot, other ? SynthModuleView::noteOf(view.kitDrum) : last);
    }
    else if (state == buttonRelease)
    {
        testHeld = false;
        stopTest();
    }
}

// The Tracker+ has no Fn keys and no menu, but a button for each screen of the normal firmware.
void SynthModuleScreen::modeButton(uint8_t button)
{
    switch (button)
    {
        case interfaceButtonPattern:
            if (oneSynth)
            {
                showMixer();
            }
            break;
        case interfaceButtonParams:
            if (!oneSynth)
            {
                showSynth(slot);
            }
            break;
        case interfaceButtonSampleLoad: loadPatch(); break;
        case interfaceButtonSampleEdit: editPatch(); break;
        case interfaceButtonFile: shift ? save() : openSetup(); break;
        case interfaceButtonMaster:
            mtInterface.switchModuleByButton(this, button, kMasterEffects);
            break;
        default: mtInterface.switchModuleByButton(this, button, 0); break;
    }
}

// The pads of the Tracker+ play the synth that is selected.
void SynthModuleScreen::pad(uint8_t which, uint8_t state)
{
    if (which >= padNotes.size() || (state != buttonPress && state != buttonRelease))
    {
        return;
    }
    if (padNotes[which] >= 0)
    {
        synthModule().playNote(slot, padNotes[which], false);
        padNotes[which] = -1;
    }
    if (state == buttonPress)
    {
        padNotes[which] = static_cast<int8_t>(std::min<int>(mtPadBoard.getNoteFromPad(which), 127));
        synthModule().playNote(slot, padNotes[which], true);
    }
    padsBacklight.setFrontLayer(
      padNotes[which] >= 0 ? 1 : 0, mtConfig.values.padsLightFront, which);
}

// Before another synth is selected.
void SynthModuleScreen::releasePads()
{
    for (uint8_t which = 0; which < padNotes.size(); which++)
    {
        if (padNotes[which] >= 0)
        {
            pad(which, buttonRelease);
        }
    }
}

// Pressed once, it shows its sends, and pressed again, what was there before. When a value is
// changed while it is held, letting go returns as well.
void SynthModuleScreen::fxButton(int which, uint8_t state)
{
    if (state == buttonPress)
    {
        fxBack = shownField() == which;
        if (!fxBack)
        {
            const int now = oneSynth ? field : mixerField;
            if (shownField() != kReverb && shownField() != kDelay)
            {
                fxBefore = now;
                fxSpotBefore = oneSynth ? spot : SynthModuleView::kNoSpot;
            }
            showField(which);
        }
        fxHeld = which;
    }
    else if (state == buttonRelease && fxHeld == which)
    {
        fxHeld = -1;
        if (fxBack)
        {
            showField(!oneSynth ? kLevel : canChange(fxBefore) ? fxBefore : kLevel, fxSpotBefore);
        }
    }
}

int SynthModuleScreen::shownField() const
{
    if (!oneSynth)
    {
        return mixerField;
    }
    switch (spot)
    {
        case SynthModuleView::kNoSpot: return field;
        case SynthModuleView::kReverbSpot: return kReverb;
        case SynthModuleView::kDelaySpot: return kDelay;
        case SynthModuleView::kLevelSpot: return kLevel;
        default: return kFields;
    }
}

void SynthModuleScreen::showField(int which, int newSpot)
{
    if (oneSynth)
    {
        field = which;
        spot = newSpot;
        refreshSynth(false);
    }
    else
    {
        mixerField = which;
        refreshMixer(false);
    }
    refreshButtons(false);
}

void SynthModuleScreen::shortcut(int key, uint8_t state)
{
    if (state != buttonPress || buttons->isButtonPressed(interfaceButtonMiniMenu))
    {
        return; // the menu has the screen while its button is down
    }
    const bool shifted = buttons->isButtonPressed(interfaceButtonShift);
    if (shifted && key == 0)
    {
        allNotesOff(); // without leaving the screen that is open
        return;
    }

    // To here first. The other screens decide themselves if they can be left now.
    const bool wasEditing = mtInterface.isOnScreenModule(&instrumentEditor);
    if (wasEditing)
    {
        const uint32_t options = optionsForSynth(synthModule().editedSlot());
        mtInterface.deactivateModule(&instrumentEditor);
        mtInterface.activateModule(this, options);
    }
    else if (!mtInterface.isOnScreenModule(this))
    {
        ip->processButtonsInput(interfaceButtonPattern, buttonPress);
    }
    if (!mtInterface.isOnScreenModule(this))
    {
        return;
    }

    if (shifted)
    {
        switch (key)
        {
            case 1: save(); break;
            case 2: mtInterface.switchModuleByButton(this, interfaceButtonMaster, kMasterEffects); break;
            default: mtInterface.switchModuleByButton(this, interfaceButtonConfig, 0); break;
        }
        return;
    }
    switch (key)
    {
        case 0:
            if (oneSynth)
            {
                showMixer();
            }
            break;
        case 1:
            if (!oneSynth)
            {
                showSynth(slot);
            }
            break;
        case 2: loadPatch(); break;
        default:
            if (!wasEditing) // it is also the way back
            {
                editPatch();
            }
            break;
    }
}

void SynthModuleScreen::screenButton(int button, uint8_t state)
{
    if (state == buttonPress && !instr && (mute || solo))
    {
        SynthModule& module = synthModule();
        mute ? module.setMuted(button, !module.muted(button))
             : module.setSoloed(button, !module.soloed(button));
        oneSynth ? refreshSynth(false) : refreshMixer(false);
        refreshButtons(false);
    }
    else if (state == buttonPress && note && !instr)
    {
        selectSynth(button);
    }
    else if (state == buttonPress)
    {
        pressScreenButton(button);
    }
}

void SynthModuleScreen::pressScreenButton(int button)
{
    if (instr)
    {
        instrUsed = true;
        showSynth(button);
        return;
    }
    if (oneSynth)
    {
        const int which = field / kButtons * kButtons + button;
        if (canChange(which))
        {
            showField(which);
        }
        else
        {
            act(which);
        }
        return;
    }
    if (shift)
    {
        switch (button)
        {
            case 0: act(kSave); break;
            case 1: act(kNotesOff); break;
            case 2: saveSetupAs(); break;
            case 3: openSetup(); break;
            default: break;
        }
        return;
    }
    selectSynth(button);
}

void SynthModuleScreen::selectSynth(int which)
{
    if (oneSynth)
    {
        if (which != slot)
        {
            showSynth(which);
        }
        return;
    }
    stopTest();
    releasePads();
    slot = which;
    refreshMixer(false);
    refreshButtons(false);
}

void SynthModuleScreen::arrow(int x, int y)
{
    if (note)
    {
        if (y != 0)
        {
            changeVoices(slot, y);
        }
        else
        {
            selectSynth(std::clamp(slot + x, 0, SynthModule::kSlots - 1));
        }
        return;
    }
    // On the synth's screen Up and Down move, except with a key that is for changing something.
    if (y != 0 && (!oneSynth || shift || testHeld || fxHeld >= 0))
    {
        change(y);
        return;
    }
    if (oneSynth)
    {
        moveCursor(x, y);
        return;
    }
    selectSynth(std::clamp(slot + x, 0, SynthModule::kSlots - 1));
    refreshButtons(false);
}

void SynthModuleScreen::moveCursor(int x, int y)
{
    if (spot < 0 && x != 0)
    {
        moveField(x);
        return;
    }
    const auto from = spot >= 0 ? synthModuleDraw::spotRect(synthView, spot)
                                : synthModuleDraw::buttonRect(field % kButtons);
    const int next = synthModuleDraw::nextSpot(synthView, from, x, y);
    if (next >= 0)
    {
        spot = next;
    }
    else if (spot >= 0 && y < 0)
    {
        // Down to the nearest button with a value.
        const int page = field / kButtons * kButtons;
        int nearest = 0;
        int nearestFar = 2 * kButtons * 100;
        for (int i = 0; i < kButtons; i++)
        {
            const auto to = synthModuleDraw::buttonRect(i);
            const int far = std::abs(2 * to.x + to.w - 2 * from.x - from.w);
            if (canChange(page + i) && far < nearestFar)
            {
                nearest = page + i;
                nearestFar = far;
            }
        }
        field = nearest;
        spot = SynthModuleView::kNoSpot;
    }
    refreshSynth(false);
    refreshButtons(false);
}

// Along the buttons, and on to the other page.
void SynthModuleScreen::moveField(int by)
{
    int next = field + by;
    while (next >= 0 && next < kFields && !canChange(next))
    {
        next += by;
    }
    if (next >= 0 && next < kFields)
    {
        showField(next);
    }
}

bool SynthModuleScreen::canChange(int which) const
{
    switch (which)
    {
        case kCutoff: return synthView.view.filter.cutoff.param >= 0;
        case kResonance: return synthView.view.filter.resonance.param >= 0;
        case kReverb:
        case kDelay:
        case kLevel:
        case kPan:
        case kVoices:
        case kChannel:
        case kEngine:
        case kPatch: return true;
        default: return false;
    }
}

void SynthModuleScreen::changeVoices(int which, int by)
{
    const bool playing = testing == which;
    const int key = testingNote;
    stopTest();
    synthModule().setVoices(which, synthModule().voices(which) + by);
    unsaved = true;
    if (playing)
    {
        playTest(which, key); // the change cut it off
    }
    oneSynth ? refreshSynth(false) : refreshMixer(false);
    refreshButtons(false);
    showTitle();
}

void SynthModuleScreen::change(int by)
{
    if (by == 0)
    {
        return;
    }
    if (note)
    {
        changeVoices(slot, std::clamp(by, -1, 1));
        return;
    }
    if (testHeld)
    {
        // The value keys go in steps of 1 and 10.
        transposeTest(std::abs(by) >= 10 ? (by > 0 ? 12 : -12) : by);
        return;
    }
    if (fxHeld >= 0)
    {
        fxBack = true;
    }
    SynthModule& module = synthModule();
    const int which = shownField();
    unsaved = true;
    switch (which)
    {
        case kCutoff: module.changeParam(slot, synthView.view.filter.cutoff.param, by); break;
        case kResonance: module.changeParam(slot, synthView.view.filter.resonance.param, by); break;
        case kFields: module.changeParam(slot, synthView.view.paramAt(spot), by); break;
        case kReverb: module.setReverb(slot, module.reverb(slot) + by); break;
        case kDelay: module.setDelay(slot, module.delay(slot) + by); break;
        case kLevel: module.setLevel(slot, module.level(slot) + by); break;
        case kPan: module.setPan(slot, module.pan(slot) + by); break;
        case kVoices: module.setVoices(slot, module.voices(slot) + std::clamp(by, -1, 1)); break;
        case kChannel: module.setChannel(slot, module.channel(slot) + std::clamp(by, -1, 1)); break;
        case kEngine: chooseEngine(-std::clamp(by, -1, 1)); break; // up the list
        case kPatch:
            if (module.state(slot) == SynthModule::SlotState::kReady && module.patchCount(slot) > 0)
            {
                module.selectPatch(
                  slot, std::clamp(module.patchIndex(slot) + by, 0, module.patchCount(slot) - 1));
            }
            break;
        default: break;
    }
    oneSynth ? refreshSynth(false) : refreshMixer(false);
    refreshButtons(false);
}

void SynthModuleScreen::act(int which)
{
    switch (which)
    {
        case kLoad: loadPatch(); break;
        case kEdit: editPatch(); break;
        case kNotesOff: allNotesOff(); break;
        case kSave: save(); break;
        case kMore:
        case kBack:
        {
            pageField[field / kButtons] = field;
            const int next = pageField[which == kMore ? 1 : 0];
            showField(canChange(next) ? next : kReverb);
            break;
        }
        default: break;
    }
}

// ---------------------------------------------------------------- what they do

void SynthModuleScreen::chooseEngine(int by)
{
    const int count = static_cast<int>(synth->getSynthTypes().size());
    if (count == 0 || synthModule().state(slot) == SynthModule::SlotState::kLoading)
    {
        return;
    }
    engineChoice = std::clamp(synthView.engine + by, 0, count - 1);
    engineMs = platform->getTimer()->millis();
}

void SynthModuleScreen::applyEngine()
{
    const int choice = engineChoice;
    engineChoice = -1;
    if (choice >= 0 && synth->getInstrumentTypeName(choice) != synthModule().name(slot))
    {
        stopTest();
        synthModuleSetEngine(slot, choice);
    }
}

void SynthModuleScreen::save()
{
    if (synthModuleSetup().empty())
    {
        saveSetupAs();
        return;
    }
    saveSetup(synthModuleSetup());
}

void SynthModuleScreen::saveSetup(const std::string& folder)
{
    applyEngine();
    if (synthModuleSaveSetup(folder))
    {
        unsaved = false;
        mtPopups.show(0, "Setup saved", static_cast<uint8_t>(1));
    }
    else
    {
        mtPopups.show(0, "Could not save", "Check the SD card", static_cast<uint8_t>(3));
    }
    showTitle();
}

void SynthModuleScreen::saveSetupAs()
{
    applyEngine();
    stopTest();
    const std::string& now = synthModuleSetup();
    GlobalFileBrowserConfig browser;
    browser.mode = GlobalFileBrowserConfig::Mode::kSaveFolderPackage;
    browser.packageMarkerFile = kSynthSetupFile;
    browser.title = "Save Setup As";
    browser.initialDirectory = kSynthSetupsFolder;
    browser.defaultFileName = now.empty() ? "Setup 1" : now.substr(now.find_last_of('/') + 1);
    browser.maxNameLength = kSetupNameLength;
    browser.contextKey = "synth_module_setups";
    browser.returnModule = this;
    browser.returnModuleOptions = oneSynth ? optionsForSynth(slot) : 0;
    browser.onConfirm = [](const std::string& path) { synthModuleScreen.saveSetup(path); };
    openGlobalFileBrowser(browser);
}

void SynthModuleScreen::openSetup()
{
    if (!platform->getFileSystem()->exists(kSynthSetupsFolder))
    {
        mtPopups.show(0, "No setups saved yet", static_cast<uint8_t>(2));
        return;
    }
    applyEngine();
    stopTest();
    const std::string& now = synthModuleSetup();
    GlobalFileBrowserConfig browser;
    browser.mode = GlobalFileBrowserConfig::Mode::kLoadFolderPackage;
    browser.packageMarkerFile = kSynthSetupFile;
    browser.title = "Load Setup";
    browser.confirmButtonLabel = "Load";
    browser.initialDirectory = kSynthSetupsFolder;
    browser.initialSelectedName = now.empty() ? "" : now.substr(now.find_last_of('/') + 1);
    browser.contextKey = "synth_module_setups";
    browser.returnModule = this;
    browser.onConfirm = [](const std::string& path)
    {
        if (synthModuleLoadSetup(path))
        {
            synthModuleScreen.unsaved = false;
        }
        else
        {
            mtPopups.show(0, "Could not load the setup", static_cast<uint8_t>(3));
        }
        synthModuleScreen.showTitle();
    };
    openGlobalFileBrowser(browser);
}

void SynthModuleScreen::allNotesOff()
{
    testing = -1;
    synthModule().allNotesOff();
}

void SynthModuleScreen::playTest(int which, int key)
{
    stopTest();
    testing = which;
    testingNote = std::clamp(key, 0, 127);
    synthModule().playNote(testing, testingNote, true);
}

// The synth remembers the note as its last one, so the next test starts from there.
void SynthModuleScreen::transposeTest(int by)
{
    playTest(slot, (testing == slot ? testingNote : synthModule().lastNote(slot)) + by);
}

void SynthModuleScreen::stopTest()
{
    if (testing >= 0)
    {
        synthModule().playNote(testing, testingNote, false);
        testing = -1;
    }
}

void SynthModuleScreen::editPatch()
{
    applyEngine();
    stopTest();
    if (!synthModuleBeginEdit(slot))
    {
        mtPopups.show(0, "This synth isn't loaded", static_cast<uint8_t>(2));
        return;
    }
    instrumentEditor.mode = mtInstEditModeSynthPatchEdit;
    unsaved = true;
    mtInterface.deactivateModule(this);
    mtInterface.activateModule(&instrumentEditor, 0);
}

void SynthModuleScreen::loadPatch()
{
    applyEngine();
    stopTest();
    if (!synthModuleBeginEdit(slot))
    {
        mtPopups.show(0, "This synth isn't loaded", static_cast<uint8_t>(2));
        return;
    }
    auto choice = std::make_shared<PatchChoice>();
    choice->slot = slot;
    choice->before = synth->getPatchName(0);
    choice->wasEdited = synth->isPatchDirty(0);
    synth->savePatchToWorkspace(0); // for going back to it
    if (choice->wasEdited)
    {
        synth->setPatchDirty(0);
    }

    GlobalFileBrowserConfig browser;
    browser.mode = GlobalFileBrowserConfig::Mode::kLoadGenericFile;
    browser.title = "Load Patch - " + synth->getSynthName(0);
    browser.initialDirectory = synth->getEnginePatchFolder(0);
    browser.extensionFilter = ".patch";
    browser.confirmButtonLabel = "Load";
    browser.contextKey = std::string("synth_module_patch_") + synthModule().name(slot);
    browser.returnModule = this;
    browser.returnModuleOptions = oneSynth ? optionsForSynth(slot) : 0;
    const size_t leaf = choice->before.find_last_of('/');
    browser.initialSelectedName =
      leaf == std::string::npos ? choice->before : choice->before.substr(leaf + 1);
    browser.notifyHighlightOnOpen = false;

    browser.onDescribeItem = [](const std::string& path, bool isFolder, bool)
    { return isFolder ? std::string() : PatchChoice::synth().describePatchFile(0, path); };
    browser.onHighlightChange = [choice](const std::string& path, bool isSelectable)
    {
        if (isSelectable)
        {
            choice->load(path);
        }
    };
    browser.onPreviewStart = [choice](const std::string& path)
    {
        if (choice->load(path))
        {
            choice->play(true);
        }
    };
    browser.onPreviewStop = [choice] { choice->play(false); };
    browser.onConfirm = [choice](const std::string& path) { choice->confirm(path); };
    browser.onCancel = [choice] { choice->cancel(); };
    unsaved = true;
    openGlobalFileBrowser(browser);
}
#endif
