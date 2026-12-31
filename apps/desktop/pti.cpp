// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See pti.h. Offsets are strInstrument's (static_assert 372 bytes there).
#include "pti.h"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <fstream>

#include "../../core/AudioEngine/ConstantValues/ampLogarythmicValues.h"
#include "mapping.h"

namespace desk {

namespace {
constexpr size_t kHeader = 16, kInstrument = 372, kCrc = 4;
constexpr uint32_t kStreamCache = 32768;  // kStreamPreCacheFrames
// file offsets
constexpr int kName = 21, kNameLen = 32, kLength = 60, kStreamFlag = 75, kMode = 76, kStart = 78, kLoop1 = 80,
              kLoop2 = 82, kEnd = 84, kEnv = 92, kCutoff = 260, kRes = 264, kFilterType = 268, kFilterOn = 269,
              kTune = 270, kFine = 271, kVolume = 272, kPan = 276, kThrough = 279, kSlices = 280, kSliceCount = 376,
              kTuneResample = 387;
constexpr int kMaxSlices = 48;

struct Reader {
    const uint8_t* b;
    uint16_t u16(int o) const { return (uint16_t)(b[o] | b[o + 1] << 8); }
    uint32_t u32(int o) const { return (uint32_t)u16(o) | (uint32_t)u16(o + 2) << 16; }
    float f32(int o, float lo, float hi, float bad) const {
        const uint32_t u = u32(o);
        float f;
        memcpy(&f, &u, 4);
        return std::isfinite(f) ? std::min(std::max(f, lo), hi) : bad;
    }
};
// a 16-bit point as the player computes it (without its optional snap to zero)
uint32_t frameAt(uint16_t p, uint32_t len) {
    return std::min(len, (uint32_t)((float)p * ((float)len / 65535)));
}
// Volumes of older files, as the Tracker converts them (convertOldFileVersionVolume.cpp):
// a value 1..100 is a straight line between two dB values.
int oldVolume(int v, float oldLo, float oldHi, float newLo, float newHi) {
    if (!v) return 0;
    const float db = oldLo + (v - 1) * (oldHi - oldLo) / 99.0f;
    const float x = 1.0f + (db - newLo) * 99.0f / (newHi - newLo);
    return (int)std::min(100.0f, std::max(1.0f, x > 0 ? x + 0.5f : x));
}
}  // namespace

uint32_t Pti::trackerBytes() const {
    const bool part = streamed && mode <= kPingpong && frames > kStreamCache;
    return (part ? kStreamCache : frames) * 2;
}

bool readPti(const std::string& path, Pti& out, std::string& err, bool audio) {
    out = Pti();
    std::ifstream f(path, std::ios::binary);
    if (!f) return err = "can't open it", false;
    f.seekg(0, std::ios::end);
    const uint64_t size = (uint64_t)f.tellg();
    f.seekg(0);
    uint8_t head[kHeader + kInstrument + kCrc] = {};
    f.read((char*)head, sizeof head);
    const size_t got = (size_t)f.gcount();
    const Reader r{head};
    if (got < kHeader || head[0] != 'T' || head[1] != 'I' || r.u16(2) != 1) return err = "not a Tracker instrument", false;
    // files from before version 8 have 4 bytes less at the end
    const uint16_t isize = r.u16(12);
    if (isize != kInstrument && !(isize == kInstrument - 4 && head[8] < 8))
        return err = "a version of .pti this app doesn't know", false;
    const size_t data = kHeader + isize + kCrc;
    if (got < data || size < data + 2) return err = "no audio in it", false;
    if (isize < kInstrument) memset(head + kHeader + isize, 0, kInstrument - isize);  // that was the CRC

    const uint64_t bytes = size - data;
    if (bytes > (256u << 20)) return err = "too big for a Tracker instrument", false;
    uint32_t len = r.u32(kLength);
    out.channels = len && (uint64_t)len * 4 == bytes ? 2 : 1;
    if (out.channels == 1) len = (uint32_t)(bytes / 2);  // as the Tracker: a wrong length is the file's
    out.frames = len;

    // what older firmware versions stored differently (mtFileManagerOldVersionRecovery.cpp)
    const int version = head[8];
    if (version < 2 && head[kMode] > 4) head[kMode]++;
    if (version < 5) head[kVolume] = (uint8_t)oldVolume(head[kVolume], -19.8f, 0, -24, 24);
    if (version < 8) head[kTuneResample] = 0;
    if (version < 9) head[kVolume] = (uint8_t)oldVolume(head[kVolume], -24, 24, -12, 12);

    char name[kNameLen + 1] = {};
    memcpy(name, head + kName, kNameLen);
    out.name = name;
    if (out.name.empty()) {
        const size_t slash = path.find_last_of("/\\");
        out.name = path.substr(slash == std::string::npos ? 0 : slash + 1);
        if (out.name.size() > 4) out.name.resize(out.name.size() - 4);
    }
    char tok[16];
    tc::sampleToken(out.name.c_str(), tok, sizeof tok);
    out.token = tok;
    if (out.token.empty()) return err = "it has no name", false;

    // sample.type 1: a wavetable, whatever the play mode says
    out.mode = head[20] == 1 ? kWavetable : head[kMode] <= kGranular ? (PtiMode)head[kMode] : kOneShot;
    out.streamed = head[kStreamFlag] == 'S';
    const uint16_t p0 = r.u16(kStart), l1 = r.u16(kLoop1), l2 = r.u16(kLoop2), p1 = r.u16(kEnd);
    out.end = len;
    if (out.mode <= kPingpong) {
        const bool loops = out.mode != kOneShot;
        // points out of order: the Tracker plays nothing; here the whole sample
        if (p0 < p1 && !(loops && (l1 < p0 || l2 < l1 || p1 < l2))) {
            out.start = frameAt(p0, len);
            out.end = frameAt(p1, len);
            out.loop1 = frameAt(l1, len);
            out.loop2 = frameAt(l2, len);
        } else {
            out.loop2 = len;
        }
        if (loops && out.loop2 <= out.loop1) out.mode = kOneShot;
    } else if (out.mode == kSlice || out.mode == kBeatSlice) {
        const int n = std::min<int>(head[kSliceCount], kMaxSlices);
        for (int i = 0; i < n; i++) out.slices.push_back(frameAt(r.u16(kSlices + 2 * i), len));
        out.sliceThrough = head[kThrough] != 0;
    }
    out.tune = (int8_t)head[kTune] + (int8_t)head[kTuneResample] + (int8_t)head[kFine] / 100.0f;
    out.gain = ampLogValues[std::min<int>(head[kVolume], AMP_LOG_VALUES - 1)];
    out.pan = std::min(100, std::max(0, (int)(int16_t)r.u16(kPan))) / 100.0f;

    out.env = head[kEnv + 19] != 0 && head[kEnv + 18] == 0;  // on, and an envelope (not an LFO)
    out.delay = r.u16(kEnv + 4) / 1000.0f;
    out.attack = r.u16(kEnv + 6) / 1000.0f;
    out.hold = r.u16(kEnv + 8) / 1000.0f;
    out.decay = r.u16(kEnv + 10) / 1000.0f;
    out.sustain = r.f32(kEnv + 12, 0, 1, 1);
    out.release = r.u16(kEnv + 16) / 1000.0f;

    out.filter = head[kFilterOn] == 1 && head[kFilterType] < 3 ? head[kFilterType] + 1 : 0;
    out.cutoff = 20.0f * powf(2.0f, r.f32(kCutoff, 0, 1, 1) * 477.0f / 50.0f);  // the filter's table (mapping.cpp)
    out.q = r.f32(kRes, 0, 4.3f, 0) + 0.7f;                                     // RESONANCE_OFFSET

    if (audio) {
        out.pcm.resize((size_t)len * out.channels);
        f.clear();
        f.seekg((std::streamoff)data);
        std::vector<uint8_t> raw(out.pcm.size() * 2);
        f.read((char*)raw.data(), (std::streamsize)raw.size());
        if ((size_t)f.gcount() != raw.size()) return err = "the file ends too early", false;
        for (size_t i = 0; i < out.pcm.size(); i++) out.pcm[i] = (int16_t)(raw[2 * i] | raw[2 * i + 1] << 8);
    }
    return true;
}

bool writeWav(const std::string& path, const Pti& p) {
    std::vector<uint8_t> b;
    const uint32_t ch = (uint32_t)p.channels, bytes = p.frames * ch * 2;
    b.reserve(44 + bytes);
    auto tag = [&](const char* t) { b.insert(b.end(), t, t + 4); };
    auto u16 = [&](uint32_t v) { b.push_back((uint8_t)v), b.push_back((uint8_t)(v >> 8)); };
    auto u32 = [&](uint32_t v) { u16(v & 0xFFFF), u16(v >> 16); };
    tag("RIFF"), u32(36 + bytes), tag("WAVE"), tag("fmt "), u32(16), u16(1), u16(ch);
    u32(44100), u32(44100 * ch * 2), u16(ch * 2), u16(16), tag("data"), u32(bytes);
    for (uint32_t i = 0; i < p.frames; i++)
        for (uint32_t c = 0; c < ch; c++) u16((uint16_t)p.pcm[(size_t)c * p.frames + i]);
    std::ofstream f(path, std::ios::binary);
    f.write((const char*)b.data(), (std::streamsize)b.size());
    f.close();
    return !f.fail();
}

}  // namespace desk
