// Runs core/synth/SynthLoadTest with the real PolySynth host and the real .psyn plugins on
// QEMU's Cortex-M7 board. Checks the test's logic, not its timing: "cycles" are instructions
// (qemu -icount shift=0), so the microseconds are only right if the Mini ran one per clock.
#include "SynthLoadTest.h"
#include "SynthLoadTestHeap.h"

#include "PolySynth/FileSystem.h"
#include "PolySynth/SampleStore.h"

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

// As platforms/imx/source/cpp_config.cpp does in a test image.
void* operator new(size_t size)
{
    void* ptr = SynthLoadTestHeap::alloc(size);
    return ptr != nullptr ? ptr : malloc(size);
}
void* operator new[](size_t size) { return operator new(size); }
void operator delete(void* ptr) noexcept
{
    if (!SynthLoadTestHeap::free(ptr))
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
__attribute__((section(".psram"), aligned(32))) uint8_t testHeap[4 * 1024 * 1024];
size_t poolUsed = 0;

std::shared_ptr<polysynth::Synth> synth;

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
    synth->initSamplePool(4 * 1024 * 1024, samples);
    std::shared_ptr<polysynth::PatchStore> store =
      synth->createPatchStore(Synth::FileSystemId::kPatches, true);

    static uint8_t fastMemory[2][64 * 1024];
    SynthLoadTestHeap::initExternal(testHeap, sizeof(testHeap));
    SynthLoadTestHeap::addFast(fastMemory[0], 64 * 1024);
    SynthLoadTestHeap::addFast(fastMemory[1], 32 * 1024);
    static SynthLoadTest test;
    SynthLoadTest::Host host = {
        .cycles = cycles,
        .cyclesPerUs = CLOCK_MHZ,
        .freeHeap = []
        {
            const struct mallinfo info = mallinfo();
            return static_cast<uint32_t>(HEAP_BYTES - info.uordblks);
        },
        .lockAudio = [] {},
        .unlockAudio = [] {},
        .audioUs = [](int& average, int& worst) { average = worst = 0; },
        .resetAudioUs = [] {},
        .report = [](const char* text) { fputs(text, stdout); },
        .flushReport = [] { fflush(stdout); },
        .screen = [](const char*, const char*, const char*) {},
        .attach =
          [](std::span<std::shared_ptr<polysynth::Instrument>> instruments)
        {
            synth->setup(instruments, {}, nullptr, [] { return tiny_optional<float>(120.0f); });
            return 0;
        },
    };
    test.start(host, synth, store);

    static std::array<std::array<float, polysynth::kAudioBufferSize>, 2> out;
    while (test.update())
    {
        test.render({ polysynth::AudioBufferRef(out[0]), polysynth::AudioBufferRef(out[1]) });
    }
    return 0;
}
