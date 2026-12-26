// Runs core/synth/SynthModule with the real PolySynth host and the real .psyn plugins on
// QEMU's Cortex-M7 board, and plays it over MIDI. Checks what it does, not how fast: "cycles" are
// instructions (qemu -icount shift=0). Ends with "0 failed" when all is well.
#include "SynthModule.h"
#include "SynthModuleHeap.h"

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
        asm volatile("ldr r0, =__stack\n mov sp, r0\n b start_c\n");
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
    std::optional<FileHandle> open(const std::string& path, OpenOptions) override
    {
        FILE* f = fopen((root + path).c_str(), "rb");
        return f != nullptr ? std::optional<FileHandle>(f) : std::nullopt;
    }
    void close(FileHandle file) override { fclose(static_cast<FILE*>(file)); }
    bool write(FileHandle, std::span<const uint8_t>) override { return false; }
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

__attribute__((section(".psram"), aligned(32))) uint8_t pool[6 * 1024 * 1024];
__attribute__((section(".psram"), aligned(32))) uint8_t moduleHeap[1024 * 1024];
size_t poolUsed = 0;

std::shared_ptr<polysynth::Synth> synth;
std::shared_ptr<polysynth::PatchStore> store;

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
std::array<std::array<float, polysynth::kAudioBufferSize>, 2> out;
int failed = 0;
using Message = SynthModule::Message;
using State = SynthModule::SlotState;

void expect(bool ok, const char* what, int slot = -1)
{
    if (!ok)
    {
        failed++;
        printf("FAILED: %s %s\n", slot >= 0 ? SynthModule::name(slot) : "", what);
    }
}

struct Level
{
    float left = 0;
    float right = 0;
    [[nodiscard]] float peak() const { return std::max(left, right); }
};

// Runs both the main loop and the audio interrupt.
Level play(int blocks)
{
    Level level;
    for (int b = 0; b < blocks; b++)
    {
        module.update();
        module.render({ polysynth::AudioBufferRef(out[0]), polysynth::AudioBufferRef(out[1]) });
        for (int i = 0; i < polysynth::kAudioBufferSize; i++)
        {
            expect(out[0][i] > -1.0f && out[0][i] < 1.0f && out[1][i] > -1.0f && out[1][i] < 1.0f,
                   "sample out of range");
            level.left = std::max(level.left, std::fabs(out[0][i]));
            level.right = std::max(level.right, std::fabs(out[1][i]));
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
               SynthModule::name(s),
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
        printf("%-4s note 60: %.0f Hz, bent down %.0f Hz\n", SynthModule::name(s), hz[0], hz[1]);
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

void testSettings()
{
    module.setChannel(0, 3);
    module.setVoices(2, 0);
    module.setLevel(3, 77);
    module.selectPatch(4, 7);
    play(4);
    const std::string text = module.formatSettings();
    printf("%s", text.c_str());

    static SynthModule second;
    second.start(host(), synth, store, text + "junk line\nacd volume x\n\r\n");
    for (int i = 0; i < SynthModule::kSlots; i++)
    {
        second.update();
    }
    expect(second.formatSettings() == text, "settings don't survive saving");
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
    synth->addFileSystem(Synth::FileSystemId::kSamples,
                         std::make_unique<HostFiles>("sd/Synths/Samples/"));
    std::shared_ptr<polysynth::SampleStore> samples =
      synth->createSampleStore(Synth::FileSystemId::kSamples);
    synth->initSamplePool(3 * 1024 * 1024, samples);
    store = synth->createPatchStore(Synth::FileSystemId::kPatches, true);

    static uint8_t fastMemory[2][64 * 1024];
    SynthModuleHeap::initExternal(moduleHeap, sizeof(moduleHeap));
    SynthModuleHeap::addFast(fastMemory[0], 64 * 1024);
    SynthModuleHeap::addFast(fastMemory[1], 32 * 1024);

    const unsigned before = heapInUse();
    module.start(host(), synth, store, "");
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
    if (strchr(TESTS, '1') != nullptr)
    {
        testEngines();
    }
    if (strchr(TESTS, '2') != nullptr)
    {
        testControls();
        testBend();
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
