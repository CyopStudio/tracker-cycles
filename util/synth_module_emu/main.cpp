// Runs core/synth/SynthModule with the real PolySynth host and the real .psyn plugins on
// QEMU's Cortex-M7 board, and plays it over MIDI. Checks what it does, not how fast: "cycles" are
// instructions (qemu -icount shift=0). Ends with "0 failed" when all is well.
#include "SynthModule.h"
#include "SynthModuleHeap.h"
#include "SynthModuleView.h"
#include "screen_dump.h"

#include "PolySynth/FileSystem.h"
#include "PolySynth/SampleStore.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

extern "C"
{
    extern uint32_t __data_start, __data_end, __data_load, __bss_start__, __bss_end__, __stack;
    extern char end, __heap_limit;
    void initialise_monitor_handles();
    void __libc_init_array();
    int main();
    void* __dso_handle = nullptr;
    int __aeabi_atexit(void*, void (*)(void*), void*) { return 0; }
    void _init() {}
    void _fini() {}

    void* _sbrk(ptrdiff_t bytes)
    {
        static char* top = &end;
        if (top + bytes > &__heap_limit)
        {
            return reinterpret_cast<void*>(-1);
        }
        char* before = top;
        top += bytes;
        return before;
    }

    __attribute__((naked)) void Reset_Handler()
    {
        asm volatile("ldr r0, =__stack\n mov sp, r0\n b start_c\n .ltorg\n");
    }

    void start_c()
    {
        *reinterpret_cast<volatile uint32_t*>(0xE000ED88) = 0xFu << 20; // FPU on
        asm volatile("dsb\n isb");
        memcpy(&__data_start, &__data_load, (char*)&__data_end - (char*)&__data_start);
        memset(&__bss_start__, 0, (char*)&__bss_end__ - (char*)&__bss_start__);
        initialise_monitor_handles();
        __libc_init_array();
        exit(main());
    }

    void fault(const uint32_t* stacked, unsigned long link)
    {
        printf("FAULT link %08lx ipsr %lu hfsr %08lx cfsr %08lx bfar %08lx pc %08lx lr %08lx\n",
               link,
               stacked[7] & 0x1FFul,
               *reinterpret_cast<volatile unsigned long*>(0xE000ED2C),
               *reinterpret_cast<volatile unsigned long*>(0xE000ED28),
               *reinterpret_cast<volatile unsigned long*>(0xE000ED38),
               static_cast<unsigned long>(stacked[6]),
               static_cast<unsigned long>(stacked[5]));
        exit(3);
    }

    __attribute__((naked)) void Fault_Handler()
    {
        asm volatile("mov r0, sp\n mov r1, lr\n b fault\n");
    }
}

__attribute__((section(".vectors"), used)) void* const vectors[16] = {
    &__stack,
    (void*)Reset_Handler,
    (void*)Fault_Handler,
    (void*)Fault_Handler,
    (void*)Fault_Handler,
    (void*)Fault_Handler,
    (void*)Fault_Handler,
};

// As platforms/imx/source/cpp_config.cpp does in a module image.
void* operator new(size_t size)
{
    void* ptr = SynthModuleHeap::alloc(size);
    return ptr != nullptr ? ptr : malloc(size);
}
void* operator new[](size_t size) { return operator new(size); }
void operator delete(void* ptr) noexcept
{
    if (!SynthModuleHeap::free(ptr))
    {
        free(ptr);
    }
}
void operator delete[](void* ptr) noexcept { operator delete(ptr); }
void operator delete(void* ptr, size_t) noexcept { operator delete(ptr); }
void operator delete[](void* ptr, size_t) noexcept { operator delete(ptr); }

void disableAudioInterrupt() {}
void enableAudioInterrupt() {}

namespace
{
// Directories are listed in <dir>/index.txt (semihosting has no directory calls).
class HostFiles : public polysynth::FileSystem
{
  public:
    explicit HostFiles(std::string root)
      : root(std::move(root))
    {
    }
    std::vector<std::string_view> listFiles(const std::string& path,
                                            std::function<bool(const std::string&)> matcher,
                                            tiny_optional<int>) override
    {
        names.clear();
        std::vector<std::string_view> found;
        FILE* f = fopen((root + path + "/index.txt").c_str(), "r");
        if (f == nullptr)
        {
            return found;
        }
        char line[128];
        while (fgets(line, sizeof(line), f) != nullptr)
        {
            line[strcspn(line, "\r\n")] = 0;
            if (!matcher || matcher(line))
            {
                names.emplace_back(line);
            }
        }
        fclose(f);
        for (auto& name : names)
        {
            found.emplace_back(name);
        }
        return found;
    }
    std::optional<FileHandle> open(const std::string& path, OpenOptions options) override
    {
        FILE* f = fopen((root + path).c_str(), options == OpenOptions::kWrite ? "wb" : "rb");
        return f != nullptr ? std::optional<FileHandle>(f) : std::nullopt;
    }
    void close(FileHandle file) override { fclose(static_cast<FILE*>(file)); }
    bool write(FileHandle file, std::span<const uint8_t> data) override
    {
        return fwrite(data.data(), 1, data.size(), static_cast<FILE*>(file)) == data.size();
    }
    int32_t read(FileHandle file, std::span<uint8_t> buf) override
    {
        return static_cast<int32_t>(fread(buf.data(), 1, buf.size(), static_cast<FILE*>(file)));
    }
    bool seek(FileHandle file, int offset) override
    {
        return fseek(static_cast<FILE*>(file), offset, SEEK_CUR) == 0;
    }
    void createFolder(const std::string&) override {}

  private:
    std::string root;
    std::vector<std::string> names;
};

__attribute__((section(".psram"), aligned(32))) uint8_t pool[7 * 1024 * 1024];
__attribute__((section(".psram"), aligned(32))) uint8_t moduleHeap[1024 * 1024];
size_t poolUsed = 0;

std::shared_ptr<polysynth::Synth> synth;
std::shared_ptr<polysynth::PatchStore> store;
std::shared_ptr<polysynth::PatchStore> setupStore;

volatile uint32_t* const sysTick = reinterpret_cast<volatile uint32_t*>(0xE000E010);

uint32_t cycles()
{
    // 25 MHz SysTick on the virtual clock: 40 instructions a tick. 24 bits last 0.67 s of it.
    static uint32_t last = 0xFFFFFF;
    static uint32_t total = 0;
    const uint32_t now = sysTick[2];
    total += (last - now) & 0xFFFFFF;
    last = now;
    return total * 40;
}

SynthModule module;
std::array<std::array<float, polysynth::kAudioBufferSize>, 4> out; // left, right, delay, reverb
int failed = 0;
using Message = SynthModule::Message;
using State = SynthModule::SlotState;

void expect(bool ok, const char* what, int slot = -1)
{
    if (!ok)
    {
        failed++;
        printf("FAILED: %s %s\n", slot >= 0 ? module.name(slot) : "", what);
    }
}

struct Level
{
    float left = 0;
    float right = 0;
    float delay = 0;
    float reverb = 0;
    [[nodiscard]] float peak() const { return std::max(left, right); }
};

// Runs both the main loop and the audio interrupt.
Level play(int blocks)
{
    Level level;
    for (int b = 0; b < blocks; b++)
    {
        module.update();
        SynthModule::Out to = {
            .main = { polysynth::AudioBufferRef(out[0]), polysynth::AudioBufferRef(out[1]) },
            .delay = polysynth::AudioBufferRef(out[2]),
            .reverb = polysynth::AudioBufferRef(out[3]),
        };
        module.render(to);
        for (int i = 0; i < polysynth::kAudioBufferSize; i++)
        {
            expect(out[0][i] > -1.0f && out[0][i] < 1.0f && out[1][i] > -1.0f && out[1][i] < 1.0f,
                   "sample out of range");
            level.left = std::max(level.left, std::fabs(out[0][i]));
            level.right = std::max(level.right, std::fabs(out[1][i]));
            if (to.sends)
            {
                level.delay = std::max(level.delay, std::fabs(out[2][i]));
                level.reverb = std::max(level.reverb, std::fabs(out[3][i]));
            }
        }
    }
    return level;
}

void send(int slot, Message message, int data1, int data2 = 0)
{
    module.midi(message, module.channel(slot), data1, data2);
}

SynthModule::Host host()
{
    return { .cycles = cycles,
             .cyclesPerUs = CLOCK_MHZ,
             .lockAudio = [] {},
             .unlockAudio = [] {},
             .attach = [](std::span<std::shared_ptr<polysynth::Instrument>> instruments)
             {
                 synth->setup(
                   instruments, {}, nullptr, [] { return tiny_optional<float>(120.0f); });
                 return 0;
             } };
}

unsigned heapInUse()
{
    const struct mallinfo info = mallinfo();
    return info.uordblks;
}

// Every engine loads, plays on its own channel only, and stops.
void testEngines()
{
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        expect(module.state(s) == State::kReady, "didn't load", s);
        const float before = play(20).peak();
        send(s, Message::kNoteOn, 60, 100);
        const Level level = play(120);
        const uint32_t others = module.noteCount((s + 1) % SynthModule::kSlots);
        send(s, Message::kNoteOff, 60);
        const float after = (play(2500), play(20).peak());
        printf("%-4s channel %2d, %2d patches, playing %2d \"%s\": peak %.3f / %.3f, before %.4f, after %.4f\n",
               module.name(s),
               module.channel(s),
               module.patchCount(s),
               module.patchIndex(s),
               module.patchName(s, module.patchIndex(s)).c_str(),
               level.left,
               level.right,
               before,
               after);
        expect(level.peak() > 0.02f, "silent", s);
        expect(before < 0.01f, "something else is sounding", s);
        expect(after < 0.02f, "a note hangs", s);
        expect(module.noteCount(s) > 0 && others == module.noteCount((s + 1) % SynthModule::kSlots),
               "wrong channel",
               s);
    }
}

// Program change, controls and note in one go, as tracker-cycles sends them.
void testControls()
{
    const int acd = 0;
    module.allNotesOff();
    const int patch = (module.patchIndex(acd) + 5) % module.patchCount(acd);
    send(acd, Message::kProgram, patch);
    send(acd, Message::kControl, 7, 0);
    send(acd, Message::kNoteOn, 48, 100);
    const float muted = (play(4), play(60).peak());
    expect(module.patchIndex(acd) == patch, "program change", acd);
    expect(module.level(acd) == 0 && muted < 0.001f, "volume after a program change", acd);
    send(acd, Message::kControl, 7, 127);
    send(acd, Message::kControl, 10, 0);
    const Level left = (play(4), play(60));
    printf("panned left: %.3f / %.3f\n", left.left, left.right);
    expect(left.left > 0.02f && left.right < 0.001f, "pan", acd);
    send(acd, Message::kControl, 10, 64);
    send(acd, Message::kNoteOff, 48);
    module.selectPatch(acd, 0);
    play(300);
    module.setLevel(acd, 60);

    // Closing the filter has to be heard.
    float open = 0;
    for (int cutoff : { 127, 5 })
    {
        send(acd, Message::kControl, 77, 64);
        send(acd, Message::kControl, 71, 0);
        send(acd, Message::kControl, 74, cutoff);
        send(acd, Message::kNoteOn, 72, 100);
        const float level = (play(20), play(80).peak());
        send(acd, Message::kNoteOff, 72);
        play(200);
        printf("cutoff %d: %.3f\n", cutoff, level);
        expect(cutoff == 127 || level < open * 0.7f, "cutoff", acd);
        open = level;
    }

    // Each drum has its own controls: its level at 0 mutes it alone.
    const int perc = 4;
    for (int muted : { 0, 1 })
    {
        send(perc, Message::kControl, 12 + 49, muted ? 0 : 64);
        float level[2];
        for (int drum = 0; drum < 2; drum++)
        {
            play(300);
            send(perc, Message::kNoteOn, drum == 0 ? 60 : 62, 127);
            level[drum] = play(40).peak();
            send(perc, Message::kNoteOff, drum == 0 ? 60 : 62);
        }
        printf("kick %s: kick %.3f, snare %.3f\n", muted ? "muted" : "on", level[0], level[1]);
        expect((level[0] < 0.01f) == (muted == 1) && level[1] > 0.02f, "drum level", perc);
    }
    module.selectPatch(perc, module.patchIndex(perc));
    play(10);
}

// The fundamental, from the best match of the sound with itself a little later.
float pitch()
{
    constexpr int kLength = 4096;
    static float sound[kLength];
    for (int at = 0; at < kLength; at += polysynth::kAudioBufferSize)
    {
        play(1);
        std::copy(out[0].begin(), out[0].end(), sound + at);
    }
    float best = 0;
    int bestLag = 1;
    for (int lag = 60; lag < 1000; lag++)
    {
        float sum = 0;
        float energy = 0;
        for (int i = 0; i + 1000 < kLength; i++)
        {
            sum += sound[i] * sound[i + lag];
            energy += sound[i + lag] * sound[i + lag];
        }
        const float match = sum / std::sqrt(energy + 1e-9f);
        if (match > best * 1.02f)
        {
            best = match;
            bestLag = lag;
        }
    }
    return 44100.0f / static_cast<float>(bestLag);
}

void testBend()
{
    int bending = 0;
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        float hz[2];
        for (int bent : { 0, 1 })
        {
            send(s, Message::kNoteOn, 60, 100);
            send(s, Message::kBend, 0, bent ? 0 : 64);
            play(40);
            hz[bent] = pitch();
            send(s, Message::kNoteOff, 60);
            send(s, Message::kBend, 0, 64);
            play(1500);
        }
        printf("%-4s note 60: %.0f Hz, bent down %.0f Hz\n", module.name(s), hz[0], hz[1]);
        bending += hz[1] < hz[0] * 0.97f ? 1 : 0;
    }
    expect(bending >= 4, "pitch bend");
}

// A busy set, with everything that MIDI can do, on all engines at once.
void testStress()
{
    uint32_t seed = 1;
    auto random = [&seed](int below)
    {
        seed = seed * 1664525 + 1013904223;
        return static_cast<int>((seed >> 16) % below);
    };
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        module.setVoices(s, 1 + s % 3);
    }
    play(20);
    unsigned heap = 0;
    for (int round = 0; round < 4; round++)
    {
        for (int b = 0; b < 500; b++)
        {
            for (int n = random(6); n > 0; n--)
            {
                const int s = random(SynthModule::kSlots);
                const int kind = random(100);
                if (kind < 45)
                {
                    send(s, Message::kNoteOn, 30 + random(60), 1 + random(127));
                }
                else if (kind < 80)
                {
                    send(s, Message::kNoteOff, 30 + random(60));
                }
                else if (kind < 94)
                {
                    const int cc = random(120);
                    send(s, Message::kControl, cc == 7 || cc == 10 ? 1 : cc, random(128));
                }
                else if (kind < 96)
                {
                    send(s, Message::kProgram, random(128));
                }
                else if (kind < 98)
                {
                    send(s, Message::kBend, random(128), random(128));
                }
                else if (kind < 99)
                {
                    send(s, Message::kPressure, random(128));
                }
                else
                {
                    module.setVoices(s, random(4));
                }
            }
            play(1);
        }
        for (int s = 0; s < SynthModule::kSlots; s++)
        {
            module.setVoices(s, 1);
            module.selectPatch(s, 0);
        }
        module.allNotesOff();
        play(30);
        printf("stress %d: heap %u, module heap %u internal, %u external, %u overloads\n",
               round,
               heapInUse(),
               static_cast<unsigned>(SynthModuleHeap::usedFast()),
               static_cast<unsigned>(SynthModuleHeap::usedExternal()),
               static_cast<unsigned>(module.overloads()));
        if (round == 1)
        {
            heap = heapInUse();
        }
    }
    expect(heapInUse() < heap + 2048, "the heap keeps growing");
    play(2000);
    expect(play(100).peak() < 0.02f, "a note hangs after the stress test");
}

// What goes to the effects follows the slot's sends and its level.
void testSends()
{
    for (int s : { 0, 4 })
    {
        const char* name = module.name(s);
        auto hit = [s]
        {
            play(400);
            send(s, Message::kNoteOn, 62, 110);
            const Level level = play(60);
            send(s, Message::kNoteOff, 62);
            return level;
        };
        module.allNotesOff();
        const Level dry = (play(400), hit());
        module.setReverb(s, 100);
        const Level wet = hit();
        send(s, Message::kControl, 9, 127);
        const Level both = hit();
        module.setLevel(s, 0);
        const Level muted = (play(4), hit());
        module.setLevel(s, 60);
        module.setReverb(s, 0);
        module.setDelay(s, 0);
        const Level after = (play(6), hit());
        printf("%-4s sends delay / reverb: off %.3f / %.3f, reverb %.3f / %.3f, both %.3f / %.3f, "
               "muted %.3f / %.3f\n",
               name,
               dry.delay,
               dry.reverb,
               wet.delay,
               wet.reverb,
               both.delay,
               both.reverb,
               muted.delay,
               muted.reverb);
        expect(dry.delay == 0 && dry.reverb == 0 && after.delay == 0 && after.reverb == 0,
               "sends when off",
               s);
        expect(wet.reverb > 0.01f && wet.delay == 0, "reverb send", s);
        expect(both.delay > 0.01f && both.reverb > 0.01f, "delay send", s);
        expect(muted.delay < 0.001f && muted.reverb < 0.001f, "sends ignore the level", s);
    }
}

// The same calls as Synth.cpp makes for the stock patch editor.
void testEditor()
{
    const int slot = 2;
    std::atomic<bool> busy = false;
    send(slot, Message::kNoteOn, 60, 100);
    play(20);
    SynthModule::Loan loan = module.beginEdit(slot, &busy);
    expect(loan.patch != nullptr && loan.instrument->getVoiceCount() == module.voices(slot), "loan");
    expect(module.beginEdit(1, &busy).patch == nullptr, "two loans");
    const std::string before = module.patchName(slot);
    send(slot, Message::kProgram, 3);
    play(10);
    expect(module.patchName(slot) == before, "a program change disturbs the editor");

    // Another engine, that also plays in another slot.
    for (const char* wanted : { "OXIDE", "ACD", "PERC", "DIRT" })
    {
        busy = true;
        play(4);
        int type = 0;
        for (int id : synth->getInstrumentTypeIds())
        {
            type = synth->getInstrumentName(id) == wanted ? id : type;
        }
        loan.instrument->setVoiceCount(0);
        std::shared_ptr<polysynth::Patch> patch;
        {
            SynthModuleHeap::Scope heap(SynthModuleHeap::Memory::kFast);
            patch = store->createPatch(type);
        }
        loan.patch = patch;
        module.adoptPatch(type, patch, "Init");
        loan.instrument->assignPatch(patch);
        {
            SynthModuleHeap::Scope heap(SynthModuleHeap::Memory::kFastVoice);
            loan.instrument->setVoiceCount(1);
        }
        send(slot, Message::kNoteOn, 50, 100); // waits
        busy = false;
        const float level = play(60).peak();
        send(slot, Message::kNoteOff, 50);
        printf("%s in slot %d: %.3f, %d patches, patch \"%s\"\n",
               module.name(slot),
               slot + 1,
               level,
               module.patchCount(slot),
               module.patchName(slot).c_str());
        expect(strcmp(module.name(slot), wanted) == 0, "engine's name", slot);
        expect(strcmp(wanted, "OXIDE") == 0 || level > 0.01f, "silent after a new engine", slot);
        play(400);
    }
    module.endEdit(true);
    expect(module.edited(slot), "edited mark");
    send(slot, Message::kProgram, 3);
    play(10);
    expect(module.patchIndex(slot) == 3 && !module.edited(slot), "program change after the editor");

    // A plugin file that was replaced.
    const std::string name = module.patchName(slot);
    const int type = module.beginEdit(slot, &busy).typeId;
    module.endEdit(false);
    module.releaseEngine(type);
    play(4);
    module.reloadEngine(type);
    send(slot, Message::kNoteOn, 50, 100);
    const float level = play(120).peak();
    send(slot, Message::kNoteOff, 50);
    expect(module.patchName(slot) == name && level > 0.01f, "plugin reload", slot);
}

// No synth is louder than its level, and the sum is turned down rather than distorted.
void testLoudness()
{
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        module.takePeak(s);
        send(s, Message::kNoteOn, 48, 127);
        play(200);
        send(s, Message::kNoteOff, 48);
        const float peak = module.takePeak(s);
        printf("%-4s at %d: %.3f\n", module.name(s), module.level(s), peak);
        expect(peak <= 0.361f, "louder than its level", s);
    }
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        module.setLevel(s, 100);
        send(s, Message::kNoteOn, 48, 127);
    }
    const Level attack = play(20);
    int over = 0;
    constexpr int kBlocks = 300;
    for (int b = 0; b < kBlocks; b++)
    {
        over += play(1).peak() > 0.93f ? 1 : 0;
    }
    printf("all at 100: first %.3f, then above the ceiling in %d of %d blocks\n",
           attack.peak(),
           over,
           kBlocks);
    expect(over <= kBlocks / 20, "the limiter lets too much through");
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        send(s, Message::kNoteOff, 48);
        module.setLevel(s, 60);
    }
}

void testMute()
{
    auto peakOf = [](int s)
    {
        play(6); // the gain has settled
        module.takePeak(s);
        send(s, Message::kNoteOn, 48, 127);
        play(60);
        send(s, Message::kNoteOff, 48);
        return module.takePeak(s);
    };
    module.setMuted(0, true);
    expect(!module.audible(0) && peakOf(0) == 0 && peakOf(2) > 0.05f, "mute");
    module.setMuted(0, false);
    expect(peakOf(0) > 0.05f, "unmute");
    module.setSoloed(2, true);
    module.setSoloed(2, true); // twice is once
    expect(peakOf(0) == 0 && peakOf(2) > 0.05f, "solo");
    module.setSoloed(3, true);
    module.setMuted(2, true);
    expect(peakOf(0) == 0 && peakOf(2) == 0 && peakOf(3) > 0.05f, "two solos, one muted");
    module.setMuted(2, false);
    module.setSoloed(2, false);
    module.setSoloed(3, false);
    expect(peakOf(0) > 0.05f && peakOf(2) > 0.05f, "no solo");
}

// The CP303: one voice, overlapping notes slide, high velocities are accents, and what it costs.
void testTb303()
{
    const int slot = 1;
    module.loadSetup({ "slot 1 engine ACD channel 7 voices 1 level 60 patch Kaini\n"
                       "slot 2 engine TB303 channel 8 voices 4 level 60 patch Clean Unit\n" // its first name,
                       "" });
    play(40);
    printf("%s", module.describeControls(slot).c_str());
    expect(strcmp(module.name(slot), "CP303") == 0 && module.state(slot) == State::kReady, "engine", slot);
    expect(module.voices(slot) == 1, "more than one voice", slot);
    expect(module.patchName(slot) == "Clean Unit" && module.patchCount(slot) == 11, "patches", slot);

    const auto rms = [](int blocks)
    {
        float sum = 0;
        for (int b = 0; b < blocks; b++)
        {
            play(1);
            for (const float x : out[0])
            {
                sum += x * x;
            }
        }
        return std::sqrt(sum / static_cast<float>(blocks * polysynth::kAudioBufferSize));
    };
    for (int p = 0; p < module.patchCount(slot); p++)
    {
        module.selectPatch(slot, p);
        play(400);
        float level[2];
        for (const int accent : { 0, 1 })
        {
            send(slot, Message::kNoteOn, 36, accent ? 127 : 80);
            level[accent] = (play(4), rms(40));
            send(slot, Message::kNoteOff, 36);
            play(600);
        }
        printf("%-12s rms %.3f, accented %.3f\n", module.patchName(slot).c_str(), level[0], level[1]);
        expect(level[0] > 0.02f && level[1] > level[0] * 1.05f, "accent", slot);
        expect(play(20).peak() < 0.001f, "a note hangs", slot);
    }

    // A slide glides, and ends on the new note. Without an overlap the note starts there.
    for (int p = 0; p < module.patchCount(slot); p++)
    {
        if (module.patchName(slot, p) == "Clean Unit")
        {
            module.selectPatch(slot, p);
        }
    }
    play(400);
    send(slot, Message::kControl, 27, 127); // 0.5 seconds
    send(slot, Message::kNoteOn, 48, 80);
    play(40);
    send(slot, Message::kNoteOn, 60, 80);
    send(slot, Message::kNoteOff, 48);
    const float gliding = pitch(); // over its first 0.1 seconds
    play(200);
    const float slid = pitch();
    send(slot, Message::kNoteOff, 60);
    play(100);
    printf("slid from 48 to 60: %.0f Hz, then %.0f Hz\n", gliding, slid);
    expect(std::fabs(slid - 261.6f) < 6, "slide", slot);
    expect(gliding > 140 && gliding < 250, "no glide in a slide", slot);
    expect(play(20).peak() < 0.001f, "a note hangs after a slide", slot);

    // A held note dies away. A slide goes on with that, and a new note is loud again.
    send(slot, Message::kNoteOn, 48, 80);
    const float held = (play(4), rms(40));
    play(700);
    send(slot, Message::kNoteOn, 60, 80);
    send(slot, Message::kNoteOff, 48);
    const float slidTo = (play(4), rms(40));
    send(slot, Message::kNoteOff, 60);
    send(slot, Message::kNoteOn, 60, 80);
    const float again = (play(4), rms(40));
    send(slot, Message::kNoteOff, 60);
    play(600);
    printf("held note: rms %.3f, slid two seconds later %.3f, new %.3f\n", held, slidTo, again);
    expect(slidTo < held * 0.4f && again > slidTo * 2, "a held note doesn't fall like a TB-303's", slot);

    // Slide, accent and octave by macro, as a pattern of the Tracker sends them: the last note ends,
    // the next one starts, and then come the macros.
    constexpr uint8_t kSlideMacro = 105;
    constexpr uint8_t kAccentMacro = 106;
    constexpr uint8_t kOctaveMacro = 107;
    send(slot, Message::kNoteOn, 48, 80);
    play(40);
    for (const int on : { 64, 0 })
    {
        const uint8_t from = on ? 48 : 60;
        const uint8_t to = on ? 60 : 48;
        send(slot, Message::kNoteOff, from);
        send(slot, Message::kNoteOn, to, 80);
        send(slot, Message::kControl, kSlideMacro, on);
        const float start = pitch();
        play(200);
        const float end = pitch();
        printf("macro slide %d: %.0f Hz, then %.0f Hz\n", on, start, end);
        expect(on ? start > 140 && start < 250 && std::fabs(end - 261.6f) < 6
                  : std::fabs(start - 130.8f) < 5 && std::fabs(end - 130.8f) < 5,
               "slide by macro",
               slot);
    }
    send(slot, Message::kNoteOff, 48);
    play(600);
    send(slot, Message::kControl, kSlideMacro, 64);
    send(slot, Message::kNoteOn, 60, 80);
    expect(std::fabs(pitch() - 261.6f) < 6, "a slide out of a rest", slot);
    send(slot, Message::kNoteOff, 60);
    send(slot, Message::kControl, kSlideMacro, 0);
    play(600);
    float loud[2];
    for (const int accent : { 0, 1 })
    {
        send(slot, Message::kNoteOn, 36, 80);
        send(slot, Message::kControl, kAccentMacro, accent * 127);
        loud[accent] = (play(4), rms(40));
        send(slot, Message::kNoteOff, 36);
        play(600);
    }
    printf("macro accent: rms %.3f, accented %.3f\n", loud[0], loud[1]);
    expect(loud[1] > loud[0] * 1.05f, "accent by macro", slot);
    send(slot, Message::kControl, kAccentMacro, 0);
    const struct
    {
        uint8_t value;
        float hz;
    } octaves[] = { { 0, 65.4f }, { 32, 130.8f }, { 64, 261.6f }, { 96, 523.3f }, { 127, 1046.5f }, { 64, 261.6f } };
    for (const auto& o : octaves)
    {
        send(slot, Message::kNoteOn, 60, 80);
        send(slot, Message::kControl, kOctaveMacro, o.value);
        play(4);
        const auto& patch = *module.patch(slot);
        const int last = static_cast<int>(patch.getMetadata().params.size()) - 1;
        const float hz = pitch();
        printf("macro octave %d: %.0f Hz, %d params\n", o.value, hz, last + 1);
        // The pitch detector can't go above 735 Hz, and finds an octave below.
        expect(std::fabs(hz / o.hz - 1) < 0.04f || (o.value == 127 && std::fabs(hz * 2 / o.hz - 1) < 0.04f),
               "octave by macro",
               slot);
        send(slot, Message::kNoteOff, 60);
        play(300);
    }

    // They only count for their own note, whether they come before or after it, by either number.
    for (const int step : { 0, 1, 2, 3 })
    {
        const auto steps = [&]
        {
            send(slot, Message::kControl, step < 2 ? kOctaveMacro : 90, 96);
            send(slot, Message::kControl, step < 2 ? kAccentMacro : 89, 127);
        };
        if (step % 2 == 0)
        {
            steps();
        }
        send(slot, Message::kNoteOn, 48, 80);
        if (step % 2 == 1)
        {
            steps();
        }
        play(20);
        const float with = pitch();
        send(slot, Message::kNoteOff, 48);
        play(8);
        send(slot, Message::kNoteOn, 48, 80);
        play(20);
        const float without = pitch();
        send(slot, Message::kNoteOff, 48);
        play(300);
        printf("octave for one step: %.0f Hz, then %.0f Hz\n", with, without);
        expect(std::fabs(with - 261.6f) < 8 && std::fabs(without - 130.8f) < 5, "octave for one step", slot);
    }
    // The slide goes with the step as well: the third note starts at its own pitch.
    send(slot, Message::kNoteOn, 48, 80);
    play(40);
    float third = 0;
    for (const int note : { 60, 48 })
    {
        send(slot, Message::kNoteOff, 108 - note);
        send(slot, Message::kNoteOn, note, 80);
        if (note == 60)
        {
            send(slot, Message::kControl, kSlideMacro, 64);
        }
        third = pitch();
        play(40);
    }
    send(slot, Message::kNoteOff, 48);
    play(600);
    printf("after a slide: %.0f Hz\n", third);
    expect(std::fabs(third - 130.8f) < 5, "slide for one step", slot);

    // The gate length, at the 120 BPM of no clock: a step is 125 ms, or 43 blocks.
    send(slot, Message::kControl, 91, 60); // 50 %
    for (const int slide : { 0, 1 })
    {
        send(slot, Message::kNoteOn, 48, 80);
        const float open = play(19).peak();
        play(10); // it takes 16 ms to end
        const float closed = play(11).peak();
        send(slot, Message::kNoteOff, 48);
        send(slot, Message::kNoteOn, 60, 80);
        send(slot, Message::kControl, kSlideMacro, slide * 64);
        const float again = play(2).peak();
        const float start = pitch();
        play(20);
        send(slot, Message::kNoteOff, 60);
        play(300);
        printf("gate of half a step: %.3f, then %.4f, then %.3f at %.0f Hz\n", open, closed, again, start);
        expect(open > 0.01f && closed < 0.0005f && again > 0.01f, "gate length", slot);
        expect(slide ? start > 135 && start < 255 : std::fabs(start - 261.6f) < 6, "a slide after a gap", slot);
    }
    // The slide macro also ties: the note goes on past the gate, for that note only.
    constexpr struct
    {
        uint8_t value;
        bool slide;
        bool tie;
    } kTies[] = { { 0, false, false }, { 31, false, false }, { 32, false, true }, { 63, false, true },
                  { 64, true, false }, { 95, true, false },  { 96, true, true },  { 127, true, true } };
    for (const auto& t : kTies)
    {
        send(slot, Message::kNoteOn, 48, 80);
        play(10);
        send(slot, Message::kNoteOff, 48);
        send(slot, Message::kNoteOn, 60, 80);
        send(slot, Message::kControl, kSlideMacro, t.value);
        const float start = pitch();
        play(20);
        const float held = play(60).peak();
        send(slot, Message::kNoteOff, 60);
        play(10);
        const float off = play(4).peak();
        send(slot, Message::kNoteOn, 60, 80);
        play(40);
        const float next = play(10).peak();
        send(slot, Message::kNoteOff, 60);
        play(300);
        printf("slide macro %d: %.0f Hz, held %.4f, off %.4f, next %.4f\n", t.value, start, held, off, next);
        expect(t.slide ? start > 135 && start < 255 : std::fabs(start - 261.6f) < 6, "slide by value", slot);
        expect(t.tie ? held > 0.005f : held < 0.0005f, "tie by value", slot);
        expect(off < 0.0005f && next < 0.0005f, "a tie goes on after its note", slot);
    }
    // A patch with Step Slide on slides into every note, and still ends them at the gate.
    {
        const auto& params = module.patch(slot)->getMetadata().params;
        int stepSlide = 0;
        while (params[stepSlide].displayName != "Step Slide")
        {
            stepSlide++;
        }
        const auto set = [&](float value)
        { const_cast<polysynth::Patch*>(&*module.patch(slot))->setParamValue(stepSlide, value, polysynth::Patch::ParamChangeSource::kPatchAssign); };
        set(1.0f);
        play(10);
        send(slot, Message::kNoteOn, 48, 80);
        play(10);
        send(slot, Message::kNoteOff, 48);
        send(slot, Message::kNoteOn, 60, 80);
        const float start = pitch();
        play(20);
        const float held = play(60).peak();
        send(slot, Message::kNoteOff, 60);
        set(0.0f);
        play(300);
        printf("Step Slide on in the patch: %.0f Hz, held %.4f\n", start, held);
        expect(start > 135 && start < 255 && held < 0.0005f, "Step Slide in the patch", slot);
    }
    send(slot, Message::kNoteOn, 48, 80);
    send(slot, Message::kNoteOff, 48); // shorter than the gate
    play(14);
    expect(play(8).peak() < 0.0005f, "a note shorter than the gate", slot);
    send(slot, Message::kControl, 91, 127);
    send(slot, Message::kNoteOn, 48, 80);
    play(60);
    expect(play(4).peak() > 0.005f, "a full gate", slot);
    send(slot, Message::kNoteOff, 48);
    play(600);

    // Instructions in a block, with one held note. "None" is what the module itself takes.
    const auto cost = [](int s)
    {
        if (s >= 0)
        {
            send(s, Message::kNoteOn, 40, 100);
        }
        play(20);
        const uint32_t from = cycles();
        play(100);
        const uint32_t used = (cycles() - from) / 100;
        if (s >= 0)
        {
            send(s, Message::kNoteOff, 40);
        }
        play(1500);
        return static_cast<int>(used);
    };
    const int none = cost(-1);
    const int saw = cost(slot) - none;
    send(slot, Message::kControl, 20, 127);
    send(slot, Message::kControl, 70, 127);
    const int most = cost(slot) - none;
    const int acd = cost(0) - none; // last: it fades out for a long time
    printf("instructions a block: ACD %d, CP303 %d, with square and diode %d\n", acd, saw, most);
}

// The piano: its patches, chords, the pedal, bends, and what it costs. All other engines are loaded.
// The two largest plugins and six others, whose voices keep them in memory. For EXTRA=DRMS.psyn.
void testMemory()
{
    const auto typeOf = [](const char* engine)
    {
        int type = 0;
        for (int id : synth->getInstrumentTypeIds())
        {
            type = synth->getInstrumentName(id) == engine ? id : type;
        }
        return type;
    };
    if (typeOf("DRMS") == 0)
    {
        printf("no DRMS, so memory isn't tested\n");
        return;
    }
    const char* engines[SynthModule::kSlots] = { "ACD", "CHIP", "DIRT", "FAT", "DRMS", "PHZ", "VAP", "WTFM" };
    std::string setup;
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        setup += "slot " + std::to_string(s + 1) + " engine " + engines[s] + " voices 8 level 60\n";
    }
    for (const int slot : { 2, 7 })
    {
        module.loadSetup({ setup, "" });
        play(60);
        std::atomic<bool> busy = false;
        const SynthModule::Loan loan = module.beginEdit(slot, &busy);
        for (const char* wanted : { "PERC", "CP303", "CPiano" })
        {
            busy = true;
            play(4);
            loan.instrument->setVoiceCount(0);
            std::shared_ptr<polysynth::Patch> patch;
            {
                SynthModuleHeap::Scope heap(SynthModuleHeap::Memory::kFast);
                patch = store->createPatch(typeOf(wanted));
            }
            module.adoptPatch(typeOf(wanted), patch, "Init");
            loan.instrument->assignPatch(patch);
            {
                SynthModuleHeap::Scope heap(SynthModuleHeap::Memory::kFastVoice);
                loan.instrument->setVoiceCount(1);
            }
            busy = false;
            play(4);
            const char* error = polysynth::takePluginError();
            printf("slot %d: %d parameters, %s\n",
                   slot + 1,
                   static_cast<int>(patch->getMetadata().params.size()),
                   error != nullptr ? error : wanted);
            expect(error == nullptr && !patch->getMetadata().params.empty(), "doesn't fit next to DRMS", slot);
        }
        module.endEdit(false);
    }
}

void testPiano()
{
    const int slot = 1;
    module.loadSetup({ "slot 1 engine ACD channel 7 voices 1 level 60 patch Kaini\n"
                       "slot 2 engine CPiano channel 8 voices 4 level 60 patch SuperPiano\n"
                       "slot 3 engine PERC channel 9 voices 1 level 60\n"
                       "slot 4 engine PHZ channel 10 voices 1 level 60\n"
                       "slot 5 engine WTFM channel 11 voices 1 level 60\n"
                       "slot 6 engine DIRT channel 12 voices 1 level 60\n"
                       "slot 7 engine VAP channel 13 voices 1 level 60\n"
                       "slot 8 engine FAT channel 14 voices 1 level 60\n",
                       "" });
    play(60);
    printf("%s", module.describeControls(slot).c_str());
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        expect(module.state(s) == State::kReady, "doesn't fit next to the others", s);
    }
    expect(strcmp(module.name(slot), "CPiano") == 0, "engine", slot);
    expect(module.voices(slot) == 4 && module.patchCount(slot) == 11, "voices and patches", slot);
    for (int p = 0; p < module.patchCount(slot); p++)
    {
        module.selectPatch(slot, p);
        play(200);
        float level[2];
        for (const int loud : { 0, 1 })
        {
            send(slot, Message::kNoteOn, 60, loud ? 120 : 60);
            level[loud] = play(60).peak();
            send(slot, Message::kNoteOff, 60);
            play(1200);
        }
        printf("%-16s soft %.3f, loud %.3f\n", module.patchName(slot).c_str(), level[0], level[1]);
        expect(level[0] > 0.002f && level[1] > level[0] * 1.2f, "dynamics", slot);
        expect(play(20).peak() < 0.001f, "a note hangs", slot);
    }
    const auto choose = [&](const char* name)
    {
        for (int p = 0; p < module.patchCount(slot); p++)
        {
            if (module.patchName(slot, p) == name)
            {
                module.selectPatch(slot, p);
            }
        }
        play(200);
    };
    choose("SuperPiano");
    for (const int note : { 48, 60 })
    {
        send(slot, Message::kNoteOn, note, 100);
        play(20);
        const float hz = pitch();
        printf("note %d: %.1f Hz\n", note, hz);
        expect(std::fabs(hz / (440 * std::exp2(static_cast<float>(note - 69) / 12)) - 1) < 0.02f, "pitch", slot);
        send(slot, Message::kNoteOff, note);
        play(300);
    }

    // The pedal, which comes after the note, as a macro from a pattern does.
    for (const int pedal : { 0, 127 })
    {
        send(slot, Message::kNoteOn, 48, 100);
        send(slot, Message::kControl, 107, pedal);
        play(40);
        send(slot, Message::kNoteOff, 48);
        play(150);
        const float ringing = play(20).peak();
        printf("pedal %d: %.4f after the note\n", pedal, ringing);
        expect(pedal ? ringing > 0.01f : ringing < 0.001f, "pedal", slot);
    }
    send(slot, Message::kControl, 107, 0);
    play(200);
    expect(play(20).peak() < 0.001f, "the pedal is up, but the note rings", slot);

    // More keys than voices, and let go in another order.
    choose("Concert");
    for (int i = 0; i < 24; i++)
    {
        send(slot, Message::kNoteOn, 36 + i * 5 % 48, 100);
        play(6);
    }
    for (int i = 23; i >= 0; i--)
    {
        send(slot, Message::kNoteOff, 36 + i * 5 % 48);
        play(1);
    }
    play(1500);
    expect(play(20).peak() < 0.001f, "a note hangs after a chord", slot);

    const auto cost = [](int keys, int note)
    {
        for (int i = 0; i < keys; i++)
        {
            send(slot, Message::kNoteOn, note + i, 100);
        }
        play(20);
        const uint32_t from = cycles();
        play(100);
        const uint32_t used = (cycles() - from) / 100;
        for (int i = 0; i < keys; i++)
        {
            send(slot, Message::kNoteOff, note + i);
        }
        play(1500);
        return static_cast<int>(used);
    };
    const int none = cost(0, 0);
    const int one = cost(1, 60) - none;
    const int four = cost(4, 60) - none;
    const int high = cost(4, 100) - none;
    printf("instructions a block: one note %d, four %d, four high ones %d\n", one, four, high);
}

// The CX7: patches, pitch, macros after the note, stolen voices, and what it costs.
void testDx7()
{
    const int slot = 1;
    module.loadSetup({ "slot 1 engine ACD channel 7 voices 1 level 60 patch Kaini\n"
                       "slot 2 engine CX7 channel 8 voices 8 level 60 patch Organ\n",
                       "" });
    play(60);
    printf("%s", module.describeControls(slot).c_str());
    expect(strcmp(module.name(slot), "CX7") == 0 && module.state(slot) == State::kReady, "engine", slot);
    expect(module.voices(slot) == 8 && module.patchCount(slot) == 14, "voices and patches", slot);
    for (int p = 0; p < module.patchCount(slot); p++)
    {
        module.selectPatch(slot, p);
        play(200);
        float level[2];
        for (const int loud : { 0, 1 })
        {
            send(slot, Message::kNoteOn, 60, loud ? 120 : 50);
            level[loud] = play(60).peak();
            send(slot, Message::kNoteOff, 60);
            play(1500);
        }
        printf("%-16s soft %.3f, loud %.3f\n", module.patchName(slot).c_str(), level[0], level[1]);
        expect(level[0] > 0.01f && level[1] > level[0] * 0.95f, "dynamics", slot);
        expect(play(20).peak() < 0.001f, "a note hangs", slot);
    }
    const auto choose = [&](const char* name)
    {
        for (int p = 0; p < module.patchCount(slot); p++)
        {
            if (module.patchName(slot, p) == name)
            {
                module.selectPatch(slot, p);
            }
        }
        play(200);
    };
    choose("Lead");
    for (const int note : { 48, 60, 72 })
    {
        send(slot, Message::kNoteOn, note, 100);
        play(20);
        const float hz = pitch();
        printf("note %d: %.1f Hz\n", note, hz);
        expect(std::fabs(hz / (440 * std::exp2(static_cast<float>(note - 69) / 12)) - 1) < 0.02f, "pitch", slot);
        send(slot, Message::kNoteOff, note);
        play(300);
    }

    // The first macro is FM. It comes after the note, as from a pattern.
    float bright[2];
    for (const int fm : { 0, 127 })
    {
        send(slot, Message::kNoteOn, 48, 100);
        send(slot, Message::kControl, 102, fm);
        play(30);
        play(1);
        float sum = 0;
        float steps = 0;
        for (size_t i = 1; i < out[0].size(); i++)
        {
            sum += std::fabs(out[0][i]);
            steps += std::fabs(out[0][i] - out[0][i - 1]);
        }
        bright[fm > 0] = steps / sum;
        send(slot, Message::kNoteOff, 48);
        play(300);
    }
    printf("FM macro: %.3f to %.3f\n", bright[0], bright[1]);
    expect(bright[1] > bright[0] * 2, "the FM macro", slot);
    send(slot, Message::kControl, 102, 64);

    choose("Strings");
    for (int i = 0; i < 24; i++)
    {
        send(slot, Message::kNoteOn, 36 + i * 5 % 48, 100);
        play(6);
    }
    for (int i = 23; i >= 0; i--)
    {
        send(slot, Message::kNoteOff, 36 + i * 5 % 48);
        play(1);
    }
    play(1500);
    expect(play(20).peak() < 0.001f, "a note hangs after a chord", slot);

    const auto cost = [](int keys)
    {
        for (int i = 0; i < keys; i++)
        {
            send(slot, Message::kNoteOn, 60 + i, 100);
        }
        play(20);
        const uint32_t from = cycles();
        play(100);
        const uint32_t used = (cycles() - from) / 100;
        for (int i = 0; i < keys; i++)
        {
            send(slot, Message::kNoteOff, 60 + i);
        }
        play(1000);
        return static_cast<int>(used);
    };
    const int none = cost(0);
    for (const char* name : { "Lead", "Brass", "Organ", "Strings", "Glass Pad", "Free Growl" })
    {
        choose(name);
        const int one = cost(1) - none;
        printf("instructions a block, %s: one note %d, eight %d\n", name, one, cost(8) - none);
    }
}

// What the screen shows.
void testView(int s, int picture)
{
    using View = SynthModuleView;
    static View view;
    static std::array<int8_t, SynthModule::kScopePoints> points;
    view.read(module, s);
    const uint32_t signature = view.signature;
    view.read(module, s);
    expect(signature != 0 && signature == view.signature, "signature", s);
    printf("%s: cutoff %s (%.2f) resonance %s (%.2f) type %s %d %s\n",
           module.name(s),
           view.filter.cutoff.text,
           view.filter.cutoff.position,
           view.filter.resonance.text,
           view.filter.amount,
           view.filter.name,
           static_cast<int>(view.filter.type),
           view.filter.steep ? "steep" : "");
    for (const auto& e : view.envelopes)
    {
        if (e.shown)
        {
            printf("  %s %.3f %.3f %.2f %.3f\n", e.name, e.attack, e.decay, e.sustain, e.release);
        }
    }
    for (const auto& l : view.lfos)
    {
        if (l.shown)
        {
            printf("  %s wave %d %.2f Hz \"%s\" depth %.2f\n",
                   l.name,
                   static_cast<int>(l.wave),
                   l.hz,
                   l.rate,
                   l.depth);
        }
    }
    for (int d = 0; d < view.drumCount; d++)
    {
        const auto& drum = view.drums[d];
        printf("  %s level %.2f delay %.2f reverb %.2f\n", drum.name, drum.level, drum.delay, drum.reverb);
    }
    static ScreenDump dump;
    dump = {};
    snprintf(dump.engine, sizeof(dump.engine), "%s", module.name(s));
    snprintf(dump.patch, sizeof(dump.patch), "%s", module.patchName(s).c_str());
    if (view.kit)
    {
        // The picture has the cursor on the second drum, with something to see.
        const auto choose = [&]
        {
            view.choose(View::kPadSpots + View::kPadParams + View::kTune);
            view.read(module, s);
        };
        choose();
        module.setParam(s, view.paramAt(View::kPadSpots + View::kPadParams + View::kTune), 0.2f);
        module.setParam(s, view.paramAt(View::kKitDrumSpots + View::kPitchEnv), 0.6f);
        module.setParam(s, view.paramAt(View::kPadSpots + 3 * View::kPadParams + View::kDrumDecay), 0.9f);
        module.setParam(s, view.paramAt(View::kPadSpots + 6 * View::kPadParams + View::kTune), 0.8f);
        module.setParam(s, view.paramAt(View::kMasterSpots + 1), 0.4f);
        choose();
    }
    dump.view = view;
    dump.level = module.level(s);
    const bool drums = view.drumCount > 0;
    expect(drums ? view.drumCount == 6
                 : view.filter.cutoff.param >= 0 &&
                     (view.envelopes[0].shown || view.own != View::Own::kNone || view.kit),
           "nothing to show",
           s);
    if (!drums)
    {
        module.setParam(s, view.filter.cutoff.param, 1.0f);
        view.read(module, s);
        expect(view.filter.cutoff.position > 0.99f && signature != view.signature, "cutoff", s);
        expect(module.edited(s), "edited mark", s);
    }
    // Every parameter that the cursor can go to, one step up and down.
    for (int spot = 0; spot < View::kSpots; spot++)
    {
        const int param = view.paramAt(spot);
        if (param < 0)
        {
            continue;
        }
        const auto& patch = *module.patch(s);
        const auto& info = patch.getMetadata().params[param];
        auto value = [&] { return static_cast<float>(patch.getParamValue(param).value_or(-1000)); };
        const float was = patch.getParamValueEditMapped(param).value_or(0);
        module.setParam(s, param, 0);
        const float low = value();
        module.changeParam(s, param, 1);
        const float higher = value();
        expect(higher > low && (!info.isEnum || std::fabs(higher - low - 1) < 0.01f), "one step up", s);
        module.changeParam(s, param, -1);
        expect(std::fabs(value() - low) < 0.01f, "one step down", s);
        module.changeParam(s, param, -1);
        expect(std::fabs(value() - low) < 0.01f, "below the lowest", s);
        module.setParam(s, param, was);
    }
    module.watch(s);
    send(s, Message::kNoteOn, 60, 110);
    expect((play(2), module.noteHeld(s) && module.lastNote(s) == 60), "note", s);
    float peak = 0;
    bool got = false;
    for (int b = 0; b < 200 && !got; b++)
    {
        play(1);
        got = module.takeScope(points, peak);
    }
    send(s, Message::kNoteOff, 60);
    play(4);
    expect(got && peak > 0.001f && !module.noteHeld(s), "waveform", s);
    dump.wave = points;
    dump.peak = peak;
    dump.meter = module.takePeak(s);
    const std::string file = "screen" + std::to_string(picture) + ".bin";
    if (FILE* f = fopen(file.c_str(), "wb"))
    {
        fwrite(&dump, sizeof(dump), 1, f);
        fclose(f);
    }
    printf("  peak %.3f meter %.3f wave", peak, dump.meter);
    for (int i = 0; i < SynthModule::kScopePoints; i++)
    {
        printf(" %d", points[i]);
    }
    printf("\n");
    module.watch(-1);
}

// Every drum of a kit: its note plays it, and it comes to the top with its own parameters.
void testKit()
{
    using View = SynthModuleView;
    static View view;
    view = {};
    view.read(module, 0);
    expect(view.kit, "is a kit", 0);
    module.setParam(0, view.filter.cutoff.param, 0.5f); // off, after testView()
    for (int d = 0; d < View::kKitDrums; d++)
    {
        const int spot = View::kPadSpots + d * View::kPadParams;
        view.choose(spot);
        view.read(module, 0);
        printf("  drum %d %s:", d + 1, view.pads[d].sound);
        for (const auto& wave : view.waves)
        {
            printf(" %s %s,", wave.name, wave.value.text);
        }
        printf(" Filter %s\n", view.filter.cutoff.text);
        expect(view.kitDrum == d && view.paramAt(View::kCutoffSpot) >= 0, "drum at the top", d);
        expect(d == View::kPitchedDrum || View::drumOf(View::noteOf(d)) == d, "note of the drum", d);
        const auto& patch = *module.patch(0);
        for (int other = 0; other < View::kKitDrums; other++)
        {
            const int level = view.paramAt(View::kPadSpots + other * View::kPadParams + View::kDrumLevel);
            module.setParam(0, level, other == d ? 1.0f : 0.0f);
        }
        play(400);
        send(0, Message::kNoteOn, View::noteOf(d), 110);
        const float peak = play(40).peak();
        send(0, Message::kNoteOff, View::noteOf(d));
        expect(peak > 0.003f, "its note plays it", d);
        // Another sound gives the character other names.
        const std::string name = view.waves[0].name;
        const int sound = view.paramAt(spot);
        const auto was = patch.getParamValueEditMapped(sound).value_or(0);
        module.setParam(0, sound, 90.0f / 175.0f);
        view.read(module, 0);
        expect(name != view.waves[0].name && std::string("Yah") == view.pads[d].sound, "another sound", d);
        module.setParam(0, sound, was);
        view.read(module, 0);
        expect(name == view.waves[0].name, "the first sound again", d);
    }
}

void testViews()
{
    for (int s = 0; s < SynthModule::kSlots; s++)
    {
        testView(s, s + 1);
    }
    // DRMS isn't in the repository: EXTRA=DRMS.psyn puts it on the card.
    if (FILE* f = fopen("sd/Synths/DRMS.psyn", "rb"))
    {
        fclose(f);
        module.loadSetup({ "slot 1 engine DRMS channel 8 voices 1 level 60 patch Init\n", "" });
        play(40);
        testView(0, 11);
        testKit();
    }
    // The ninth picture. It has panels of its own.
    module.loadSetup({ "slot 1 engine CP303 channel 8 voices 1 level 60 patch Cyop 303\n", "" });
    play(40);
    testView(0, 9);
    module.loadSetup({ "slot 1 engine CPiano channel 9 voices 4 level 60 patch SuperPiano\n", "" });
    play(40);
    testView(0, 10);
    // An operator goes wherever its algorithm sends it, or anywhere at all.
    module.loadSetup({ "slot 1 engine CX7 channel 7 voices 4 level 60 patch Tine Piano\n", "" });
    play(40);
    testView(0, 12);
    module.loadSetup({ "slot 1 engine CX7 channel 7 voices 4 level 60 patch Free Growl\n", "" });
    play(40);
    testView(0, 13);
    module.loadSetup({ "slot 1 engine ACD channel 7 voices 1 level 60 patch Kaini\n", "" });
    play(40);
}

float paramValue(int slot, int param)
{
    const auto* patch = module.patch(slot);
    return patch != nullptr ? patch->getParamValue(param).value_or(-1.0f) : -1.0f;
}

// Whole setups, one after the other while notes play, with the changes to the patches.
void testSetups()
{
    constexpr int kParam = 5;
    module.setLevel(3, 77);
    module.setPan(6, -12);
    module.setChannel(0, 3);
    module.setVoices(2, 2);
    module.selectPatch(4, 7);
    module.setReverb(1, 40);
    play(4);
    const float original = paramValue(2, kParam);
    module.setParam(2, kParam, 0.31f);
    module.setParam(5, kParam, 0.77f);
    const std::array<float, 2> values = { paramValue(2, kParam), paramValue(5, kParam) };
    expect(values[0] != original, "the change changes nothing");
    expect(module.saveEdits("/A"), "saving the patches");
    const SynthModule::Setup a = { module.formatSettings(), "/A" };
    printf("%s", a.settings.c_str());

    // Other engines, one of them often, one that doesn't exist, and patches that aren't there.
    const SynthModule::Setup b = {
        "slot 1 engine WTFM channel 1 voices 3 level 50 patch Scanner Darkly\n"
        "slot 2 engine ACD channel 2 voices 1 level 50 patch Kaini\n"
        "slot 3 engine ACD channel 3 voices 1 level 50 edited 1 patch Kaini\n"
        "slot 4 engine OXIDE channel 4 voices 2 level 50 edited 1 patch Init\n"
        "slot 5 engine NONE channel 5 voices 2 level 50 edited 1 patch Lost\n"
        "slot 6 engine VAP channel 6 voices 2 level 50 edited 1 patch Bladerunner\n",
        "/A"
    };
    size_t fast = 0;
    size_t external = 0;
    unsigned heap = 0;
    for (int round = 0; round < 8; round++)
    {
        for (int s = 0; s < SynthModule::kSlots; s++)
        {
            send(s, Message::kNoteOn, 48, 100);
        }
        module.setMuted(1, true);
        module.setSoloed(2, true);
        play(30);
        module.loadSetup(b);
        expect(module.audible(1) && module.audible(3), "still muted");
        play(3);
        send(3, Message::kProgram, 2); // waits, or is lost: the slot is loading
        play(20);
        expect(module.state(4) == State::kMissing && module.state(3) == State::kReady, "loading");
        expect(module.patchName(2) == "Kaini" && !module.edited(2) && !module.edited(5),
               "a patch file of another engine");
        expect(strcmp(module.name(7), "WTFM") == 0 && module.level(7) == 60, "slots left out");
        for (int s : { 0, 1, 2, 5, 7 })
        {
            module.takePeak(s);
            send(s, Message::kNoteOn, 48, 100);
            play(60);
            expect(module.takePeak(s) > 0.005f, "silent after loading", s);
        }
        module.loadSetup(a);
        play(3); // what was rendered ahead
        if (round % 2 == 0)
        {
            module.loadSetup(a); // it is still loading
        }
        const float left = play(20).peak();
        expect(left < 0.01f, "a note from before is sounding");
        expect(module.edited(2) && module.edited(5) && !module.edited(0), "edited marks");
        expect(std::fabs(paramValue(2, kParam) - values[0]) < 1e-3f &&
                 std::fabs(paramValue(5, kParam) - values[1]) < 1e-3f,
               "the changes to the patches are lost");
        expect(module.saveEdits("/A") && module.formatSettings() == a.settings,
               "a setup doesn't survive loading");
        for (int s = 0; s < SynthModule::kSlots; s++)
        {
            module.takePeak(s);
            send(s, Message::kNoteOn, 48, 100);
            play(60);
            expect(module.takePeak(s) > 0.005f, "silent after loading the first again", s);
        }
        module.allNotesOff();
        play(10);
        const size_t nowFast = SynthModuleHeap::usedFast();
        const size_t nowExternal = SynthModuleHeap::usedExternal();
        printf("round %d: heap %u, internal %u, external %u\n",
               round,
               heapInUse(),
               static_cast<unsigned>(nowFast),
               static_cast<unsigned>(nowExternal));
        if (round == 0)
        {
            fast = nowFast;
            external = nowExternal;
            heap = heapInUse();
        }
        // The places in the pieces that got free differ by some bytes each time.
        expect(nowFast + 512 >= fast && nowExternal <= external + 512 && heapInUse() <= heap + 256,
               "memory gets lost");
    }

    // Loading another patch ends it, also for the setup.
    module.selectPatch(2, 1);
    play(3);
    module.saveEdits("/A");
    module.loadSetup({ module.formatSettings(), "/A" });
    play(20);
    expect(module.patchIndex(2) == 1 && !module.edited(2) && module.edited(5), "a patch after an edit");
}

void testSettings()
{
    module.setChannel(0, 3);
    module.setVoices(2, 0);
    module.setLevel(3, 77);
    module.setPan(3, -12);
    module.setReverb(1, 40);
    module.setDelay(1, 7);
    module.selectPatch(4, 7);
    play(4);
    const std::string text = module.formatSettings();
    printf("%s", text.c_str());

    static SynthModule second;
    second.start(
      host(), synth, store, setupStore, { text + "junk line\nacd volume x\n\r\n", "" });
    for (int i = 0; i < SynthModule::kSlots; i++)
    {
        second.update();
    }
    expect(second.formatSettings() == text, "settings don't survive saving");

    // The first version's file, and an engine twice.
    static SynthModule third;
    third.start(host(),
                synth,
                store,
                setupStore,
                { "wtfm channel 5 voices 2 level 33 patch Init\nslot 1 engine dirt patch 80bass\n",
                  "" });
    for (int i = 0; i < SynthModule::kSlots; i++)
    {
        third.update();
    }
    printf("%s", third.formatSettings().c_str());
    expect(third.channel(7) == 5 && third.level(7) == 33 && third.voices(7) == 2, "old settings");
    expect(strcmp(third.name(0), "DIRT") == 0 && third.patchName(0) == "80bass" &&
             third.patchName(2) == "80bass",
           "an engine twice");
}
}

int main()
{
    setvbuf(stdout, nullptr, _IOLBF, 256);
    sysTick[1] = 0xFFFFFF;
    sysTick[2] = 0;
    sysTick[0] = 5;

    using polysynth::Synth;
    synth = Synth::createSynth(
      [](size_t size) -> void*
      {
          size = (size + 31) & ~size_t(31);
          if (poolUsed + size > sizeof(pool))
          {
              return nullptr;
          }
          void* at = pool + poolUsed;
          poolUsed += size;
          return at;
      });
    synth->addFileSystem(Synth::FileSystemId::kSynths, std::make_unique<HostFiles>("sd/Synths"));
    synth->addFileSystem(Synth::FileSystemId::kPatches,
                         std::make_unique<HostFiles>("sd/Synths/Patches/"));
    synth->addFileSystem(Synth::FileSystemId::kWorkspace, std::make_unique<HostFiles>("sd"));
    synth->addFileSystem(Synth::FileSystemId::kSamples,
                         std::make_unique<HostFiles>("sd/Synths/Samples/"));
    std::shared_ptr<polysynth::SampleStore> samples =
      synth->createSampleStore(Synth::FileSystemId::kSamples);
    synth->initSamplePool(3 * 1024 * 1024, samples);
    store = synth->createPatchStore(Synth::FileSystemId::kPatches, true);
    setupStore = synth->createPatchStore(Synth::FileSystemId::kWorkspace, false);

    static uint8_t fastMemory[2][64 * 1024];
    SynthModuleHeap::initExternal(moduleHeap, sizeof(moduleHeap));
    SynthModuleHeap::addFast(fastMemory[0], 64 * 1024);
    SynthModuleHeap::addFast(fastMemory[1], 32 * 1024);

    const unsigned before = heapInUse();
    module.start(host(), synth, store, setupStore, {});
    play(20);
    printf("module: %u bytes of the heap, %u internal, %u external\n",
           heapInUse() - before,
           static_cast<unsigned>(SynthModuleHeap::usedFast()),
           static_cast<unsigned>(SynthModuleHeap::usedExternal()));
    if (strchr(TESTS, 'C') != nullptr)
    {
        for (int s = 0; s < SynthModule::kSlots; s++)
        {
            printf("%s", module.describeControls(s).c_str());
        }
    }
    if (strchr(TESTS, '5') != nullptr)
    {
        testSends();
        testEditor();
    }
    if (strchr(TESTS, '7') != nullptr)
    {
        testLoudness();
    }
    if (strchr(TESTS, '8') != nullptr)
    {
        testMute();
    }
    if (strchr(TESTS, '6') != nullptr)
    {
        testViews();
    }
    if (strchr(TESTS, '1') != nullptr)
    {
        testEngines();
    }
    if (strchr(TESTS, '2') != nullptr)
    {
        testControls();
        testBend();
    }
    if (strchr(TESTS, '9') != nullptr)
    {
        testSetups();
    }
    if (strchr(TESTS, 'A') != nullptr)
    {
        testTb303();
    }
    if (strchr(TESTS, 'B') != nullptr)
    {
        testMemory(); // first, while the piano isn't in memory
        testPiano();
    }
    if (strchr(TESTS, 'D') != nullptr)
    {
        testDx7();
    }
    if (strchr(TESTS, '3') != nullptr)
    {
        testStress();
    }
    if (strchr(TESTS, '4') != nullptr)
    {
        testSettings();
    }
    printf("%d failed\n", failed);
    return failed > 0 ? 1 : 0;
}
