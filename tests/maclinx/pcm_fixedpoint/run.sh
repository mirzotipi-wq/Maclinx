#!/usr/bin/env bash
set -euo pipefail
repo=$(cd "$(dirname "$0")/../../.." && pwd)
out=${1:?provide an output directory outside the source tree}
mkdir -p "$out"
"${CXX:-c++}" -std=c++14 -Wno-multichar -Wno-nullability-completeness \
    -D_Nonnull= -D_Nullable= -D_Null_unspecified= \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -I"$repo/tests/maclinx/pcm_fixedpoint/host_shim" \
    -I"$repo/tests/maclinx/audiounit/host_shim" \
    -I"$repo/src/CoreAudio/include" -I"$repo/src/CoreAudio/include/AudioToolbox" \
    -I"$repo/src/CoreAudio/AudioToolbox" \
    "$repo/tests/maclinx/pcm_fixedpoint/contracts.cpp" \
    "$repo/src/CoreAudio/AudioToolbox/PCMConverter.cpp" -o "$out/pcm_fixedpoint"
"$out/pcm_fixedpoint"
