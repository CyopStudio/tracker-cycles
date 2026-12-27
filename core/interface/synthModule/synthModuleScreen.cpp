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
constexpr float kMeterSteps = 95;   // no need to draw smaller changes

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
    testNote(false);
    applyEngine();
    synthModule().watch(-1);
    moduleRefresh = 0;
}

void SynthModuleScreen::setButtons()
{
    ip->clearButtonsRange(interfaceButton0, interfaceButton32);
    ip->setPotObj(interfacePot0, [](int16_t value) { synthModuleScreen.change(value); });
    ip->setButtonObj(interfaceButton0, buttonPress, [] { synthModuleScreen.screenButton(0); });
    ip->setButtonObj(interfaceButton1, buttonPress, [] { synthModuleScreen.screenButton(1); });
    ip->setButtonObj(interfaceButton2, buttonPress, [] { synthModuleScreen.screenButton(2); });
    ip->setButtonObj(interfaceButton3, buttonPress, [] { synthModuleScreen.screenButton(3); });
    ip->setButtonObj(interfaceButton4, buttonPress, [] { synthModuleScreen.screenButton(4); });
    ip->setButtonObj(interfaceButton5, buttonPress, [] { synthModuleScreen.screenButton(5); });
    ip->setButtonObj(interfaceButton6, buttonPress, [] { synthModuleScreen.screenButton(6); });
    ip->setButtonObj(interfaceButton7, buttonPress, [] { synthModuleScreen.screenButton(7); });
    ip->setButtonObj(interfaceButtonLeft, buttonPress, [] { synthModuleScreen.arrow(-1, 0); });
    ip->setButtonObj(interfaceButtonRight, buttonPress, [] { synthModuleScreen.arrow(1, 0); });
    ip->setButtonObj(interfaceButtonUp, buttonPress, [] { synthModuleScreen.arrow(0, 1); });
    ip->setButtonObj(interfaceButtonDown, buttonPress, [] { synthModuleScreen.arrow(0, -1); });
    ip->setButtonObj(interfaceButtonInstr, [](uint8_t state) { synthModuleScreen.instrButton(state); });
    ip->setButtonObj(interfaceButtonShift, [](uint8_t state) { synthModuleScreen.shiftButton(state); });
#ifdef TRACKER_MINI
    ip->setButtonObj(interfaceButtonMiniMenu, showMenu);
    ip->setButtonObj(interfaceButtonMiniMiddle,
                     [](uint8_t state)
                     {
                         if (state == buttonPress || state == buttonRelease)
                         {
                             synthModuleScreen.testNote(state == buttonPress);
                         }
                     });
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
    testNote(false);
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
    view.view.read(module, slot);
    if (view.view.signature != before)
    {
        changed[kFilter] = changed[kEnvelopes] = changed[kLfos] = true;
    }
    float peak = 0;
    if (module.takeScope(view.wave, peak))
    {
        view.hasWave = true;
        changed[kWave] = true;
    }
    set(view.note, module.noteCount(slot) > 0 ? module.lastNote(slot) : -1, kWave);
    set(view.noteOn, module.noteHeld(slot) || (notesSeen[slot] > 0 && refreshMs - noteMs[slot] < kNoteLightMs), kWave);
    set(view.reverb, module.reverb(slot), kSendLevels);
    set(view.delay, module.delay(slot), kSendLevels);
    set(view.level, module.level(slot), kSendLevels);
    set(view.meter, std::round(std::min(meters[slot], 1.0f) * kMeterSteps) / kMeterSteps, kSendLevels);

    set(view.showEngines, field == kEngine || engineChoice >= 0, kLfos);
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
    const int page = ((field / kButtons) ^ (shift ? 1 : 0)) * kButtons;
    for (int i = 0; i < kButtons; i++)
    {
        auto& button = now.buttons[i];
        if (instr)
        {
            button.name = synthModule().name(i);
            snprintf(button.value, sizeof(button.value), "open");
            button.selected = i == slot;
        }
        else if (oneSynth)
        {
            fieldText(page + i, button);
            button.selected = page + i == field;
            button.enabled = page + i > kResonance || canChange(page + i);
        }
        else if (shift)
        {
            button.name = i == 0 ? "Save" : i == 1 ? "Notes off" : "";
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
        "Cutoff", "Resonance", "Reverb", "Delay", "Level",     "Pan",  "Load", "Edit",
        "Voices", "Channel",   "Engine", "Patch", "Notes off", "Save", "",     "Mixer",
    };
    const SynthModule& module = synthModule();
    button.name = kNames[which];
    auto number = [&](int value) { snprintf(button.value, sizeof(button.value), "%d", value); };
    auto text = [&](const char* value) { snprintf(button.value, sizeof(button.value), "%s", value); };
    switch (which)
    {
        case kCutoff: text(canChange(which) ? synthView.view.filter.cutoff.text : "-"); break;
        case kResonance: text(canChange(which) ? synthView.view.filter.resonance.text : "-"); break;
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
        snprintf(value, sizeof(value), "Synth module%s", unsaved ? "*" : "");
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

void SynthModuleScreen::screenButton(int button)
{
    if (instr)
    {
        instrUsed = true;
        showSynth(button);
        return;
    }
    if (oneSynth)
    {
        const int which = ((field / kButtons) ^ (shift ? 1 : 0)) * kButtons + button;
        if (canChange(which))
        {
            field = which;
            refreshSynth(false);
            refreshButtons(false);
        }
        else
        {
            act(which);
        }
        return;
    }
    if (shift)
    {
        act(button == 0 ? kSave : button == 1 ? kNotesOff : kNothing);
        return;
    }
    testNote(false);
    slot = button;
    refreshMixer(false);
    refreshButtons(false);
}

void SynthModuleScreen::arrow(int x, int y)
{
    if (y != 0)
    {
        change(y);
        return;
    }
    if (oneSynth)
    {
        int next = field + x;
        while (next >= 0 && next < kFields && !canChange(next))
        {
            next += x;
        }
        if (next >= 0 && next < kFields)
        {
            field = next;
            refreshSynth(false);
        }
    }
    else
    {
        testNote(false);
        slot = std::clamp(slot + x, 0, SynthModule::kSlots - 1);
        refreshMixer(false);
    }
    refreshButtons(false);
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

void SynthModuleScreen::change(int by)
{
    if (by == 0)
    {
        return;
    }
    SynthModule& module = synthModule();
    auto turn = [&](const SynthModuleView::Value& value)
    {
        if (value.param >= 0)
        {
            module.setParam(slot,
                            value.param,
                            std::clamp(value.position + static_cast<float>(by) / 100.0f, 0.0f, 1.0f));
        }
    };
    const int which = oneSynth ? field : kLevel;
    if (which != kCutoff && which != kResonance) // those are the patch's, not the settings'
    {
        unsaved = true;
    }
    switch (which)
    {
        case kCutoff: turn(synthView.view.filter.cutoff); break;
        case kResonance: turn(synthView.view.filter.resonance); break;
        case kReverb: module.setReverb(slot, module.reverb(slot) + by); break;
        case kDelay: module.setDelay(slot, module.delay(slot) + by); break;
        case kLevel: module.setLevel(slot, module.level(slot) + by); break;
        case kPan: module.setPan(slot, module.pan(slot) + by); break;
        case kVoices: module.setVoices(slot, module.voices(slot) + std::clamp(by, -1, 1)); break;
        case kChannel: module.setChannel(slot, module.channel(slot) + std::clamp(by, -1, 1)); break;
        case kEngine: chooseEngine(std::clamp(by, -1, 1)); break;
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
        case kMixer: showMixer(); break;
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
        testNote(false);
        synthModuleSetEngine(slot, choice);
    }
}

void SynthModuleScreen::save()
{
    applyEngine();
    if (synthModuleSaveSettings())
    {
        unsaved = false;
        mtPopups.show(0, "Settings saved", static_cast<uint8_t>(1));
    }
    else
    {
        mtPopups.show(0, "Could not save", "Check the SD card", static_cast<uint8_t>(3));
    }
    showTitle();
}

void SynthModuleScreen::allNotesOff()
{
    testing = -1;
    synthModule().allNotesOff();
}

void SynthModuleScreen::testNote(bool on)
{
    if (testing >= 0)
    {
        synthModule().playNote(testing, testingNote, false);
        testing = -1;
    }
    if (on)
    {
        testing = slot;
        testingNote = synthModule().lastNote(slot);
        synthModule().playNote(testing, testingNote, true);
    }
}

void SynthModuleScreen::editPatch()
{
    applyEngine();
    testNote(false);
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
    testNote(false);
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
    browser.returnModuleOptions = optionsForSynth(slot);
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
