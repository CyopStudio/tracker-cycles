#include "Inflate.h"

#include <string.h>

// Small rather than fast: codes are read bit by bit, so there are no lookup
// tables to build. It runs once per font at start-up.
namespace
{
constexpr int kMaxBits = 15;

struct Reader
{
    const uint8_t* data;
    int size;
    int at = 0; // in bits
    bool bad = false;

    int bit()
    {
        if (at >= size * 8)
        {
            bad = true;
            return 0;
        }
        const int b = (data[at >> 3] >> (at & 7)) & 1;
        at++;
        return b;
    }

    int bits(int n)
    {
        int v = 0;
        for (int i = 0; i < n; i++)
            v |= bit() << i;
        return v;
    }
};

// A canonical Huffman code: how many codes each length has, and the symbols in
// the order of their codes.
struct Codes
{
    uint16_t count[kMaxBits + 1];
    uint16_t symbol[288];

    void build(const uint8_t* lengths, int n)
    {
        uint16_t start[kMaxBits + 2] = {};
        memset(count, 0, sizeof(count));
        for (int i = 0; i < n; i++)
            count[lengths[i]]++;
        count[0] = 0;
        for (int l = 1; l <= kMaxBits; l++)
            start[l + 1] = start[l] + count[l];
        for (int i = 0; i < n; i++)
            if (lengths[i])
                symbol[start[lengths[i]]++] = (uint16_t)i;
    }

    int read(Reader& r) const
    {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l <= kMaxBits; l++)
        {
            code |= r.bit();
            if (r.bad)
                return -1;
            if (code - first < count[l])
                return symbol[index + code - first];
            index += count[l];
            first = (first + count[l]) << 1;
            code <<= 1;
        }
        r.bad = true;
        return -1;
    }
};
} // namespace

int inflateData(const uint8_t* packed, int size, uint8_t* out, int max)
{
    // lengths 3 .. 258 and distances 1 .. 32768: the first value of each code
    // and its extra bits
    static const uint16_t lengthBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                            31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t lengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                            2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

    Reader r = {packed, size};
    Codes literals, distances; // ~1.2 KB of stack
    uint8_t lengths[288 + 32];
    int n = 0;
    bool last = false;

    while (!last)
    {
        last = r.bit();
        const int type = r.bits(2);
        if (r.bad)
            return -1;
        if (type == 0) // stored
        {
            r.at = (r.at + 7) & ~7;
            const int len = r.bits(16);
            r.bits(16);
            for (int i = 0; i < len; i++)
            {
                if (r.bad || n >= max)
                    return -1;
                out[n++] = (uint8_t)r.bits(8);
            }
            continue;
        }
        if (type == 1) // the fixed codes
        {
            memset(lengths, 8, 144);
            memset(lengths + 144, 9, 112);
            memset(lengths + 256, 7, 24);
            memset(lengths + 280, 8, 8);
            literals.build(lengths, 288);
            memset(lengths, 5, 30);
            distances.build(lengths, 30);
        }
        else if (type == 2)
        {
            const int nl = r.bits(5) + 257, nd = r.bits(5) + 1, nc = r.bits(4) + 4;
            memset(lengths, 0, 19);
            for (int i = 0; i < nc; i++)
                lengths[order[i]] = (uint8_t)r.bits(3);
            literals.build(lengths, 19);
            for (int i = 0; i < nl + nd;)
            {
                const int s = literals.read(r);
                if (s < 0)
                    return -1;
                if (s < 16)
                {
                    lengths[i++] = (uint8_t)s;
                    continue;
                }
                if (s == 16 && i == 0)
                    return -1;
                const uint8_t v = s == 16 ? lengths[i - 1] : 0;
                int k = s == 16 ? 3 + r.bits(2) : s == 17 ? 3 + r.bits(3) : 11 + r.bits(7);
                if (i + k > nl + nd)
                    return -1;
                while (k--)
                    lengths[i++] = v;
            }
            literals.build(lengths, nl);
            distances.build(lengths + nl, nd);
        }
        else
        {
            return -1;
        }

        for (;;)
        {
            int s = literals.read(r);
            if (s < 0)
                return -1;
            if (s == 256)
                break;
            if (s < 256)
            {
                if (n >= max)
                    return -1;
                out[n++] = (uint8_t)s;
                continue;
            }
            s -= 257;
            if (s >= 29)
                return -1;
            const int len = lengthBase[s] + r.bits(lengthExtra[s]);
            const int d = distances.read(r);
            if (d < 0 || d >= 30)
                return -1;
            const int extra = d < 4 ? 0 : d / 2 - 1;
            const int from = n - ((d < 4 ? d + 1 : ((2 + (d & 1)) << extra) + 1) + r.bits(extra));
            if (r.bad || from < 0 || n + len > max)
                return -1;
            for (int i = 0; i < len; i++, n++)
                out[n] = out[from + i];
        }
    }
    return r.bad ? -1 : n;
}
