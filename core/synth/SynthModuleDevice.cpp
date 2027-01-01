#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "SynthModuleDevice.h"
#include "SynthModule.h"
#include "SynthModuleHeap.h"

#include "Platform.h"
#include "Profiler.h"
#include "SdPaths.h"
#include "Synth.h"
#include "TrackerImpl.h"
#include "core/interfacePopups.h"
#include "fileManager.h"
#include "interruptsControl.h"
#include "mtAudioEngine.h"
#include "mtMasterEnhancer.h"
#include "mtStructs.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <type_traits>

extern uint16_t* synthModuleReverbBuffer(size_t& bytes);

namespace
{
constexpr const char* kSettingsPath = "/SynthModule.txt";
constexpr const char* kSetupKey = "setup "; // in that file: the folder of the last setup
constexpr size_t kMaxSettings = 4096;

// Internal RAM that the CPU reads without waiting: what the audio code leaves free of the
// instruction RAM. The reverb's buffer joins it, and the reverb gets external RAM instead.
__attribute__((section(".noinit.$SRAM_ITC"), aligned(16))) uint8_t fastMemory[64 * 1024];

SynthModule module;
bool started = false;
volatile bool rendering = false;
bool cardSuspended = false;

std::string& setupFolder()
{
    static auto* folder = new std::string;
    return *folder;
}

Platform* platform()
{
    return TrackerImpl::getInstance()->getPlatform();
}

// ---- Tempo from the MIDI clock, for what the engines sync to it

constexpr int kClocks = 48; // 2 beats
constexpr uint32_t kClockPauseUs = 200000;
volatile float tempo = 120.0f;

void clockTick()
{
    static uint32_t first = 0;
    static uint32_t last = 0;
    static int count = 0;
    const uint32_t now = platform()->getTimer()->micros();
    if (now - last > kClockPauseUs)
    {
        count = 0;
    }
    last = now;
    if (count == 0)
    {
        first = now;
    }
    if (count == kClocks)
    {
        tempo = std::clamp(kClocks / 24.0f * 60e6f / static_cast<float>(now - first), 20.0f, 400.0f);
        first = now;
        count = 0;
    }
    count++;
}

// ---- MIDI: both ports, all the time (audio interrupt)

using Message = SynthModule::Message;

void noteOn(uint8_t channel, uint8_t note, uint8_t velocity)
{
    module.midi(velocity > 0 ? Message::kNoteOn : Message::kNoteOff, channel, note, velocity);
}
void noteOff(uint8_t channel, uint8_t note, uint8_t)
{
    module.midi(Message::kNoteOff, channel, note, 0);
}
void controlChange(uint8_t channel, uint8_t number, uint8_t value)
{
    module.midi(Message::kControl, channel, number, value);
}
void programChange(uint8_t channel, uint8_t program)
{
    module.midi(Message::kProgram, channel, program, 0);
}
void pressure(uint8_t channel, uint8_t value)
{
    module.midi(Message::kPressure, channel, value, 0);
}
// -8192..8191
void pitchBend(uint8_t channel, int value)
{
    const int raw = std::clamp(value + 8192, 0, 16383);
    module.midi(Message::kBend, channel, raw & 0x7F, raw >> 7);
}
void stop()
{
    module.allNotesOff();
}
void nothing() {}

void usbRealTime(uint8_t type)
{
    if (type == Midi::MessageType::kClock)
    {
        clockTick();
    }
    else if (type == Midi::MessageType::kStop)
    {
        stop();
    }
}

// ---- How long the engines may take

constexpr uint32_t kBlockUs = 2902;
constexpr uint32_t kMarginUs = 80; // the display and the SD card need the CPU too
constexpr uint32_t kLongestUs = 2600;
constexpr uint32_t kShortestUs = 1600;

// The rest of the audio takes longer with the reverb and the delay. It is measured: the last
// block's time, less what the engines took of it.
void updateLimit(uint32_t moduleUs)
{
    static uint32_t lastModuleUs = 0;
    static float restUs = 200;
    Profiler::AudioProcessorUsage usage{};
    Profiler::getInstance()->getAudioProcessingUsageUs(usage);
    const float rest =
      std::max(static_cast<float>(usage.last) - static_cast<float>(lastModuleUs), 0.0f);
    lastModuleUs = moduleUs;
    restUs += (rest - restUs) * (rest > restUs ? 0.1f : 0.002f);
    module.setLimitUs(std::clamp<uint32_t>(
      kBlockUs - kMarginUs - static_cast<uint32_t>(std::min(restUs, 2000.0f)),
      kShortestUs,
      kLongestUs));
}

// ---- What the patch editor changes in the project, which isn't its business here

SynthPartSettings savedPart;
uint8_t savedInstrument = 0;

// ---- Files

std::string readText(const std::string& path)
{
    FileSystem* files = platform()->getFileSystem();
    if (!files->exists(path.c_str()))
    {
        return {};
    }
    auto [ok, file] = files->openFile(path.c_str(), FileSystem::kRead);
    if (!ok)
    {
        return {};
    }
    std::string text(std::min(files->getFileSize(file), kMaxSettings), '\0');
    const int32_t length = files->readFile(text.data(), text.size(), file);
    files->closeFile(file);
    text.resize(std::max<int32_t>(length, 0));
    return text;
}

bool writeText(const std::string& path, const std::string& text)
{
    FileSystem* files = platform()->getFileSystem();
    auto [ok, file] = files->openFile(path.c_str(), FileSystem::kWriteCreateNew);
    if (!ok)
    {
        return false;
    }
    const bool written =
      files->writeFile(text.data(), text.size(), file) == static_cast<int32_t>(text.size());
    files->closeFile(file);
    return written;
}

std::string setupFile(const std::string& folder)
{
    return folder + "/" + kSynthSetupFile;
}

// The settings follow, for when the folder is gone.
bool writeStartFile(const std::string& settings)
{
    return writeText(kSettingsPath, kSetupKey + setupFolder() + "\n" + settings);
}

// ---- The reverb, the delay and the master settings, which belong to the project

constexpr const char* kEffectsKey = "fx";
constexpr float kEffectSteps = 1000; // fractions are written as whole thousandths

template<typename Visitor>
void eachEffect(Visitor visit)
{
    auto& values = mtProject.values;
    visit("reverb_size", values.reverb.size, REVERB_SIZE_MIN, REVERB_SIZE_MAX);
    visit("reverb_damp", values.reverb.damp, REVERB_DAMP_MIN, REVERB_DAMP_MAX);
    visit("reverb_predelay", values.reverb.predelay, REVERB_PREDELAY_MIN, REVERB_PREDELAY_MAX);
    visit("reverb_diffusion", values.reverb.diffusion, REVERB_DIFFUSION_MIN, REVERB_DIFFUSION_MAX);
    visit("reverb_level", values.reverbVolume, REVERB_VOLUME_MIN, REVERB_VOLUME_MAX);
    visit("reverb_mute", values.reverbMute, 0, 1);
    visit("delay_feedback", values.delayFeedback, DELAY_FEEDBACK_MIN, DELAY_FEEDBACK_MAX);
    visit("delay_time", values.delayTime, DELAY_TIME_MIN, DELAY_TIME_MAX);
    visit("delay_mode", values.delayParams, 0, 255);
    visit("delay_filter", values.delayFilterFrequency, DELAY_FILTER_FREQ_MIN, DELAY_FILTER_FREQ_MAX);
    visit("delay_level", values.delayVolume, DELAY_VOLUME_MIN, DELAY_VOLUME_MAX);
    visit("delay_mute", values.delayMute, 0, 1);
    visit("limiter_attack", values.limiterAttack, LIMITER_ATTACK_MIN, LIMITER_ATTACK_MAX);
    visit("limiter_release", values.limiterRelease, 0, LIMITER_RELEASE_MAX);
    visit("limiter_threshold", values.limiterThreshold, LIMITER_THRESHOLD_MIN, LIMITER_THRESHOLD_MAX);
    visit("saturation", values.saturationType, 0, SaturationType::kSaturationTypeEnd - 1);
    visit("bass", values.bassBoost, BASS_BOOST_MIN, BASS_BOOST_MAX);
    visit("stereo", values.stereoBoost, STEREO_BOOST_MIN, STEREO_BOOST_MAX);
    visit("eq1", values.eqBandAdjustment[0], BAND_ADJUSTMENT_MIN, BAND_ADJUSTMENT_MAX);
    visit("eq2", values.eqBandAdjustment[1], BAND_ADJUSTMENT_MIN, BAND_ADJUSTMENT_MAX);
    visit("eq3", values.eqBandAdjustment[2], BAND_ADJUSTMENT_MIN, BAND_ADJUSTMENT_MAX);
    visit("eq4", values.eqBandAdjustment[3], BAND_ADJUSTMENT_MIN, BAND_ADJUSTMENT_MAX);
    visit("eq5", values.eqBandAdjustment[4], BAND_ADJUSTMENT_MIN, BAND_ADJUSTMENT_MAX);
}

// A line for each.
std::string formatEffects()
{
    std::string text;
    eachEffect(
      [&text](const char* name, auto& value, auto, auto)
      {
          constexpr float kSteps =
            std::is_floating_point_v<std::remove_reference_t<decltype(value)>> ? kEffectSteps : 1;
          text += std::string(kEffectsKey) + " " + name + " " +
                  std::to_string(std::lround(static_cast<float>(value) * kSteps)) + "\n";
      });
    return text;
}

// Leaves alone what the text doesn't mention.
void applyEffects(const std::string& settings)
{
    bool any = false;
    const std::string text = "\n" + settings;
    eachEffect(
      [&](const char* name, auto& value, auto lowest, auto highest)
      {
          using Value = std::remove_reference_t<decltype(value)>;
          constexpr float kSteps = std::is_floating_point_v<Value> ? kEffectSteps : 1;
          const std::string key = std::string("\n") + kEffectsKey + " " + name + " ";
          const size_t at = text.find(key);
          if (at == std::string::npos)
          {
              return;
          }
          const char* from = text.c_str() + at + key.size();
          char* rest = nullptr;
          const float number = static_cast<float>(strtol(from, &rest, 10)) / kSteps;
          if (rest == from)
          {
              return;
          }
          value = static_cast<Value>(
            std::clamp(number, static_cast<float>(lowest), static_cast<float>(highest)));
          any = true;
      });
    if (!any)
    {
        return;
    }
    // As when a project is opened.
    const auto& values = mtProject.values;
    engine.setDelayFeedback(values.delayFeedback);
    engine.setDelayTime(values.delayTime);
    engine.setDelayParams(values.delayParams);
    engine.setDelayFilterFrequency(values.delayFilterFrequency);
    engine.resetDelay();
    engine.setSaturationType(static_cast<SaturationType>(values.saturationType));
    engine.setLimiterAttack(values.limiterAttack);
    engine.setLimiterRelease(values.limiterRelease);
    engine.setLimiterThreshold(values.limiterThreshold);
    engine.setReverbSize(values.reverb.size);
    engine.setReverbDamp(values.reverb.damp);
    engine.setReverbPredelay(values.reverb.predelay);
    engine.setReverbDiffusion(values.reverb.diffusion);
    masterEnhancer.fiveBandsEq.change(mtProject.values.eqBandAdjustment);
    masterEnhancer.changeBassBoost(values.bassBoost);
    masterEnhancer.changeStereoBoost(values.stereoBoost);
    engine.refreshDelayVolume();
    engine.refreshReverbVolume();
    newFileManager.setProjectStructChanged();
}

// What the module starts with.
SynthModule::Setup readStartSetup()
{
    std::string text = readText(kSettingsPath);
    if (text.starts_with(kSetupKey))
    {
        std::string folder = text.substr(strlen(kSetupKey), text.find('\n') - strlen(kSetupKey));
        while (!folder.empty() && (folder.back() == '\r' || folder.back() == ' '))
        {
            folder.pop_back();
        }
        std::string settings = readText(setupFile(folder));
        if (!folder.empty() && !settings.empty())
        {
            setupFolder() = folder;
            return { .settings = std::move(settings), .folder = std::move(folder) };
        }
    }
    return { .settings = std::move(text), .folder = {} };
}
}

SynthModule& synthModule()
{
    return module;
}

void synthModuleMidiInit(UartMidi* uartMidi, UsbMidi* usbMidi)
{
    UartMidi::MidiReceiveActions uart{};
    uart.noteOn = noteOn;
    uart.noteOff = noteOff;
    uart.clock = clockTick;
    uart.start = nothing;
    uart.stop = stop;
    uart.songPosition = [](unsigned) {};
    uart.continueMessage = nothing;
    uart.controlChange = controlChange;
    uart.programChange = programChange;
    uart.pressure = pressure;
    uart.pitchBend = pitchBend;
    uartMidi->setReceiveActions(&uart);

    UsbMidi::MidiReceiveActions usb{};
    usb.realTime = usbRealTime;
    usb.noteOn = noteOn;
    usb.noteOff = noteOff;
    usb.songPosition = [](uint16_t) {};
    usb.controlChange = controlChange;
    usb.programChange = programChange;
    usb.pressure = pressure;
    usb.pitchBend = pitchBend;
    usbMidi->setReceiveActions(&usb);
}

void synthModuleStart()
{
    if (started)
    {
        return;
    }
    started = true;

    // Synth::init has given the module its external memory.
    SynthModuleHeap::addFast(fastMemory, sizeof(fastMemory));
    size_t reverbBytes = 0;
    uint16_t* reverbBuffer = synthModuleReverbBuffer(reverbBytes);
    SynthModuleHeap::addFast(reverbBuffer, reverbBytes);
    {
        SynthModuleHeap::Scope heap(SynthModuleHeap::Memory::kExternal);
        engine.startModuleReverb(new uint16_t[reverbBytes / sizeof(uint16_t)]);
    }

    Synth& synth = TrackerImpl::getInstance()->getSynth();
    for (int part = 0; part < kSynthParts; part++)
    {
        synth.silencePart(part);
        synth.setVoiceCount(part, 0);
    }

    const SynthModule::Host host = {
        .cycles = [] { return platform()->getTimer()->clockCycles(); },
        .cyclesPerUs = platform()->getTimer()->clockCyclesPerUs(),
        .lockAudio = [] { DISABLE_AUDIO_INTERRUPTS(); },
        .unlockAudio = [] { ENABLE_AUDIO_INTERRUPTS(); },
        .attach =
          [](std::span<std::shared_ptr<polysynth::Instrument>> instruments)
        {
            return TrackerImpl::getInstance()->getSynth().attachModuleInstruments(
              instruments, [] { return tiny_optional<float>(tempo); });
        },
    };
    SynthModule::Setup setup = readStartSetup();
    applyEffects(setup.settings);
    module.start(host,
                 synth.getHost(),
                 synth.getPatchStore(),
                 synth.getWorkspacePatchStore(),
                 std::move(setup));
    rendering = true;
}

void synthModuleUpdate()
{
    platform()->getUartMidi()->setThru(mtConfig.midi.synthModuleOut == 0);
    if (!cardSuspended && platform()->getFileSystem()->isSdCardInserted())
    {
        module.update();
    }
    if (const char* error = polysynth::takePluginError())
    {
        mtPopups.show(0, error);
    }
}

const std::string& synthModuleSetup()
{
    return setupFolder();
}

bool synthModuleSaveSetup(const std::string& folder)
{
    FileSystem* files = platform()->getFileSystem();
    if (folder.empty() || cardSuspended || !files->isSdCardInserted() ||
        !SdPaths::ensureDir(files, folder) || !module.saveEdits(folder))
    {
        return false;
    }
    const std::string text = module.formatSettings() + formatEffects();
    if (!writeText(setupFile(folder), text))
    {
        return false;
    }
    setupFolder() = folder;
    return writeStartFile(text);
}

bool synthModuleLoadSetup(const std::string& folder)
{
    if (cardSuspended || !platform()->getFileSystem()->isSdCardInserted())
    {
        return false;
    }
    std::string text = readText(setupFile(folder));
    if (text.empty())
    {
        return false;
    }
    synthModuleEndEdit();
    applyEffects(text);
    setupFolder() = folder;
    writeStartFile(text); // if not, the module only starts with another one
    module.loadSetup({ .settings = std::move(text), .folder = folder });
    return true;
}

void synthModuleSuspendCard(bool suspended)
{
    cardSuspended = suspended;
}

bool synthModuleBeginEdit(int slot)
{
    synthModuleEndEdit();
    Synth& synth = TrackerImpl::getInstance()->getSynth();
    auto& part = mtProject.values.synthPart[0];
    savedPart = part;
    savedInstrument = mtProject.values.lastUsedInstrument;
    if (!synth.bindModuleSlot(slot))
    {
        return false;
    }
    mtProject.values.lastUsedInstrument = SYNTH_INSTRUMENTS_START_IDX;
    part.synthType = synth.getInstrumentTypeIdx(0);
    part.voiceCount = module.voices(slot);
    snprintf(part.patchName, sizeof(part.patchName), "%s", synth.getPatchName(0).c_str());
    return true;
}

void synthModuleEndEdit()
{
    if (module.editedSlot() < 0)
    {
        return;
    }
    TrackerImpl::getInstance()->getSynth().unbindModuleSlot();
    mtProject.values.synthPart[0] = savedPart;
    mtProject.values.lastUsedInstrument = savedInstrument;
}

void synthModuleSetEngine(int slot, int typeIndex)
{
    Synth& synth = TrackerImpl::getInstance()->getSynth();
    const auto& types = synth.getSynthTypes();
    if (typeIndex < 0 || typeIndex >= static_cast<int>(types.size()))
    {
        return;
    }
    if (module.state(slot) == SynthModule::SlotState::kMissing)
    {
        module.setMissingEngine(slot, synth.getInstrumentTypeName(typeIndex).c_str());
        return;
    }
    if (!synthModuleBeginEdit(slot))
    {
        return;
    }
    const int voices = std::max(module.voices(slot), 1);
    synth.setInstrumentType(0, types[typeIndex]);
    synthModuleEndEdit();
    module.setVoices(slot, voices);
    module.selectPatch(slot, 0);
}

bool synthModuleRender(
  std::array<std::array<polysynth::sample_t, polysynth::kAudioBufferSize>, 4>& out, bool& sends)
{
    if (!rendering)
    {
        return false;
    }
    Timer* timer = platform()->getTimer();
    const uint32_t start = timer->clockCycles();
    SynthModule::Out to = {
        .main = { polysynth::AudioBufferRef(out[0]), polysynth::AudioBufferRef(out[1]) },
        .delay = polysynth::AudioBufferRef(out[2]),
        .reverb = polysynth::AudioBufferRef(out[3]),
    };
    module.render(to);
    sends = to.sends;
    updateLimit((timer->clockCycles() - start) / timer->clockCyclesPerUs());
    return true;
}
#endif
