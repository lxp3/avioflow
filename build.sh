#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")"
build_dir="${BUILD_DIR:-build}"
args=()
if [[ -n "${FFMPEG_ROOT:-}" ]]; then
    args+=("-DFFMPEG_ROOT=$FFMPEG_ROOT")
fi
cmake -S . -B "$build_dir" -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_SHARED_LIBS=ON -DAVIOFLOW_BUILD_TOOLS=ON \
    -DAVIOFLOW_BUILD_EXAMPLES=ON -DAVIOFLOW_BUILD_TESTS=ON "${args[@]}" "$@"
cmake --build "$build_dir" --config Release --parallel
ctest --test-dir "$build_dir" -C Release --output-on-failure
