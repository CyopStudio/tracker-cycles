#if defined(SYNTH_MODULE) && defined(FEATURE_SYNTH)
#include "SynthModuleDevice.h"
#include "SynthModule.h"
#include "SynthModuleHeap.h"

#include "Platform.h"
#include "Synth.h"
#include "TrackerImpl.h"
#include "interruptsControl.h"
#include "mtStructs.h"

#include <algorithm>
#include <cstring>

extern uint16_t* synthModuleReverbBuffer(size_t& bytes);

namespace
{
constexpr const char* kSettingsPath = "/SynthModule.txt";
constexpr size_t kMaxSettings = 4096;

// Internal RAM that the CPU reads without waiting: what the audio code leaves free of the
// instruction RAM. The reverb's buffer joins it.
__attribute__((section(".noinit.$SRAM_ITC"), aligned(16))) uint8_t fastMemory[64 * 1024];

SynthModule module;
bool started = false;
volatile bool rendering = false;
bool cardSuspended = false;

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

std::string readSettings()
{
    FileSystem* files = platform()->getFileSystem();
    if (!files->exists(kSettingsPath))
    {
        return {};
    }
    auto [ok, file] = files->openFile(kSettingsPath, FileSystem::kRead);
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
    module.start(host, synth.getHost(), synth.getPatchStore(), readSettings());
    rendering = true;
}

void synthModuleUpdate()
{
    if (!cardSuspended && platform()->getFileSystem()->isSdCardInserted())
    {
        module.update();
    }
}

bool synthModuleSaveSettings()
{
    FileSystem* files = platform()->getFileSystem();
    if (cardSuspended || !files->isSdCardInserted())
    {
        return false;
    }
    const std::string text = module.formatSettings();
    auto [ok, file] = files->openFile(kSettingsPath, FileSystem::kWriteCreateNew);
    if (!ok)
    {
        return false;
    }
    const bool written =
      files->writeFile(text.data(), text.size(), file) == static_cast<int32_t>(text.size());
    files->closeFile(file);
    return written;
}

void synthModuleSuspendCard(bool suspended)
{
    cardSuspended = suspended;
}

bool synthModuleRender(polysynth::AudioBufferStereoRef out)
{
    if (!rendering)
    {
        return false;
    }
    module.render(out);
    return true;
}
#endif
