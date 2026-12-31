// The synth screen: a patch as pictures of its waveform, filter, envelopes and LFOs, or of its
// drums. A cursor goes from value to value. "All Params" opens the list of parameters
// (SynthPatchEditor.cpp) at the one under the cursor, and its "Back" returns here.
#include "instrumentEditor/instrumentEditor.h"

#if GUI_HANDLE_SYNTH

#include "SynthScope.h"
#include "cr_section_macros.h"
#include "synthScreenDraw.h"

#include "core/interfacePopups.h"

#include "Platform.h"
#include "TrackerImpl.h"
#include "interruptsControl.h"
#include "mtAudioEngine.h"
#include "util_math.h"

#include <cmath>
#include <iterator>
#include <new>

using View = SynthPatchView;

namespace
{
cInstrumentEditor* const IE = &instrumentEditor;

constexpr uint32_t kRefreshMs = 60;

enum Picture
{
    kWave,
    kFilter,
    kSendLevels,
    kEnvelopes, // or the drums
    kLfos,
    kPictures
};
static_assert(kPictures == cInstrumentEditor::kSynthPictures);

// In external RAM because the fast memory is almost full. Made in initSynthScreen(), as the
// external RAM isn't ready yet when static constructors run.
__NOINIT(EXTERNAL_RAM)
alignas(synthScreenDraw::Screen) unsigned char screenMemory[sizeof(synthScreenDraw::Screen)];

synthScreenDraw::Screen& screen()
{
    return *std::launder(reinterpret_cast<synthScreenDraw::Screen*>(screenMemory));
}

const strCanvasData kCanvases[kPictures] = {
    { synthScreenDraw::wave, screenMemory },      { synthScreenDraw::filter, screenMemory },
    { synthScreenDraw::sends, screenMemory },     { synthScreenDraw::envelopes, screenMemory },
    { synthScreenDraw::lfos, screenMemory },
};

int pictureOf(int spot)
{
    return spot < View::kTypeSpot        ? kWave
           : spot < View::kReverbSpot    ? kFilter
           : spot < View::kEnvelopeSpots ? kSendLevels
           : spot >= View::kLfoSpots && spot < View::kDrumSpots ? kLfos
                                                                : kEnvelopes;
}

int editedPart()
{
    return mtProject.values.lastUsedInstrument - SYNTH_INSTRUMENTS_START_IDX;
}

bool popupOpen()
{
    return mtPopups.getStepPopupState() != enumStepPopups::stepPopupNone;
}

void functArrow(int x, int y)
{
    if (popupOpen())
    {
        return;
    }
    if (y != 0 && IE->buttons->isButtonPressed(interfaceButtonShift))
    {
        IE->changeSynthScreenValue(y);
        return;
    }
    IE->moveSynthScreenCursor(x, y);
}

void functEncoder(int16_t value)
{
    IE->changeSynthScreenValue(value);
}

void functDelete()
{
    IE->setSynthScreenDefault();
}

void functMiddle(uint8_t state)
{
    if (!popupOpen())
    {
        IE->synthCommonPreviewButtonFunct(state);
    }
}

void functPads(uint8_t pad, uint8_t state, int16_t)
{
    IE->playSynthNoteByPad(pad, state);
}

void functAllParams()
{
    IE->showSynthParamList();
}
}

void cInstrumentEditor::initSynthScreen()
{
    new (screenMemory) synthScreenDraw::Screen;
    synthScreenDraw::setTheme(display.getTheme());
    for (int i = 0; i < kSynthPictures; i++)
    {
        strControlProperties properties;
        properties.style = 0;
        properties.data = const_cast<strCanvasData*>(&kCanvases[i]);
        synthPictures[i] = display.createControl<cCanvas>(&properties);
    }
}

// The buttons that both screens of the patch editor have are set by the caller.
void cInstrumentEditor::setSynthScreenFunct()
{
    ip->clearButton(interfaceButton4);
    ip->clearButton(interfaceButton5);
    ip->setButtonObj(interfaceButton6, buttonPress, functAllParams);

    ip->setPotObj(interfacePot0, functEncoder);

    ip->setButtonObj(interfaceButtonLeft, buttonPress, [] { functArrow(-1, 0); });
    ip->setButtonObj(interfaceButtonRight, buttonPress, [] { functArrow(1, 0); });
    ip->setButtonObj(interfaceButtonUp, buttonPress, [] { functArrow(0, 1); });
    ip->setButtonObj(interfaceButtonDown, buttonPress, [] { functArrow(0, -1); });

    ip->setButtonObj(interfaceButtonDelete, buttonPress, functDelete);
    ip->clearButton(interfaceButtonInsert);

    ip->setButtonObj(interfaceButtonMiniMiddle, functMiddle);
    ip->setPadsGlobal(functPads);
}

void cInstrumentEditor::showSynthScreen()
{
    showTitleBar();

    for (hControl control : { frameControl,
                              doubleLabelAutomation,
                              instrumentSynthCCListControl,
                              instrumentListControl,
                              filterModeListControl,
                              list1Control,
                              list2Control,
                              list3Control,
                              list4Control,
                              paramsListControl,
                              modelListControl,
                              imgGridControl,
                              noteLabel,
                              blankSpaceCover[0],
                              blankSpaceCover[1] })
    {
        display.setControlHide(control);
    }

    static constexpr const char* kNames[8][2] = {
        { "Save", "" },  { "Save As", "" }, { "Init", "Patch" }, { "Load", "Patch" },
        { "", "" },      { "", "" },        { "All", "Params" }, { "Back", "" },
    };
    for (int i = 0; i < 8; i++)
    {
        display.setControlHide(barControl[i]);
        display.setRemoveControlStyle(label[i],
                                      controlStyleLimitTextWidth | controlStyleShowBitmap |
                                        controlStyleSpecialFx2 | controlStyleBackground);
        display.setControlStyle2(label[i],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        display.setControlValue(label[i], kNames[i][1][0] != '\0' ? 1 : 0);
        display.setControlColors(label[i], display.getTheme().activeButtonLabelsColors);
        display.setControlText(label[i], kNames[i][0]);
        display.setControlText2(label[i], kNames[i][1]);
        display.setControlShow(label[i]);
        display.refreshControl(label[i]);
    }
    display.setControlPosition(label[4], (800 / 8) * 4 + (800 / 16), -1);
    updateSynthPatchInitButtonLabel(buttons->isButtonPressed(interfaceButtonShift));

    display.setControlValue(bgLabel, 255);
    display.setControlShow(bgLabel);
    display.refreshControl(bgLabel);

    // It may be another synth, or another patch of this one.
    const auto& patch = synth->getPatch(editedPart());
    auto& s = screen();
    s.view.find(patch);
    s.view.read(patch);
    s.hasWave = false;
    synthScope.watch(editedPart(), patch.getMetadata().rendersAuxSends);
    if (synthScreenDraw::spotRect(s, synthScreenSpot).w == 0)
    {
        synthScreenSpot = View::kReverbSpot; // every synth has it
        for (int spot : { int(View::kCutoffSpot), int(View::kWaveSpots), int(View::kDrumSpots) })
        {
            if (synthScreenDraw::spotRect(s, spot).w > 0)
            {
                synthScreenSpot = static_cast<int8_t>(spot);
                break;
            }
        }
    }
    synthPicturesShown = true;
    refreshSynthScreen(true);
    moduleRefresh = 1; // for updateSynthScreen()

    display.synchronizeRefresh();
}

// Also under popups, which come out on top but need their part of the display's memory. `right`
// hides only what is under the list of instruments.
void cInstrumentEditor::hideSynthPictures(bool right)
{
    for (int i = 0; i < kSynthPictures; i++)
    {
        if (!right || i == kSendLevels || i == kLfos)
        {
            display.setControlHide(synthPictures[i]);
        }
    }
    if (synthPicturesShown)
    {
        synthPicturesShown = false; // until the screen is shown again
        synthScope.watch(-1, false);
    }
}

void cInstrumentEditor::updateSynthScreen()
{
    if (!synthPicturesShown || !isSynthInstrument(mtProject.values.lastUsedInstrument))
    {
        return;
    }
    moduleRefresh = 1;
    const uint32_t now = TrackerImpl::getInstance()->getPlatform()->getTimer()->millis();
    if (now - synthScreenMs >= kRefreshMs)
    {
        synthScreenMs = now;
        refreshSynthScreen(false);
    }
}

// Draws the pictures in which something has changed.
void cInstrumentEditor::refreshSynthScreen(bool all)
{
    if (!synthPicturesShown)
    {
        return;
    }
    auto& s = screen();
    bool changed[kPictures];
    std::fill(std::begin(changed), std::end(changed), all);
    auto set = [&changed](auto& value, auto now, int picture)
    {
        if (value != now)
        {
            value = now;
            changed[picture] = true;
        }
    };

    const uint32_t before = s.view.signature;
    s.view.read(synth->getPatch(editedPart()));
    if (s.view.signature != before)
    {
        changed[kWave] = changed[kFilter] = changed[kEnvelopes] = changed[kLfos] = true;
    }
    if (s.spot != synthScreenSpot)
    {
        for (int spot : { s.spot, int(synthScreenSpot) })
        {
            if (spot >= 0)
            {
                changed[pictureOf(spot)] = true;
            }
        }
        s.spot = synthScreenSpot;
    }
    if (synthScope.take(s.wave))
    {
        s.hasWave = true;
        changed[kWave] = true;
    }
    const SynthPartSettings& settings = mtProject.values.synthPart[editedPart()];
    set(s.reverb, static_cast<int>(std::lround(settings.reverbSend)), kSendLevels);
    set(s.delay, static_cast<int>(std::lround(settings.delaySend)), kSendLevels);
    set(s.gainDb, settings.gainDb, kSendLevels);
    s.gain = (s.gainDb - Synth::kGainSilence) / (Synth::kGainMax - Synth::kGainSilence);

    for (int i = 0; i < kPictures; i++)
    {
        if (changed[i])
        {
            display.setControlShow(synthPictures[i]);
            display.refreshControl(synthPictures[i]);
        }
    }
}

void cInstrumentEditor::moveSynthScreenCursor(int x, int y)
{
    const auto& s = screen();
    const int next =
      synthScreenDraw::nextSpot(s, synthScreenDraw::spotRect(s, synthScreenSpot), x, y);
    if (next >= 0)
    {
        synthScreenSpot = static_cast<int8_t>(next);
        refreshSynthScreen(false);
    }
}

void cInstrumentEditor::changeSynthScreenValue(int value)
{
    if (!synthPicturesShown || value == 0)
    {
        return;
    }
    const int part = editedPart();
    SynthPartSettings& settings = mtProject.values.synthPart[part];
    switch (synthScreenSpot)
    {
        case View::kReverbSpot:
            settings.reverbSend = clamp<float>(settings.reverbSend + value, 0, Synth::kSendMaxValue);
            setSynthReverbSend(part, settings.reverbSend, false);
            break;
        case View::kDelaySpot:
            settings.delaySend = clamp<float>(settings.delaySend + value, 0, Synth::kSendMaxValue);
            setSynthDelaySend(part, settings.delaySend, false);
            break;
        case View::kLevelSpot:
            settings.gainDb =
              clamp<float>(settings.gainDb + value * 0.5f, Synth::kGainSilence, Synth::kGainMax);
            setSynthGain(part, settings.gainDb, false);
            break;
        default:
            DISABLE_AUDIO_INTERRUPTS();
            View::change(synth->getPatch(part), screen().view.paramAt(synthScreenSpot), value);
            ENABLE_AUDIO_INTERRUPTS();
            synth->setPatchDirty(part);
            break;
    }
    refreshSynthScreen(false);
}

void cInstrumentEditor::setSynthScreenDefault()
{
    if (!synthPicturesShown)
    {
        return;
    }
    const int part = editedPart();
    SynthPartSettings& settings = mtProject.values.synthPart[part];
    switch (synthScreenSpot)
    {
        case View::kReverbSpot:
            settings.reverbSend = Synth::kSendDefaultValue;
            setSynthReverbSend(part, settings.reverbSend, false);
            break;
        case View::kDelaySpot:
            settings.delaySend = Synth::kSendDefaultValue;
            setSynthDelaySend(part, settings.delaySend, false);
            break;
        case View::kLevelSpot:
            settings.gainDb = Synth::kGainDefault;
            setSynthGain(part, settings.gainDb, false);
            break;
        default:
        {
            auto& patch = synth->getPatch(part);
            const auto& params = patch.getMetadata().params;
            const int param = screen().view.paramAt(synthScreenSpot);
            if (param < 0 || param >= std::ssize(params) || !params[param].defaultValue.has_value())
            {
                return;
            }
            DISABLE_AUDIO_INTERRUPTS();
            patch.setParamValue(
              param, params[param].defaultValue, polysynth::Patch::ParamChangeSource::kKnob);
            ENABLE_AUDIO_INTERRUPTS();
            synth->setPatchDirty(part);
            break;
        }
    }
    refreshSynthScreen(false);
}

// ---------------------------------------------------------------- the list of parameters

void cInstrumentEditor::showSynthParamList()
{
    using Element = polysynth::Patch::Metadata::EditorLayout::EditorElement;
    const int param = screen().view.paramAt(synthScreenSpot);
    const auto& sections = synth->getPatch(editedPart()).getMetadata().layoutFlat.sections;
    const int sectionCount = std::min<int>(std::ssize(sections), kMaxSynthSectionStringsCount);
    for (int section = 0; param >= 0 && section < sectionCount; section++)
    {
        const auto& elements = sections[section].elements;
        int line = 0;
        for (const auto& element : elements)
        {
            if (element.type == Element::Type::kParam && element.id == param &&
                line < kMaxSynthParamStringsCount)
            {
                sectionListPos = static_cast<int8_t>(section);
                paramListPos = line;
            }
            line += element.type == Element::Type::kParam ||
                        element.type == Element::Type::kSampleSlot
                      ? 1
                      : 0;
        }
    }
    sequencer.stopManualNotes();
    synthParamList = true;
    selectedPlace[mtInstEditModeSynthPatchEdit] = 1;
    lightUpPadBoard();
    showSynthPatchEditorScreen();
    setSynthPatchEditorScreenFunct();
}

void cInstrumentEditor::leaveSynthParamList()
{
    const int param = isMacroSelected() || sectionParamsIds == nullptr
                        ? -1 // or a sample
                        : sectionParamsIds[paramListPos];
    sequencer.stopManualNotes();
    cleanPatchEditorResources();
    synthParamList = false;
    auto& view = screen().view;
    view.find(synth->getPatch(editedPart()));
    view.read(synth->getPatch(editedPart()));
    const int spot = view.spotOf(param);
    if (spot >= 0)
    {
        synthScreenSpot = static_cast<int8_t>(spot);
    }
    lightUpPadBoard();
    showSynthPatchEditorScreen();
    setSynthPatchEditorScreenFunct();
}
#endif
