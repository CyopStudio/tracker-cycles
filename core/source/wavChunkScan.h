#ifndef SOURCE_WAVCHUNKSCAN_H_
#define SOURCE_WAVCHUNKSCAN_H_

#include <stdint.h>
#include <string.h>

// A forgiving walk over the chunks of a WAV file, without hardware dependencies.
//
// readHeader() (wavHeaderReader.h) refuses files whose sizes do not add up. Many older sample
// packs have such files, and they still hold usable audio. Here the RIFF size is ignored, a data
// chunk that runs past the end of the file (or has size 0) is cut to the file, an odd-sized
// chunk without its pad byte is accepted, and WAVE_FORMAT_EXTENSIBLE is read as its sub-format.
namespace wavChunkScan
{
struct Info
{
    uint32_t dataOffset;
    uint32_t dataBytes;
    uint32_t sampleRate;
    uint16_t channels;
    uint16_t bitsPerSample;
    uint16_t format;
};

inline uint16_t readLe16(const uint8_t* bytes)
{
    return (uint16_t)(bytes[0] | (bytes[1] << 8));
}

inline uint32_t readLe32(const uint8_t* bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

inline bool isChunkId(const uint8_t* bytes)
{
    for (int i = 0; i < 4; i++)
    {
        if (bytes[i] < 0x20 || bytes[i] > 0x7E)
        {
            return false;
        }
    }
    return true;
}

// readAt(offset, buffer, size) returns true if all bytes were read.
template<typename ReadAt>
bool scan(uint32_t fileSize, ReadAt readAt, Info& info)
{
    constexpr uint16_t kFormatExtensible = 0xFFFE;
    constexpr uint32_t kMinimumFmtSize = 16;
    constexpr uint32_t kSubFormatOffset = 24;

    info = {};

    uint8_t bytes[kSubFormatOffset + 2];
    if (fileSize < 12 || !readAt(0, bytes, 12) || memcmp(bytes, "RIFF", 4) != 0 ||
        memcmp(bytes + 8, "WAVE", 4) != 0)
    {
        return false;
    }

    bool foundFmt = false;
    bool foundData = false;
    uint32_t position = 12;

    while (!(foundFmt && foundData) && position <= fileSize - 8)
    {
        if (!readAt(position, bytes, 8) || !isChunkId(bytes))
        {
            break;
        }

        const uint32_t chunkSize = readLe32(bytes + 4);
        const uint32_t contentStart = position + 8;
        const uint32_t contentRoom = fileSize - contentStart;

        if (memcmp(bytes, "fmt ", 4) == 0)
        {
            const uint32_t fmtSize = chunkSize < sizeof(bytes) ? chunkSize : sizeof(bytes);
            if (fmtSize < kMinimumFmtSize || fmtSize > contentRoom ||
                !readAt(contentStart, bytes, fmtSize))
            {
                return false;
            }

            info.format = readLe16(bytes);
            info.channels = readLe16(bytes + 2);
            info.sampleRate = readLe32(bytes + 4);
            info.bitsPerSample = readLe16(bytes + 14);
            if (info.format == kFormatExtensible && fmtSize >= kSubFormatOffset + 2)
            {
                info.format = readLe16(bytes + kSubFormatOffset);
            }
            foundFmt = true;
        }
        else if (memcmp(bytes, "data", 4) == 0)
        {
            info.dataOffset = contentStart;
            info.dataBytes = (chunkSize == 0 || chunkSize > contentRoom) ? contentRoom : chunkSize;
            foundData = true;
        }

        if (chunkSize > contentRoom)
        {
            break;
        }

        position = contentStart + chunkSize;
        if (chunkSize & 1U)
        {
            // Step over the pad byte. If no chunk starts behind it, the file has none.
            uint8_t nextId[4];
            const bool padMissing =
              fileSize - position >= 5 && readAt(position + 1, nextId, 4) && !isChunkId(nextId);
            if (!padMissing)
            {
                position++;
            }
        }

        if (position > fileSize || fileSize - position < 8)
        {
            break;
        }
    }

    return foundFmt && foundData;
}
} // namespace wavChunkScan

#endif /* SOURCE_WAVCHUNKSCAN_H_ */
