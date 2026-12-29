#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
args=()
if [[ -n "${FFMPEG_ROOT:-}" ]]; then
    args+=(-v "$FFMPEG_ROOT:/sdk:ro" -e SDK=/sdk)
fi
docker run --rm -v "$PWD:/source:ro" -v "$PWD/build-java-linux:/build" \
    -v "$JAVA_HOME/include:/jdk/include:ro" -e JAVA_HOME=/jdk \
    "${args[@]}" "quay.io/pypa/manylinux_2_28_$(uname -m)" bash -ec '
    cmake -S /source -B /build -DCMAKE_BUILD_TYPE=Release \
        -DFFMPEG_ROOT="${SDK:-}" -DAVIOFLOW_ENABLE_JAVA=ON \
        -DBUILD_SHARED_LIBS=OFF -DAVIOFLOW_BUILD_TESTS=OFF
    cmake --build /build --parallel 8 --target avioflow_jni
    bash /source/scripts/check_glibc_version.sh /build/bin/libavioflow_jni.so
'
