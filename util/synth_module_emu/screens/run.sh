#!/bin/bash
# Pictures (.ppm) of the synth module's screens in $OUT/screens, from what the emulator found.
# First: TESTS=6 util/synth_module_emu/run.sh
set -e
root=$(cd "$(dirname "$0")/../../.." && pwd)
out=${OUT:-$root/util/synth_module_emu/build}
libs=$root/core/libs
mkdir -p "$out/screens"
fonts=$(dirname "$(find "$libs" "$root/core" -name RobotoMono-Bold_17_L4.h | head -1)")
"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -DSYNTH_MODULE -DFEATURE_SYNTH -DTRACKER_MINI \
    -I"$root/core/synth" -I"$root/synth/include" -I"$root/synth/config" -I"$root/util/include" \
    -I"$root/util/3rdparty" -I"$root/core/source" -I"$root/core/interface/synthModule" \
    -I"$libs" -I"$libs/FT812" -I"$libs/NewDisplay" -I"$fonts" \
    "$root/util/synth_module_emu/screens/main.cpp" \
    "$root/core/interface/synthModule/synthModuleDraw.cpp" "$root/core/source/Themes.cpp" \
    "$libs/FT812/DisplayList.cpp" "$libs/NewDisplay/CompressionRLE.cpp" "$fonts"/RobotoMono-*.c* \
    -o "$out/screens/draw"
"$out/screens/draw" "$out" "$out/screens"
