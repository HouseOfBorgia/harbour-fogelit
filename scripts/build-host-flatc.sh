#!/bin/bash
# Build the x86_64 flatc needed by TFLite while cross-compiling.
# The Sailfish SDK build shell only has the aarch64 compiler, so host tools
# must be produced in Docker and handed to CMake via TFLITE_HOST_TOOLS_DIR.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEPS="${DEPS:-$ROOT/.litert-deps}"
HOST_TOOLS="${HOST_TOOLS:-$ROOT/.litert-host-tools}"

docker run --rm \
    -v "$ROOT:/app" \
    -w /app \
    -e DEPS=/app/.litert-deps \
    -e HOST_TOOLS=/app/.litert-host-tools \
    ubuntu:24.04 bash -lc '
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq build-essential python3 python3-pip >/dev/null
python3 -m pip install --break-system-packages -q cmake==3.31.10
cmake -S "$DEPS/flatbuffers" -B "$HOST_TOOLS/build" \
    -DCMAKE_BUILD_TYPE=Release \
    -DFLATBUFFERS_BUILD_TESTS=OFF \
    -DFLATBUFFERS_BUILD_FLATLIB=ON \
    -DFLATBUFFERS_BUILD_FLATC=ON \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 >/dev/null
cmake --build "$HOST_TOOLS/build" --target flatc -j$(nproc) >/dev/null
mkdir -p "$HOST_TOOLS/bin"
cp "$HOST_TOOLS/build/flatc" "$HOST_TOOLS/bin/flatc"
readelf -h "$HOST_TOOLS/bin/flatc" | grep -E "Class:|Machine:"
'

echo "OK: $HOST_TOOLS/bin/flatc"
