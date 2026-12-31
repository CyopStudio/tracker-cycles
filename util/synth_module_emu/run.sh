#!/bin/bash
# Plays the synth module in QEMU (qemu-system-arm), with the real host and plugins. Build first:
#   make synths; make psyn
# Usage: util/synth_module_emu/run.sh
# TESTS=12 runs only some: C (print the CC numbers), 1 engines, 2 controls, 3 stress, 4 settings,
# 5 sends and the patch editor's calls, 6 what the screen shows,
# 7 loudness, 8 mute and solo, 9 setups, A the CP303, B the piano, D the CX7.
# EXTRA=DRMS.psyn also puts this engine on the card, for one that isn't in the repository.
# OUT=dir builds and runs somewhere else, so that several can run at once.
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${OUT:-$root/util/synth_module_emu/build}
heap=${HEAP:-100000}
cc=${TOOLCHAIN:-arm-none-eabi-}
rm -rf "$out/sd"
mkdir -p "$out/sd/A"
cp -r "$root/sd-card/System/Synths" "$out/sd/Synths"
cp "$root"/synth/prebuilt/*.psyn "$root"/synth-plugin-sdk/build/*.psyn "$out/sd/Synths/"
[ -z "$EXTRA" ] || cp "$EXTRA" "$out/sd/Synths/"
find "$out/sd/Synths" -type d | while read -r d; do (cd "$d" && ls > index.txt); done
"${cc}g++" -std=c++20 -includecstdint -O2 -Wall -Wextra -Wno-psabi -mcpu=cortex-m7 -mthumb -mfloat-abi=hard \
    -mfpu=fpv5-sp-d16 -mfp16-format=ieee -fno-exceptions -fno-rtti -ffast-math -fsingle-precision-constant \
    -DSYNTH_MODULE -DFEATURE_SYNTH -DHEAP_BYTES="$heap" -DTESTS="\"${TESTS:-123456789ABD}\"" -DCLOCK_MHZ=720 \
    -Wl,--defsym=HEAP_BYTES="$heap" -u _printf_float \
    -I"$root/core/synth" -I"$root/synth/include" -I"$root/synth/config" \
    -I"$root/util/include" -I"$root/util/3rdparty" \
    "$root/util/synth_module_emu/main.cpp" "$root/core/synth/SynthModule.cpp" \
    "$root/core/synth/SynthModuleHeap.cpp" "$root/core/synth/SynthModuleView.cpp" \
    "$root/synth/build-IMX-TrackerPlus/libPolySynth.a" \
    -nostartfiles --specs=rdimon.specs -Wl,--gc-sections -T "$root/util/synth_module_emu/emu.ld" -o "$out/emu.elf"
cd "$out"
exec qemu-system-arm -M mps2-an500 -display none -serial none -monitor none \
    -icount shift=0 -semihosting-config enable=on,target=native -kernel emu.elf
