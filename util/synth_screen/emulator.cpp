// Runs the synth screen's code (core/synth/SynthPatchView, SynthScope) on QEMU's Cortex-M7 board,
// with the real PolySynth host, the real .psyn plugins and every factory patch. Checks what it
// finds, changes and plays, and writes what the screen would show to screens.bin, for pictures.cpp.
// See run.sh.
#include "SynthPatchView.h"
#include "SynthScope.h"
#include "dump.h"

#include "PolySynth/FileSystem.h"
#include "PolySynth/Instrument.h"
#include "PolySynth/MidiSource.h"
#include "PolySynth/PatchStore.h"
#include "PolySynth/SampleStore.h"
#include "PolySynth/Synth.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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

__attribute__((section(".psram"), aligned(32))) uint8_t pool[6 * 1024 * 1024];
size_t poolUsed = 0;

class Keys : public polysynth::MidiSource
{
  public:
    Keys()
      : MidiSource(Type::kInternalKeyboard)
    {
    }
    void subscribeMidiEvents(int, std::weak_ptr<MidiEventCallback> callback) override
    {
        callbacks.push_back(std::move(callback));
    }
    void play(uint8_t note, bool on)
    {
        polysynth::MidiEvent event = { .type = on ? polysynth::MidiEvent::Type::kNoteOn
                                                  : polysynth::MidiEvent::Type::kNoteOff,
                                       .channel = 0,
                                       .data = {} };
        event.data.note.note = note;
        event.data.note.velocity = 100;
        for (auto& callback : callbacks)
        {
            if (auto call = callback.lock())
            {
                (*call)(event, 0);
            }
        }
        if (on)
        {
            synthScope.noteOn(0, note);
        }
    }

  private:
    std::vector<std::weak_ptr<MidiEventCallback>> callbacks;
};

int failed = 0;

void expect(bool ok, const char* what, const char* engine, std::string_view patch)
{
    if (!ok)
    {
        failed++;
        printf("FAILED: %s \"%.*s\": %s\n", engine, static_cast<int>(patch.size()), patch.data(), what);
    }
}

std::shared_ptr<polysynth::Synth> synth;

void render(int blocks)
{
    static std::array<std::array<float, polysynth::kAudioBufferSize>, 4> out;
    std::array<polysynth::AudioBufferRef, 2> sends = { out[2], out[3] };
    for (int b = 0; b < blocks; b++)
    {
        synth->renderAudioBuffer(
          { out[0], out[1] }, std::span<polysynth::AudioBufferRef>(sends), 0);
        synthScope.add(0, out[0].data(), polysynth::kAudioBufferSize);
    }
}

// Every value that the cursor can go to: one step up and down.
void checkValues(polysynth::Patch& patch, const SynthPatchView& view, const char* engine, std::string_view name)
{
    for (int spot = 0; spot < SynthPatchView::kSpots; spot++)
    {
        const int param = view.paramAt(spot);
        if (param < 0)
        {
            continue;
        }
        const auto& info = patch.getMetadata().params[param];
        expect(view.paramAt(view.spotOf(param)) == param, "spotOf", engine, name);
        auto value = [&] { return static_cast<float>(patch.getParamValue(param).value_or(-1000)); };
        const float was = value();
        patch.setParamValueEditMapped(param, 0, polysynth::Patch::ParamChangeSource::kKnob);
        const float low = value();
        SynthPatchView::change(patch, param, 1);
        const float higher = value();
        expect(higher > low && (!info.isEnum || std::fabs(higher - low - 1) < 0.01f), "a step up", engine, name);
        SynthPatchView::change(patch, param, -1);
        expect(std::fabs(value() - low) < 0.01f, "a step down", engine, name);
        SynthPatchView::change(patch, param, -1);
        expect(std::fabs(value() - low) < 0.01f, "below the lowest", engine, name);
        patch.setParamValue(param, was, polysynth::Patch::ParamChangeSource::kKnob);
        expect(std::fabs(value() - was) < 0.01f, "back to what it was", engine, name);
    }
}
}

int main()
{
    setvbuf(stdout, nullptr, _IOLBF, 256);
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
    auto store = synth->createPatchStore(Synth::FileSystemId::kPatches, true);

    FILE* file = fopen("screens.bin", "wb");
    static Keys keys;
    std::shared_ptr<polysynth::Instrument> instrument;
    static Dump dump;
    int engines = 0;
    int patches = 0;
    int parameters = 0;
    int reached = 0;
    for (int id : synth->getInstrumentTypeIds())
    {
        std::shared_ptr<polysynth::Patch> patch = id > 0 ? store->createPatch(id) : nullptr;
        if (patch == nullptr)
        {
            continue;
        }
        if (instrument == nullptr)
        {
            instrument = synth->createInstrument(0);
            instrument->assignPatch(patch);
            instrument->connect(keys);
            instrument->setVoiceCount(1);
            instrument->setMidiChannel(0);
            std::array instruments = { instrument };
            synth->setup(instruments, {}, nullptr, [] { return tiny_optional<float>(120.0f); });
        }
        else
        {
            instrument->assignPatch(patch);
        }
        dump = {};
        snprintf(dump.engine, sizeof(dump.engine), "%s", synth->getInstrumentName(id).c_str());
        dump.view.find(*patch);
        engines++;
        const bool isDrums = patch->getMetadata().rendersAuxSends;

        std::vector<std::string> names = { "" }; // the init patch
        for (auto name : store->listPatchesByType(id))
        {
            names.emplace_back(name);
        }
        for (const auto& name : names)
        {
            if (!name.empty())
            {
                expect(store->loadPatch(name, *patch, false), "didn't load", dump.engine, name);
            }
            snprintf(dump.patch, sizeof(dump.patch), "%s", name.empty() ? "Init" : name.c_str());
            dump.view.read(*patch);
            const uint32_t signature = dump.view.signature;
            dump.view.read(*patch);
            expect(signature != 0 && signature == dump.view.signature, "signature", dump.engine, name);
            if (patches < 1000 && names.size() > 1 && name == names[1])
            {
                checkValues(*patch, dump.view, dump.engine, name);
            }
            // As much sound as there is: some patches are slow, or silent on their own.
            synthScope.watch(0, isDrums);
            keys.play(60, true);
            dump.hasWave = false;
            for (int b = 0; b < 60 && !dump.hasWave; b++)
            {
                render(b < 4 ? 4 : 1);
                dump.hasWave = synthScope.take(dump.wave);
            }
            keys.play(60, false);
            render(4);
            instrument->reset();
            expect(dump.hasWave, "no waveform", dump.engine, name);
            synthScope.watch(-1, false);
            render(2);
            std::array<int8_t, SynthScope::kPoints> none;
            expect(!synthScope.take(none), "a waveform that nobody asked for", dump.engine, name);
            fwrite(&dump, sizeof(dump), 1, file);
            patches++;
        }
        int here = 0;
        const int count = static_cast<int>(patch->getMetadata().params.size());
        for (int p = 0; p < count; p++)
        {
            here += dump.view.spotOf(p) >= 0 ? 1 : 0;
        }
        printf("%-6s %3d patches, %2d of %3d parameters on the screen\n",
               dump.engine,
               static_cast<int>(names.size()) - 1,
               here,
               count);
        parameters += count;
        reached += here;
    }
    fclose(file);
    printf("%d engines, %d patches, %d of %d parameters; %d failed\n", engines, patches, reached, parameters, failed);
    return failed == 0 && engines > 0 ? 0 : 1;
}
