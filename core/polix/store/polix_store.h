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
    Chain = 3,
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

// ---------------------------------------------------------------------------- preset chains
// (manual p.171-178). A link plays its preset for Total Pulses x repeats (Total Pulses "--":
// Queue Pulses x repeats; both "--": the link holds until a reset). Mutes: bit 0 TRK 1,
// bit 1 TRK 2, bit 2 MOD lanes (set = muted).
static constexpr int kChainLinks = 32;
static constexpr int kChainSlots = 8;

struct ChainLink
{
    int8_t preset = -1; // slot 0..63, -1 empty
    uint8_t repeats = 1; // 1..64
    uint8_t mutes = 0;
};

struct Chain
{
    uint8_t length = 0;
    ChainLink link[kChainLinks];
};

static constexpr size_t kChainFileSize = sizeof(FileHeader) + sizeof(Chain);
size_t encodeChain(const Chain& c, uint8_t* out);
bool decodeChain(const uint8_t* in, size_t len, Chain& out);
void sanitize(Chain& c);
void chainFileName(int slot, char* out, size_t cap); // "C1.plx" .. "C8.plx"

// Editing.
bool chainInsert(Chain& c, int at, const ChainLink& l); // false if full
void chainDelete(Chain& c, int at);
// Quick-chain tap of a preset with the cursor at `sel`: on a link, sets its preset; on the
// "new link" row (sel == length) appends a link, unless `again` (the same preset tapped right
// after appending it), which adds a repeat to the last link instead. Returns the new cursor.
int chainTap(Chain& c, int sel, int preset, bool again);
// Pulses link `i` plays for (0 = holds until a reset).
uint32_t chainLinkPulses(const ChainLink& l, uint16_t presetTotalPulses, uint16_t queuePulses);
// Next link with a preset after `i` (wrapping; i = -1 gives the first), -1 if there is none.
int chainNext(const Chain& c, int i);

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
