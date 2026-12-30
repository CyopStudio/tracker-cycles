#!/bin/bash
# Compares the DX7 engine with Dexed's msfa: compare.sh <dexed/source/msfa> [bank.syx]
set -e
here=$(cd "$(dirname "$0")" && pwd)
msfa=$(cd "$1" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# msfa without what only the plugin needs
mkdir -p "$out/msfa" "$out/debugger"
cp "$msfa"/*.h "$msfa"/{dx7note,env,exp2,fm_core,fm_op_kernel,freqlut,lfo,pitchenv,sin}.cc "$msfa/porta.cpp" "$out/msfa/"
echo > "$out/debugger/Logger.h"
cat > "$out/msfa/libMTSClient.h" <<'H'
#pragma once
struct MTSClient;
inline bool MTS_HasMaster(MTSClient*) { return false; }
inline double MTS_NoteToFrequency(MTSClient*, int, int) { return 440; }
H
cat > "$out/msfa/tuning.h" <<'H'
#pragma once
#include <memory>
struct TuningState
{
    virtual ~TuningState() = default;
    bool is_standard_tuning() { return true; }
    int midinote_to_logfreq(int note) { return 50857777 + (1 << 24) / 12 * note; }
};
H
g++ -O2 -std=c++20 -w -fwrapv -I"$out/msfa" -o "$out/compare" "$here/compare.cpp" "$out"/msfa/*.cc "$out"/msfa/*.cpp
"$out/compare" "${@:2}"
