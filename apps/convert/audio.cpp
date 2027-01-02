// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See audio.h. File offsets of a .pti: apps/desktop/pti.cpp.
#include "audio.h"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <fstream>

#include "../../core/source/wavChunkScan.h"

namespace conv {
namespace {

constexpr uint32_t kStreamFrames = 128 * 1024;  // 256 KB and up plays from the card, as the Tracker's import does
constexpr uint32_t kStreamCache = 32768;        // what then stays in memory

struct Format {
    uint64_t at = 0, bytes = 0;
    double rate = 0;
    int channels = 0, bits = 0;
    bool big = false, flt = false, sign8 = false;
    int width() const { return (bits + 7) / 8; }
    uint64_t frames() const { return channels && bits ? bytes / (uint64_t)(width() * channels) : 0; }
};

uint32_t be32(const uint8_t* b) { return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }
uint16_t be16(const uint8_t* b) { return (uint16_t)(b[0] << 8 | b[1]); }

bool scan(std::ifstream& f, Format& o, std::string& err) {
    f.seekg(0, std::ios::end);
    const uint64_t size = (uint64_t)f.tellg();
    auto readAt = [&](uint64_t at, uint8_t* b, uint32_t n) {
        f.clear();
        f.seekg((std::streamoff)at);
        f.read((char*)b, n);
        return (uint32_t)f.gcount() == n;
    };
    uint8_t h[26];
    if (size < 12 || size > 0xFFFFFFF0u || !readAt(0, h, 12)) return err = "not a sound file", false;
    if (!memcmp(h, "FORM", 4) && (!memcmp(h + 8, "AIFF", 4) || !memcmp(h + 8, "AIFC", 4))) {
        const bool aifc = h[11] == 'C';
        bool com = false, snd = false;
        o.big = o.sign8 = true;
        for (uint64_t at = 12; at + 8 <= size;) {
            if (!readAt(at, h, 8)) break;
            const uint32_t n = be32(h + 4);
            if (!memcmp(h, "COMM", 4)) {
                uint8_t c[22] = {};
                if (!readAt(at + 8, c, aifc ? 22 : 18)) break;
                o.channels = be16(c), o.bits = be16(c + 6);
                // 80-bit float sample rate
                o.rate = ldexp((double)be32(c + 10) * 4294967296.0 + be32(c + 14), (be16(c + 8) & 0x7FFF) - 16383 - 63);
                if (aifc && !memcmp(c + 18, "sowt", 4)) o.big = false;
                else if (aifc && (!memcmp(c + 18, "fl32", 4) || !memcmp(c + 18, "FL32", 4))) o.flt = true;
                else if (aifc && memcmp(c + 18, "NONE", 4) && memcmp(c + 18, "twos", 4))
                    return err = "compressed AIFF", false;
                com = true;
            } else if (!memcmp(h, "SSND", 4)) {
                uint8_t c[4];
                if (!readAt(at + 8, c, 4)) break;
                o.at = at + 16 + be32(c);
                const uint64_t end = std::min<uint64_t>(size, at + 8 + n);
                o.bytes = end > o.at ? end - o.at : 0;
                snd = true;
            }
            at += 8 + (uint64_t)n + (n & 1);
        }
        if (!com || !snd) return err = "damaged AIFF file", false;
    } else {
        wavChunkScan::Info w;
        if (!wavChunkScan::scan((uint32_t)size, readAt, w)) return err = "not a WAV or AIFF file", false;
        if (w.format != 1 && w.format != 3) return err = "compressed WAV", false;
        o.at = w.dataOffset, o.bytes = w.dataBytes, o.rate = w.sampleRate, o.channels = w.channels;
        o.bits = w.bitsPerSample, o.flt = w.format == 3;
    }
    const int b = o.width();
    if (o.channels < 1 || o.channels > 32 || b < 1 || !(o.flt ? b == 4 || b == 8 : b <= 4) || o.rate < 1000 ||
        o.rate > 400000)
        return err = "a sound format the converter doesn't know", false;
    if (!o.frames()) return err = "no audio in it", false;
    return true;
}

double sampleAt(const uint8_t* p, const Format& o) {
    uint8_t b[8];
    const int w = o.width();
    for (int i = 0; i < w; i++) b[i] = o.big ? p[w - 1 - i] : p[i];  // little-endian now
    if (o.flt) {
        double d;
        float s;
        if (w == 8) memcpy(&d, b, 8);
        else memcpy(&s, b, 4), d = s;
        return std::isfinite(d) ? d : 0;
    }
    if (w == 1) return o.sign8 ? (int8_t)b[0] / 128.0 : (b[0] - 128) / 128.0;
    uint32_t u = 0;
    for (int i = 0; i < w; i++) u |= (uint32_t)b[i] << (8 * (4 - w + i));
    return (int32_t)u / 2147483648.0;
}

// windowed sinc; ratio = input rate / output rate
std::vector<float> resample(const std::vector<float>& x, double ratio) {
    const double cut = std::min(1.0, 1 / ratio);
    const int half = (int)ceil(16 / cut), res = 256;
    std::vector<float> table((size_t)half * res + 2), y((size_t)std::max(1.0, round(x.size() / ratio)));
    for (size_t i = 0; i < table.size(); i++) {
        const double t = (double)i / res, p = M_PI * t * cut;
        table[i] = t >= half ? 0 : (float)((t ? sin(p) / p : 1) * cut * (0.5 + 0.5 * cos(M_PI * t / half)));
    }
    for (size_t i = 0; i < y.size(); i++) {
        const double c = i * ratio;
        const long a = std::max(0L, (long)ceil(c - half)), b = std::min((long)x.size() - 1, (long)floor(c + half));
        double s = 0;
        for (long k = a; k <= b; k++) {
            const double q = fabs(k - c) * res;
            const size_t j = (size_t)q;
            s += x[(size_t)k] * (table[j] + (table[j + 1] - table[j]) * (q - j));
        }
        y[i] = (float)s;
    }
    return y;
}

uint32_t crc32(const uint8_t* b, size_t n) {
    uint32_t c = ~0u;
    for (size_t i = 0; i < n; i++) {
        c ^= b[i];
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}

struct Bytes {
    std::vector<uint8_t> b;
    void u16(size_t o, uint32_t v) { b[o] = (uint8_t)v, b[o + 1] = (uint8_t)(v >> 8); }
    void u32(size_t o, uint32_t v) { u16(o, v & 0xFFFF), u16(o + 2, v >> 16); }
    void f32(size_t o, float v) {
        uint32_t u;
        memcpy(&u, &v, 4);
        u32(o, u);
    }
};

bool writeAll(const std::string& path, const std::vector<uint8_t>& b) {
    std::ofstream f(path, std::ios::binary);
    f.write((const char*)b.data(), (std::streamsize)b.size());
    f.close();
    return !f.fail();
}

// A slice point as the player computes it: a 16-bit fraction of the length
uint32_t slicePos(uint32_t s, uint32_t len) { return (uint32_t)((float)s * ((float)len / 65535)); }

// Slice points have steps of length / 65535: each lands in silence before its clip
struct Layout {
    std::vector<uint32_t> points, starts;
    uint32_t total = 0;
};
bool layout(const std::vector<std::vector<int16_t>>& clips, Layout& l) {
    constexpr uint32_t kGuard = 8;
    uint64_t sum = 0;
    for (const auto& c : clips) sum += c.size();
    uint64_t total = sum;
    for (int i = 0; i < 8; i++) total = sum + clips.size() * (2 * kGuard + total / 65535 + 3) + kGuard;
    if (total > (100u << 20)) return false;
    l.total = (uint32_t)total;
    uint32_t end = 0;
    for (size_t i = 0; i < clips.size(); i++) {
        uint32_t s = 0;
        if (i) {
            const uint32_t want = end + kGuard;
            s = (uint32_t)((double)want / l.total * 65535);
            s = s > 2 ? s - 2 : 0;
            while (s < 65535 && slicePos(s, l.total) < want) s++;
        }
        l.points.push_back(s);
        l.starts.push_back(slicePos(s, l.total) + kGuard);
        end = l.starts.back() + (uint32_t)clips[i].size();
    }
    return end <= l.total;
}

}  // namespace

bool readSample(const std::string& path, std::vector<int16_t>& pcm, std::string& err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return err = "can't open it", false;
    Format o;
    if (!scan(f, o, err)) return false;
    std::vector<uint8_t> raw((size_t)(o.frames() * o.width() * o.channels));
    f.clear();
    f.seekg((std::streamoff)o.at);
    f.read((char*)raw.data(), (std::streamsize)raw.size());
    if ((size_t)f.gcount() != raw.size()) return err = "the file ends too early", false;
    std::vector<float> x((size_t)o.frames());
    const uint8_t* p = raw.data();
    for (auto& v : x) {
        double s = 0;
        for (int c = 0; c < o.channels; c++, p += o.width()) s += sampleAt(p, o);
        v = (float)(s / o.channels);
    }
    if (fabs(o.rate - kRate) > 0.5) x = resample(x, o.rate / kRate);
    pcm.resize(x.size());
    for (size_t i = 0; i < x.size(); i++) pcm[i] = (int16_t)std::min(32767.0, std::max(-32768.0, round(x[i] * 32767.0)));
    return true;
}

size_t trimSilence(std::vector<int16_t>& pcm) {
    constexpr size_t kBefore = kRate / 1000, kFade = kRate / 50;  // 1 ms ahead of the sound, 20 ms to fade after it
    int peak = 0;
    for (int v : pcm) peak = std::max(peak, abs(v));
    const int quiet = std::max(3, peak / 1000);
    size_t from = 0, to = pcm.size();
    while (from < to && abs(pcm[from]) <= quiet) from++;
    while (to > from && abs(pcm[to - 1]) <= quiet) to--;
    const size_t before = pcm.size();
    if (from == to) return pcm.clear(), before;
    from -= std::min(from, kBefore);
    if (to + kFade < pcm.size()) {
        for (size_t i = 0; i < kFade; i++) pcm[to + i] = (int16_t)(pcm[to + i] * (long)(kFade - i) / (long)kFade);
        pcm.resize(to + kFade);
    }
    pcm.erase(pcm.begin(), pcm.begin() + (std::ptrdiff_t)from);
    return before - pcm.size();
}

double sampleSeconds(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    Format o;
    std::string err;
    return f && scan(f, o, err) ? (double)o.frames() / o.rate : 0;
}

uint32_t memoryOf(const Instrument& in) {
    if (in.sliced) {
        Layout l;
        return layout(in.clips, l) ? l.total * 2 : 0;
    }
    const size_t n = in.clips.empty() ? 0 : in.clips[0].size();
    return (uint32_t)(n >= kStreamFrames ? kStreamCache : n) * 2;
}

static bool ptiBytes(const Instrument& in, std::vector<uint8_t>& out, std::string& err) {
    Layout l;
    if (in.clips.empty() || in.clips.size() > (in.sliced ? kMaxSlices : 1)) return err = "bad number of samples", false;
    if (in.sliced) {
        if (!layout(in.clips, l)) return err = "too long for one instrument", false;
    } else {
        l.total = (uint32_t)in.clips[0].size();
        l.points = l.starts = {0};
    }
    Bytes d;
    d.b.resize(392 + (size_t)l.total * 2);
    memcpy(&d.b[0], "TI\x01\x00\x01\x05\x00\x01\x09\x09\x09\x09", 12);
    d.u16(12, 372);
    d.b[16] = 1;
    memcpy(&d.b[21], in.name.data(), std::min<size_t>(in.name.size(), 31));
    d.u32(60, l.total);
    d.u16(64, 2048);
    if (!in.sliced && l.total >= kStreamFrames) d.b[75] = 'S';
    d.b[76] = in.sliced ? 4 : 0;
    d.u16(80, 1), d.u16(82, 65534), d.u16(84, 65535);
    for (int e = 0; e < 6; e++) {
        const size_t o = 92 + e * 20;
        d.f32(o, 1);
        d.u16(o + 6, e ? 3000 : 0);  // no attack on the volume: SuperDirt plays a sample's start as it is
        d.f32(o + 12, 1);
        d.u16(o + 16, 1000);
        d.b[o + 19] = e ? 0 : 1;
        d.b[212 + e * 8] = 2;
        d.f32(216 + e * 8, 0.5f);
    }
    d.f32(260, 1);
    d.b[272] = 50;
    d.u16(276, 50);
    if (in.sliced) {
        for (size_t i = 0; i < l.points.size(); i++) d.u16(280 + i * 2, l.points[i]);
        d.b[376] = (uint8_t)l.points.size();
    }
    d.u16(378, 441);
    d.b[386] = 16;
    d.u32(388, crc32(d.b.data(), 388));
    for (size_t i = 0; i < in.clips.size(); i++)
        for (size_t k = 0; k < in.clips[i].size(); k++) d.u16(392 + 2 * (l.starts[i] + k), (uint16_t)in.clips[i][k]);
    out.swap(d.b);
    return true;
}

bool writePti(const std::string& path, const Instrument& in, std::string& err) {
    std::vector<uint8_t> b;
    if (!ptiBytes(in, b, err)) return false;
    return writeAll(path, b) || (err = "can't write " + path, false);
}

bool samePti(const std::string& path, const Instrument& in) {
    std::vector<uint8_t> b;
    std::string err;
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f || !ptiBytes(in, b, err) || (size_t)f.tellg() != b.size()) return false;
    std::vector<uint8_t> have(b.size());
    f.seekg(0);
    f.read((char*)have.data(), (std::streamsize)have.size());
    return f && have == b;
}

bool writeProjectFile(const std::string& path, const std::string& name, double bpm) {
    static const uint8_t kBlank[] = {
#include "project_mt.inc"
    };
    Bytes d;
    d.b.assign(kBlank, kBlank + sizeof kBlank);
    memcpy(&d.b[4], "\x01\x01\x01\xff\x12\x12\x12\x12", 8);  // firmware 1.1.1, structure 18
    d.f32(448, (float)std::min(400.0, std::max(10.0, bpm)));
    memcpy(&d.b[2064], name.data(), std::min<size_t>(name.size(), 32));
    memcpy(&d.b[2064 + 33], "Projects", 8);
    d.u32(2320, crc32(d.b.data(), 2320));
    return writeAll(path, d.b);
}

}  // namespace conv
