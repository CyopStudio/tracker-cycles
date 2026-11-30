// tracker-polix: preset storage format and preset-load timing (Phase 7, plan D9).
// Portable (no tracker headers), host-tested; the firmware glue (host/polix_storage.cpp) does
// the SD I/O.
//
// File = 12-byte header + payload. Header: "PLX\0", kind, version, payload size, FNV-1a checksum
// of the payload. The payload is the raw struct(s). When a struct layout changes, bump
// kFormatVersion and add a converter in decode*() so older files keep loading.
// Every decoded preset is sanitized (enums and indexes clamped), so a damaged or foreign file
// can never make the engine index out of range.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "../engine/polix_preset.h"

namespace polix
{

static constexpr int kPresetBanks = 8;
static constexpr int kPresetSlots = 8;
static constexpr int kPresetCount = kPresetBanks * kPresetSlots;
static constexpr uint8_t kFormatVersion = 1;

enum class FileKind : uint8_t
{
    Preset = 1,
    Live = 2,
};

struct FileHeader
{
    char magic[4];
    uint8_t kind;
    uint8_t version;
    uint16_t size;
    uint32_t checksum;
};

// The live state autosave (stands in for the Metropolix EEPROM): the preset in use, the global
// settings, which slot it came from, and a sequence number (two files are written alternately).
struct LiveState
{
    Preset preset;
    GlobalSettings settings;
    int8_t slot = -1; // preset slot the state was loaded from / saved to, -1 none
    uint32_t sequence = 0;
};

static constexpr size_t kPresetFileSize = sizeof(FileHeader) + sizeof(Preset);
static constexpr size_t kLiveFileSize = sizeof(FileHeader) + sizeof(LiveState);

uint32_t checksum(const void* data, size_t len);

// Encode into `out` (at least k*FileSize bytes); returns the byte count.
size_t encodePreset(const Preset& p, uint8_t* out);
size_t encodeLive(const LiveState& s, uint8_t* out);
// Decode and sanitize; false (and `out` untouched) if the data isn't a valid file of that kind.
bool decodePreset(const uint8_t* in, size_t len, Preset& out);
bool decodeLive(const uint8_t* in, size_t len, LiveState& out);

void sanitize(Preset& p);
void sanitize(GlobalSettings& g);

// "P35.plx" style file name for slot 0..63 (bank 3, slot 5); cap >= 8.
void presetFileName(int slot, char* out, size_t cap);

// LOAD DELAY (manual p.108-111).
enum class LoadDelay : uint8_t
{
    Instant,
    QueuePulses, // at a multiple of Queue Pulses since the last reset ("--": on a manual reset)
    TotalPulses, // when the playing preset's Total Pulses resync happens ("--": as QueuePulses)
};

// Should a queued preset load at the pulse that is about to play?
//  pulsesSinceReset: pulses played since the last global reset (Engine::pulseCount()).
//  manualReset: RESET was pressed since the load was queued.
//  running: false = stopped (queued loads happen at once, manual p.110 note 1).
bool loadDue(LoadDelay delay, uint16_t queuePulses, uint16_t totalPulses, uint32_t pulsesSinceReset,
             bool manualReset, bool running);

} // namespace polix
