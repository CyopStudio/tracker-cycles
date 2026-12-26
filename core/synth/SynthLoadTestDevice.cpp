#if defined(SYNTH_LOAD_TEST) && defined(FEATURE_SYNTH)
#include "SynthLoadTestDevice.h"
#include "SynthLoadTest.h"
#include "SynthLoadTestHeap.h"

#include "Platform.h"
#include "Profiler.h"
#include "Synth.h"
#include "TrackerImpl.h"
#include "core/interfacePopups.h"
#include "fileManager.h"
#include "interruptsControl.h"
#include "mtStructs.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

extern int16_t* externalRamEffectsBuff;
extern uint16_t* synthLoadTestReverbBuffer(size_t& bytes);

namespace
{
constexpr const char* kReportPath = "/synth_load.txt";
constexpr uint32_t kSettleMs = 5000;
constexpr uint8_t kPopupSeconds = 120;

// The test borrows the Sample Editor's buffers, which nothing uses outside that screen.
constexpr size_t kHeapSize = 4 * 1024 * 1024;

// Internal RAM that the CPU reads without waiting: what the audio code leaves free of the
// instruction RAM, and the reverb's buffer.
__attribute__((section(".noinit.$SRAM_ITC"), aligned(16))) uint8_t fastMemory[64 * 1024];

constexpr size_t kReportSize = 64 * 1024;

SynthLoadTest test;
volatile bool started = false;
bool finished = false;
char* reportText = nullptr;
size_t reportLength = 0;
char screenLines[3][64];
uint32_t screenMs = 0;

Platform* platform()
{
    return TrackerImpl::getInstance()->getPlatform();
}

void showScreen()
{
    screenMs = platform()->getTimer()->millis();
    mtPopups.show(0, screenLines[0], screenLines[1], screenLines[2], kPopupSeconds);
}

void setScreen(const char* line1, const char* line2, const char* line3)
{
    snprintf(screenLines[0], sizeof(screenLines[0]), "%s", line1);
    snprintf(screenLines[1], sizeof(screenLines[1]), "%s", line2);
    snprintf(screenLines[2], sizeof(screenLines[2]), "%s", line3);
    showScreen();
}

void addReport(const char* text)
{
    const size_t length = std::min(strlen(text), kReportSize - reportLength);
    memcpy(reportText + reportLength, text, length);
    reportLength += length;
}

void writeReport()
{
    FileSystem* files = platform()->getFileSystem();
    auto [ok, file] = files->openFile(kReportPath, FileSystem::kWriteCreateNew);
    if (!ok)
    {
        return;
    }
    // Through a small internal buffer, so the SD driver never sees an external RAM address.
    static uint8_t chunk[512];
    for (size_t at = 0; at < reportLength; at += sizeof(chunk))
    {
        const size_t length = std::min(sizeof(chunk), reportLength - at);
        memcpy(chunk, reportText + at, length);
        if (files->writeFile(chunk, length, file) != static_cast<int32_t>(length))
        {
            break;
        }
    }
    files->closeFile(file);
}

void begin()
{
    if (mtProject.used_memory > EDIT_BUFF_OFFSET)
    {
        finished = true;
        setScreen("Synth load test", "The project's samples are too big", "Open a small one and restart");
        return;
    }
    auto* memory = reinterpret_cast<uint8_t*>(externalRamEffectsBuff);
    SynthLoadTestHeap::initExternal(memory, kHeapSize);
    SynthLoadTestHeap::addFast(fastMemory, sizeof(fastMemory));
    size_t reverbBytes = 0;
    uint16_t* reverbBuffer = synthLoadTestReverbBuffer(reverbBytes);
    SynthLoadTestHeap::addFast(reverbBuffer, reverbBytes);
    reportText = reinterpret_cast<char*>(memory + kHeapSize);
    reportLength = 0;

    Synth& synth = TrackerImpl::getInstance()->getSynth();
    for (int part = 0; part < kSynthParts; part++)
    {
        synth.silencePart(part);
        synth.setVoiceCount(part, 0);
    }

    Timer* timer = platform()->getTimer();
    SynthLoadTest::Host host = {
        .cycles = [] { return platform()->getTimer()->clockCycles(); },
        .cyclesPerUs = timer->clockCyclesPerUs(),
        .freeHeap = [] { return static_cast<uint32_t>(Profiler::getInstance()->freeRamBytes()); },
        .lockAudio = [] { DISABLE_AUDIO_INTERRUPTS(); },
        .unlockAudio = [] { ENABLE_AUDIO_INTERRUPTS(); },
        .audioUs =
          [](int& average, int& worst)
        {
            Profiler::AudioProcessorUsage usage{};
            Profiler::getInstance()->getAudioProcessingUsageUs(usage);
            average = usage.average;
            worst = usage.maximum;
        },
        .resetAudioUs = [] { Profiler::getInstance()->resetMeasuringAudio(); },
        .report = addReport,
        .flushReport = writeReport,
        .screen = setScreen,
        .attach = [](std::span<std::shared_ptr<polysynth::Instrument>> instruments)
        { return TrackerImpl::getInstance()->getSynth().attachTestInstruments(instruments); },
    };
    addReport("Build " __DATE__ " " __TIME__ "\n");
    test.start(host, synth.getHost(), synth.getPatchStore());
    started = true;
}
}

void synthLoadTestUpdate()
{
    static uint32_t busyMs = 0;
    const uint32_t now = platform()->getTimer()->millis();
    if (finished || started)
    {
        if (!finished)
        {
            finished = !test.update();
        }
        // The popup hides itself after a while; the result should stay up.
        if (now - screenMs > (kPopupSeconds - 20) * 1000u)
        {
            showScreen();
        }
        return;
    }
    if (newFileManager.getStatus() != fmIdle)
    {
        busyMs = now;
        return;
    }
    if (now - busyMs > kSettleMs)
    {
        begin();
    }
}

bool synthLoadTestRender(polysynth::AudioBufferStereoRef out)
{
    if (!started)
    {
        return false;
    }
    test.render(out);
    return true;
}
#endif
