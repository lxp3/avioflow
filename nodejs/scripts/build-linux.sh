#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/../.."
arch="$(uname -m)"
args=()
if [[ -n "${FFMPEG_ROOT:-}" ]]; then
    args+=(-v "$FFMPEG_ROOT:/sdk:ro" -e SDK=/sdk)
fi
docker run --rm -v "$PWD:/source:ro" -v "$PWD/build-nodejs-linux:/build" \
  "${args[@]}" "quay.io/pypa/manylinux_2_28_${arch}" bash -ec '
    cmake -S /source -B /build -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_JS_INC=/source/nodejs/node_modules/node-api-headers/include \
      -DFFMPEG_ROOT="${SDK:-}" -DAVIOFLOW_ENABLE_NODE_JS=ON -DAVIOFLOW_BUILD_TESTS=OFF
    cmake --build /build --parallel 8 --target avioflow_node
    bash /source/scripts/check_glibc_version.sh /build/bin/avioflow.node
    if nm -Du /build/bin/avioflow.node | grep -E "_ZN(2v8|4node)"; then
      exit 1
    fi
    ldd /build/bin/avioflow.node
'
mkdir -p build-nodejs/bin
cp build-nodejs-linux/bin/avioflow.node build-nodejs/bin/avioflow.node
