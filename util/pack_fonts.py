#!/usr/bin/env python3
"""Packs the firmware's fonts (core/libs/fonts/*.cpp) as raw deflate data.

The input is a font in CE's run-length form ({ value, count } pairs, made from
fnt_cvt's output); core/libs/NewDisplay/Inflate.cpp unpacks the result. The
five fonts take 14 KB of flash this way instead of 36 KB.

Usage: util/pack_fonts.py core/libs/fonts/NAME.cpp ...   (rewrites them)
"""
import re
import sys
import zlib

for path in sys.argv[1:]:
    text = open(path).read()
    m = re.search(r"const CompressedData (\w+)_compressed\[\d+\] = \{(.*)\};", text, re.S)
    if not m:
        print(path, "is not in the run-length form")
        continue
    v = [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\d+", m[2])]
    raw = b"".join(bytes([a]) * n for a, n in zip(v[::2], v[1::2]))
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    data = c.compress(raw) + c.flush()
    assert zlib.decompress(data, -15) == raw
    lines = [", ".join("%d" % b for b in data[i:i + 24]) for i in range(0, len(data), 24)]
    head = path.split("/")[-1].replace(".cpp", ".h")
    with open(path, "w") as f:
        f.write('#include "%s"\n\n// Made by util/pack_fonts.py: %d bytes unpacked.\n' % (head, len(raw)))
        f.write("const uint8_t %s_packed[%d] = {\n    %s,\n};\n" % (m[1], len(data), ",\n    ".join(lines)))
    hp = path.replace(".cpp", ".h")
    h = open(hp, encoding="utf-8").read()
    h = re.sub(r"extern const CompressedData \w+\[\d+\];", "extern const uint8_t %s_packed[%d];" % (m[1], len(data)), h)
    h = h.replace('#include "NewDisplay/CompressionRLE.h"', "#include <stdint.h>")
    open(hp, "w", encoding="utf-8").write(h)
    print(path, len(raw), "->", len(data))
