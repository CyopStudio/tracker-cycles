#ifdef FEATURE_TB303

#include "tb303_synth.h"

#include "Platform.h"
#include "SdPaths.h"
#include "TrackerImpl.h"
#include "cr_section_macros.h"
#include "fileManager.h"
#include "fileTransfer.h"
#include "mtAudioEngine.h"

#include <cstdio>
#include <cstring>
#include <new>
#include <string>

using namespace tb303;

namespace
{

// Constructed in tb303Init(): the RAM for initialised data is nearly full on this chip.
alignas(Part) uint8_t s_partBytes[sizeof(Part)];
bool s_dirty;

constexpr int kMaxFiles = 64;
constexpr int kNameSize = sizeof(SynthPartSettings::patchName);
constexpr char kExtension[] = ".patch";
__NOINIT(EXTERNAL_RAM) char s_fileNames[kMaxFiles * (kNameSize + 8)];
__NOINIT(EXTERNAL_RAM) char s_oldFileNames[kMaxFiles * (kNameSize + 8)]; // of the old folder
__NOINIT(EXTERNAL_RAM) char* s_files[kMaxFiles];
int s_fileCount;

int s_scopeAt;   // points taken, -1 when waiting for a crossing
int s_scopeSkip; // samples until the next
float s_scopeLast;
int8_t s_scope[kTb303ScopePoints];
volatile bool s_scopeFull;

// Notes come from the audio interrupt, the MIDI interrupt and the main loop.
class Lock
{
  public:
    Lock()
    {
        __asm__ volatile("MRS %0, primask" : "=r"(mask));
        __asm__ volatile("CPSID i" ::: "memory");
    }
    ~Lock() { __asm__ volatile("MSR primask, %0" ::"r"(mask) : "memory"); }

  private:
    uint32_t mask;
};

FileSystem* files()
{
    return TrackerImpl::getInstance()->getPlatform()->getFileSystem();
}

std::string patchFolder()
{
    return SdPaths::synthPatchesDir(files()) + "/CP303";
}

// Where CE303 1.2.0b saved its patches. They are still listed, nothing is written there.
std::string oldPatchFolder()
{
    return SdPaths::synthPatchesDir(files()) + "/TB303";
}

bool inOldFolder(const char* file)
{
    return file >= s_oldFileNames && file < s_oldFileNames + sizeof(s_oldFileNames);
}

bool isPatchFile(const char* name)
{
    const size_t length = strlen(name);
    constexpr size_t extension = sizeof(kExtension) - 1;
    return name[0] != '.' && length > extension && length - extension < kNameSize &&
           strcasecmp(name + length - extension, kExtension) == 0;
}

// Adds the patches of a folder to s_files, without those that are built in.
void listPatches(const std::string& folder, char* names, int namesSize)
{
    int count = kMaxFiles - s_fileCount;
    if (count == 0)
    {
        return;
    }
    files()->listDirContents(
      folder.c_str(),
      FileSystem::kFiles,
      [](const char* name)
      {
          if (!isPatchFile(name))
          {
              return false;
          }
          for (int i = 0; i < kPresetCount; i++) // the built-in one is the same
          {
              const size_t length = strlen(kPresets[i].name);
              if (strncasecmp(name, kPresets[i].name, length) == 0 &&
                  strcasecmp(name + length, kExtension) == 0)
              {
                  return false;
              }
          }
          return true;
      },
      names,
      namesSize,
      kNameSize + 8,
      count,
      s_files + s_fileCount);
    s_fileCount += count;
}

bool readPatchFile(const char* path, Patch& patch)
{
    FileSystem* fs = files();
    if (!fs->exists(path))
    {
        return false;
    }
    auto [ok, file] = fs->openFile(path, FileSystem::kRead);
    if (!ok)
    {
        return false;
    }
    uint8_t data[kPatchMaxSize];
    const int32_t size = fs->readFile(data, sizeof(data), file);
    fs->closeFile(file);
    return size > 0 && readPatch(data, static_cast<size_t>(size), patch);
}

bool writePatchFile(const char* path)
{
    uint8_t data[kPatchMaxSize];
    const size_t size = writePatch(tb303Part().getPatch(), data, sizeof(data));
    FileSystem* fs = files();
    if (size == 0 || !fs->isSdCardInserted())
    {
        return false;
    }
    auto [ok, file] = fs->openFile(path, FileSystem::kWriteCreateNew);
    if (!ok)
    {
        return false;
    }
    const bool written = fs->writeFile(data, size, file) == static_cast<int32_t>(size);
    fs->closeFile(file);
    return written;
}

void workspacePatchPath(char* path, size_t size)
{
    snprintf(path, size, "/%s/0%s", kWorkspaceFolder, kExtension);
}

void usePatch(const Patch& patch)
{
    Lock lock;
    tb303Part().setPatch(patch);
}

void usePreset(int index)
{
    Patch patch;
    memcpy(patch.values, kPresets[index].values, sizeof(patch.values));
    usePatch(patch);
}

void nameIt(SynthPartSettings& settings, const char* name)
{
    snprintf(settings.patchName, sizeof(settings.patchName), "%s", name);
}

} // namespace

void tb303Init()
{
    new (s_partBytes) Part(AUDIO_SAMPLE_RATE_EXACT);
    s_scopeAt = -1;
}

Part& tb303Part()
{
    return *std::launder(reinterpret_cast<Part*>(s_partBytes));
}

// ---- notes and controllers ----

void tb303NoteOn(uint8_t note, uint8_t velocity, uint8_t channel)
{
    if (channel == 1)
    {
        Lock lock;
        tb303Part().noteOn(note, velocity);
    }
}

void tb303NoteOff(uint8_t note, uint8_t channel)
{
    if (channel == 1)
    {
        Lock lock;
        tb303Part().noteOff(note);
    }
}

void tb303ControlChange(uint8_t cc, uint8_t value, uint8_t channel)
{
    if (channel == 1)
    {
        Lock lock;
        tb303Part().controlChange(cc, value);
    }
}

void tb303PitchBend(int value, uint8_t channel)
{
    if (channel == 1)
    {
        Lock lock;
        tb303Part().pitchBend(value);
    }
}

bool tb303Slides(int effect)
{
    const int value = effect >= 0 ? effect : tb303Settings().macroValue[3];
    return value > kCCMaxValue / 2 || tb303Part().param(kStepSlide) > 0.5f;
}

// ---- settings of the project ----

SynthPartSettings& tb303Settings()
{
    return mtProject.values.synthPart[0];
}

void tb303InitSettings(SynthPartSettings& settings)
{
    memset(&settings, 0, sizeof(settings));
    settings.gainDb = kTb303GainInit;
    settings.voiceCount = 1;
    settings.gateLength = kTb303GateInit;
    for (int i = 0; i < kSynthMacrosCount; i++)
    {
        const bool bothWays = i < 3 || i == 5; // not Slide and Accent
        settings.macroValue[i] = bothWays ? kCCMidValue : kCCMinValue;
    }
    nameIt(settings, kPresets[0].name);
}

void tb303ApplySettings()
{
    SynthPartSettings& s = tb303Settings();
    bool ok = s.gainDb >= kTb303GainMin && s.gainDb <= kTb303GainMax && s.panning >= -100.0f &&
              s.panning <= 100.0f && s.reverbSend >= 0.0f && s.reverbSend <= 100.0f &&
              s.delaySend >= 0.0f && s.delaySend <= 100.0f;
    for (uint8_t value : s.macroValue)
    {
        ok = ok && value <= kCCMaxValue;
    }
    // A project from a firmware without synths has only zeros there.
    if (!ok || (s.patchName[0] == 0 && s.voiceCount == 0))
    {
        tb303InitSettings(s);
    }
    if (s.gateLength < kTb303GateMin || s.gateLength > kTb303GateFull)
    {
        s.gateLength = kTb303GateInit; // a project from before this setting
    }
    s.patchName[sizeof(s.patchName) - 1] = 0;
    engine.refreshSynthInstrumentParams(s, 0);
}

// ---- editing ----

void tb303SetParam(int id, float value)
{
    Lock lock;
    tb303Part().setParam(id, value);
    s_dirty = true;
}

void tb303ResetParam(int id)
{
    tb303SetParam(id, paramInfo(id).init);
}

const char* tb303DisplayName()
{
    static char name[6 + kNameSize];
    snprintf(name, sizeof(name), "CP303 %s", tb303Settings().patchName);
    return name;
}

// ---- patches ----

int tb303PatchCount(bool rescan)
{
    if (rescan)
    {
        s_fileCount = 0;
        if (files()->isSdCardInserted())
        {
            listPatches(patchFolder(), s_fileNames, sizeof(s_fileNames));
            listPatches(oldPatchFolder(), s_oldFileNames, sizeof(s_oldFileNames));
        }
        for (int i = 0; i < s_fileCount; i++)
        {
            char* dot = strrchr(s_files[i], '.');
            if (dot)
            {
                *dot = 0;
            }
        }
        std::sort(s_files,
                  s_files + s_fileCount,
                  [](const char* a, const char* b) { return strcasecmp(a, b) < 0; });
    }
    return kPresetCount + s_fileCount;
}

const char* tb303PatchName(int index)
{
    if (index < 0 || index >= kPresetCount + s_fileCount)
    {
        return "";
    }
    return index < kPresetCount ? kPresets[index].name : s_files[index - kPresetCount];
}

bool tb303LoadPatch(int index)
{
    if (index < 0 || index >= kPresetCount + s_fileCount)
    {
        return false;
    }
    if (index < kPresetCount)
    {
        usePreset(index);
    }
    else
    {
        Patch patch;
        const char* name = tb303PatchName(index);
        const std::string folder = inOldFolder(name) ? oldPatchFolder() : patchFolder();
        const std::string path = folder + "/" + name + kExtension;
        if (!readPatchFile(path.c_str(), patch))
        {
            return false;
        }
        usePatch(patch);
    }
    nameIt(tb303Settings(), tb303PatchName(index));
    s_dirty = true;
    newFileManager.setProjectStructChanged();
    return true;
}

bool tb303SaveUserPatch()
{
    if (!files()->isSdCardInserted())
    {
        return false;
    }
    const std::string folder = patchFolder();
    if (!SdPaths::ensureDir(files(), folder))
    {
        return false;
    }
    for (int n = 1; n < 1000; n++)
    {
        char name[kNameSize];
        snprintf(name, sizeof(name), "User %d", n);
        const std::string path = folder + "/" + name + kExtension;
        const std::string oldPath = oldPatchFolder() + "/" + name + kExtension;
        if (files()->exists(path.c_str()) || files()->exists(oldPath.c_str()))
        {
            continue;
        }
        if (!writePatchFile(path.c_str()))
        {
            return false;
        }
        nameIt(tb303Settings(), name);
        newFileManager.setProjectStructChanged();
        return true;
    }
    return false;
}

// ---- with the project ----

void tb303NewProject(SynthPartSettings& settings)
{
    tb303InitSettings(settings);
    usePreset(0);
    s_dirty = true; // the workspace still has the patch of the project before
}

void tb303CopyProjectPatch(const char* fromFolder, const char* toFolder)
{
    const std::string from = std::string(fromFolder) + "/0" + kExtension;
    const std::string to = std::string(toFolder) + "/0" + kExtension;
    if (!cFileTransfer::copyFile(files(), from.c_str(), to.c_str()) && files()->exists(to.c_str()) &&
        !files()->exists(from.c_str()))
    {
        files()->remove(to.c_str()); // or the project would get the patch of another one
    }
}

void tb303LoadWorkspacePatch()
{
    char path[32];
    workspacePatchPath(path, sizeof(path));
    {
        Lock lock;
        tb303Part().allNotesOff();
    }
    Patch patch;
    if (readPatchFile(path, patch))
    {
        usePatch(patch);
    }
    else
    {
        // None, or one of another synth: that file stays until something is changed here.
        usePreset(0);
        nameIt(tb303Settings(), kPresets[0].name);
        if (tb303Settings().voiceCount == 0)
        {
            tb303InitSettings(tb303Settings());
        }
    }
    s_dirty = false;
}

void tb303SaveWorkspacePatch()
{
    if (!s_dirty)
    {
        return;
    }
    char path[32];
    workspacePatchPath(path, sizeof(path));
    if (writePatchFile(path))
    {
        s_dirty = false;
    }
}

bool tb303PatchDirty()
{
    return s_dirty;
}

// ---- the screen's view of the sound ----

void tb303Scope(const float* samples, int count)
{
    constexpr int kEvery = 12;
    if (s_scopeFull)
    {
        return;
    }
    for (int i = 0; i < count; i++)
    {
        const float x = samples[i];
        if (s_scopeAt < 0)
        {
            if (s_scopeLast < 0.0f && x >= 0.0f)
            {
                s_scopeAt = 0;
                s_scopeSkip = 0;
            }
        }
        s_scopeLast = x;
        if (s_scopeAt >= 0 && --s_scopeSkip < 0)
        {
            s_scopeSkip = kEvery - 1;
            s_scope[s_scopeAt++] = static_cast<int8_t>(std::clamp(x, -1.0f, 1.0f) * 100.0f);
            if (s_scopeAt == kTb303ScopePoints)
            {
                s_scopeAt = -1;
                s_scopeFull = true;
                return;
            }
        }
    }
}

bool tb303TakeScope(int8_t* points)
{
    if (!s_scopeFull)
    {
        return false;
    }
    memcpy(points, s_scope, sizeof(s_scope));
    s_scopeFull = false;
    return true;
}

#endif
