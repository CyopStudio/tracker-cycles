#!/bin/bash
# Checks the synth screen (core/interface/instrumentEditor/SynthScreen.cpp) without a Tracker: its
# code in QEMU (qemu-system-arm) with the real synth engines, and its pictures (.ppm) on this
# computer. Build first:
#   make mini; make psyn
# Usage: util/synth_screen/run.sh [output folder]
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${1:-$root/build/synth_screen}
here=$root/util/synth_screen
cc=${TOOLCHAIN:-arm-none-eabi-}
libs=$root/core/libs
fonts=$(dirname "$(find "$libs" "$root/core" -name RobotoMono-Bold_17_L4.h | head -1)")
include=(-I"$here" -I"$root/core/synth" -I"$root/core/source" -I"$root/core/include" -I"$root/synth/include"
    -I"$root/synth/config" -I"$root/util/include" -I"$root/util/3rdparty")
mkdir -p "$out"
rm -rf "$out/sd"
mkdir "$out/sd"
cp -r "$root/sd-card/System/Synths" "$out/sd/Synths"
cp "$root"/synth/prebuilt/*.psyn "$root"/synth-plugin-sdk/build/*.psyn "$out/sd/Synths/"
find "$out/sd/Synths" -type d | while read -r d; do (cd "$d" && ls > index.txt); done

"${cc}g++" -std=c++20 -includecstdint -O2 -Wall -Wextra -Wno-psabi -mcpu=cortex-m7 -mthumb \
    -mfloat-abi=hard -mfpu=fpv5-sp-d16 -mfp16-format=ieee -fno-exceptions -fno-rtti -ffast-math \
    -fsingle-precision-constant -DFEATURE_SYNTH -DPLATFORM_IMX "${include[@]}" -DHEAP_BYTES=2000000 \
    -Wl,--defsym=HEAP_BYTES=2000000 -u _printf_float "$here/emulator.cpp" \
    "$root/core/synth/SynthPatchView.cpp" "$root/core/synth/SynthScope.cpp" \
    "$root/synth/build-IMX-TrackerPlus/libPolySynth.a" \
    -nostartfiles --specs=rdimon.specs -Wl,--gc-sections -T "$here/emu.ld" -o "$out/emulator.elf" &
"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -DFEATURE_SYNTH -DPLATFORM_IMX "${include[@]}" \
    -I"$root/core/interface/instrumentEditor" -I"$libs" -I"$libs/FT812" -I"$libs/NewDisplay" -I"$fonts" \
    "$here/pictures.cpp" "$root/core/interface/instrumentEditor/synthScreenDraw.cpp" \
    "$root/core/source/Themes.cpp" "$libs/FT812/DisplayList.cpp" "$libs/NewDisplay/CompressionRLE.cpp" \
    "$fonts"/RobotoMono-*.c* -o "$out/pictures"
wait $!
cd "$out"
qemu-system-arm -M mps2-an500 -display none -serial none -monitor none \
    -icount shift=0 -semihosting-config enable=on,target=native -kernel emulator.elf
./pictures . .
