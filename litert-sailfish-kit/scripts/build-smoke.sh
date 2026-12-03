#!/bin/bash
# Host-side proof of the reusable LiteRT kit using the same wrapper scripts.
set -euo pipefail

KIT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HOST_BUILD="${HOST_BUILD:-/tmp/opencode/litert-host-build}"
ASSETS="${ASSETS:-/home/az/opencode-v3}"

docker run --rm --platform linux/amd64 \
    -v "$KIT:/kit" \
    -v "$HOST_BUILD:/host" \
    -v "$ASSETS:/assets" \
    -w /kit \
    ubuntu:24.04 bash -lc '
        set -e
        export DEBIAN_FRONTEND=noninteractive
        apt-get update -qq
        apt-get install -y -qq build-essential >/dev/null
        LIB="$(find /host -name libLiteRt.so -type f | head -n1)"
        [ -n "$LIB" ] || { echo "libLiteRt.so not found under /host" >&2; exit 1; }
        g++ -std=c++17 -DLITERT_NO_ABSL -O2 \
            -I/kit/src -I/kit/include -I/host/include \
            /kit/src/litert_runtime.cpp /kit/tests/smoke.cc \
            -L"$(dirname "$LIB")" -lLiteRt \
            -Wl,-rpath,"$(dirname "$LIB")" \
            -o /tmp/litert_kit_smoke
        LD_LIBRARY_PATH="$(dirname "$LIB")" /tmp/litert_kit_smoke \
            /assets/model.tflite /assets/labels.csv /assets/soundscape32.wav

        if [ -f /assets/geomodel_fp16.tflite ]; then
            g++ -std=c++17 -DLITERT_NO_ABSL -O2 \
                -I/kit/src -I/kit/include -I/host/include \
                /kit/src/litert_runtime.cpp /kit/tests/geomodel_smoke.cc \
                -L"$(dirname "$LIB")" -lLiteRt \
                -Wl,-rpath,"$(dirname "$LIB")" \
                -o /tmp/litert_kit_geomodel_smoke
            LD_LIBRARY_PATH="$(dirname "$LIB")" /tmp/litert_kit_geomodel_smoke \
                /assets/geomodel_fp16.tflite
        else
            echo "SKIP geomodel custom-op smoke: /assets/geomodel_fp16.tflite not found"
        fi
    '
