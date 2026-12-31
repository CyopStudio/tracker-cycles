// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// MIDI identities (docs/tidal_midi_identities.md): one hardware device per
// text file (channels, mono / poly / drum, named CCs, drum names, presets):
// the shared rig in /Tidal/Midi/*.txt, and a project's own in
// <project>/Midi/*.txt, which replace the shared ones of the same name. Portable, no heap: everything lives in one
// fixed IdentitySet (~50 KB; the device keeps it in SDRAM).
#pragma once
#include <stdint.h>

namespace tc {

constexpr int kMaxIdents = 16;
constexpr int kMaxIdentParams = 64;
constexpr int kMaxIdentDrums = 32;
constexpr int kMaxIdentPresets = 32;
constexpr int kMaxPresetValues = 2048;  // all presets of a project
constexpr int kIdentNameLen = 15;       // as the Program's strings (mini-notation words)

enum class IdentType : uint8_t { Poly, Mono, Drum };

struct IdentParam {
    char name[kIdentNameLen + 1];
    float lo, hi;  // values lo..hi -> 0..127
    uint8_t cc;
    uint8_t chan;  // which of the identity's channels: 0 = A (the first), 1 = B (`chan b`)
};
struct IdentDrum {
    char name[kIdentNameLen + 1];
    uint8_t note;
};
struct IdentPreset {
    char name[kIdentNameLen + 1];
    uint16_t first, count;  // into IdentitySet::presetValue
};
// one message of a preset: a CC (num = controller) or a program change (num = 0..127)
struct PresetValue {
    uint8_t program;  // 1 = program change
    uint8_t num;
    uint8_t value;
    uint8_t chan;  // 0 = channel A, 1 = B
};

struct Identity {
    char name[kIdentNameLen + 1];
    IdentType type;
    uint8_t nchan;    // 1 or 2 (two: n1 / n2)
    uint8_t chan[2];  // 0-based MIDI channels
    uint8_t fileChan[2];  // as the file says (chan: what plays, see setDevice)
    uint8_t nparams, ndrums, npresets;
    IdentParam params[kMaxIdentParams];
    IdentDrum drums[kMaxIdentDrums];
    IdentPreset presets[kMaxIdentPresets];

    const IdentParam* param(const char* n) const;
    const IdentDrum* drum(const char* n) const;
    const IdentPreset* preset(const char* n) const;
};

struct IdentError {
    int line = 0;  // 1-based; 0 = the file as a whole
    char msg[96] = {};
};

// The scaled CC value (0..127) of `v` for a parameter: lo..hi -> 0..127,
// rounded and clamped.
uint8_t identCcValue(const IdentParam& p, float v);

class IdentitySet {
public:
    void clear();
    // Parses one file and adds its identity. On an error nothing is added
    // (the set stays as it was) and `err` names the line. A project's file
    // (`project`) whose name a shared (non-project) identity already has
    // replaces it in its place (same index, so the pads keep their order);
    // two files of the same kind with one name are an error.
    // `replaced` (optional): set when it replaced one.
    bool load(const char* text, int len, IdentError& err, bool project = false, bool* replaced = nullptr);
    int count() const { return n_; }
    // true: identity i came from the project's own folder
    bool fromProject(int i) const { return project_[i]; }
    const Identity& at(int i) const { return id_[i]; }
    const Identity* find(const char* name) const;
    // The devices put on channels in Config > MIDI devices: one name per
    // channel (0-based). A device on none plays on its file's channel. A
    // second channel moves along. They outlive clear(): every project has them.
    int deviceOn(int ch) const;     // the identity a channel plays, -1: none
    void setDevice(int ch, int i);  // i -1: none, what the files say
    // As text, a line per channel: "05 td3". Read after loading the files.
    void readChannels(const char* text);
    void applyChannels();
    int writeChannels(char* text, int cap) const;
    const PresetValue& presetValue(int i) const { return values_[i]; }
    int presetValues() const { return nvalues_; }
    // Make every identity's parameter names controls (library.h device
    // parameters), replacing the last set. Returns how many names didn't fit
    // (kMaxUserControls). Call before parsing code that uses them.
    int registerParams() const;
    // The parameter `name` of the identity `ident` (nullptr: none).
    const IdentParam* param(const char* ident, const char* name) const;

private:
    Identity id_[kMaxIdents + 1];  // +1: where a file is parsed before it replaces one
    bool project_[kMaxIdents];
    char onChan_[16][kIdentNameLen + 1];  // setDevice's names, "" = none
    PresetValue values_[kMaxPresetValues];
    int n_ = 0;
    int nvalues_ = 0;
};

// Names a parameter may not take: the MIDI and note controls the mapper
// already gives a meaning on MIDI slots, and Tidal function names.
bool identNameReserved(const char* name);

}  // namespace tc
