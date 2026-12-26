#!/bin/bash
# Runs the synth load test in QEMU (qemu-system-arm). Needs `make mini psyn` first.
# Usage: util/synth_load_emu/run.sh [heap bytes]   PATCHES=n limits the patches per engine,
# CLOCK_MHZ=7200 gives it ten times the CPU, to reach the voice and memory limits.
# OUT=dir builds and runs somewhere else.
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${OUT:-$root/util/synth_load_emu/build}
heap=${1:-100000}
cc=${TOOLCHAIN:-arm-none-eabi-}
rm -rf "$out/sd"
mkdir -p "$out/sd"
cp -r "$root/sd-card/System/Synths" "$out/sd/Synths"
cp "$root"/synth/prebuilt/*.psyn "$root"/synth-plugin-sdk/build/*.psyn "$out/sd/Synths/"
if [ -n "$PATCHES" ]; then
    for d in "$out"/sd/Synths/Patches/*/; do
        find "$d" -type f -name '*.patch' | sort | tail -n +$((PATCHES + 1)) | tr '\n' '\0' | xargs -0 -r rm
    done
fi
find "$out/sd/Synths" -type d | while read -r d; do (cd "$d" && ls > index.txt); done
"${cc}g++" -std=c++20 -includecstdint -O2 -Wall -Wextra -Wno-psabi -mcpu=cortex-m7 -mthumb -mfloat-abi=hard \
    -mfpu=fpv5-sp-d16 -mfp16-format=ieee -fno-exceptions -fno-rtti -ffast-math -fsingle-precision-constant \
    -DSYNTH_LOAD_TEST -DFEATURE_SYNTH -DHEAP_BYTES="$heap" -DCLOCK_MHZ="${CLOCK_MHZ:-720}" -Wl,--defsym=HEAP_BYTES="$heap" \
    -I"$root/core/synth" -I"$root/core/libs/Audio" -I"$root/synth/include" -I"$root/synth/config" \
    -I"$root/util/include" -I"$root/util/3rdparty" \
    "$root/util/synth_load_emu/main.cpp" "$root/core/synth/SynthLoadTest.cpp" \
    "$root/core/synth/SynthLoadTestHeap.cpp" \
    "$root/synth/build-IMX-TrackerPlus/libPolySynth.a" \
    -nostartfiles --specs=rdimon.specs -Wl,--gc-sections -T "$root/util/synth_load_emu/emu.ld" -o "$out/emu.elf"
cd "$out"
exec qemu-system-arm -M mps2-an500 -display none -serial none -monitor none \
    -icount shift=0 -semihosting-config enable=on,target=native -kernel emu.elf
