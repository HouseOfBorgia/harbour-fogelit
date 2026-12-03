#!/bin/bash
# Host-side proof of the native LiteRT path using the same wrapper the app uses.
# Requires a host libLiteRt.so built from the pinned LiteRT source.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HOST_BUILD="${HOST_BUILD:-/tmp/opencode/litert-host-build}"
ASSETS="${ASSETS:-/home/az/opencode-v3}"

docker run --rm --platform linux/amd64 \
    -v "$ROOT:/app" \
    -v "$HOST_BUILD:/host" \
    -v "$ASSETS:/assets" \
    -w /app \
    ubuntu:24.04 bash -lc '
        set -e
        export DEBIAN_FRONTEND=noninteractive
        apt-get update -qq
        apt-get install -y -qq build-essential >/dev/null
        LIB="$(find /host -name libLiteRt.so -type f | head -n1)"
        [ -n "$LIB" ] || { echo "libLiteRt.so not found under /host" >&2; exit 1; }
        g++ -std=c++17 -DLITERT_NO_ABSL -O2 \
            -I/app/3rdparty/litert/include -I/host/include \
            -c /app/src/litertbackend.cpp -o /tmp/litertbackend.o
        g++ -std=c++17 -DLITERT_NO_ABSL -O2 \
            -I/app/3rdparty/litert/include -I/host/include -I/app/src \
            /tmp/litertbackend.o /app/tests/litert_smoke.cc \
            -L"$(dirname "$LIB")" -lLiteRt \
            -Wl,-rpath,"$(dirname "$LIB")" -o /tmp/litert_smoke
        LD_LIBRARY_PATH="$(dirname "$LIB")" /tmp/litert_smoke \
            /assets/model.tflite /assets/labels.csv /assets/soundscape32.wav
    '
