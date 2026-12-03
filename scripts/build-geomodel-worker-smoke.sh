#!/bin/bash
# Host-side proof that one InferenceWorker can run both the acoustic model and
# the bundled Geomodel through the same native LiteRT wrapper the app uses.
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
        apt-get install -y -qq build-essential qtbase5-dev pkg-config >/dev/null
        LIB="$(find /host -name libLiteRt.so -type f | head -n1)"
        [ -n "$LIB" ] || { echo "libLiteRt.so not found under /host" >&2; exit 1; }
        MOC="$(find /usr -name moc -type f | grep qt5 | head -n1)"
        [ -n "$MOC" ] || { echo "Qt5 moc not found" >&2; exit 1; }
        "$MOC" -I/app/src /app/src/inferenceworker.h -o /tmp/moc_inferenceworker.cpp
        g++ -std=c++17 -DHAS_LITERT -DLITERT_NO_ABSL -fPIC -O2 -w \
            -I/app/src -I/app/3rdparty/litert/include \
            -I/host/cc/include -I/host/include $(pkg-config --cflags Qt5Core) \
            /app/src/inferenceworker.cpp /app/src/litertbackend.cpp \
            /app/tests/geomodel_worker_smoke.cc /tmp/moc_inferenceworker.cpp \
            -L"$(dirname "$LIB")" -lLiteRt $(pkg-config --libs Qt5Core) \
            -lpthread -ldl -Wl,-rpath,"$(dirname "$LIB")" \
            -o /tmp/geomodel_worker_smoke
        LD_LIBRARY_PATH="$(dirname "$LIB")" /tmp/geomodel_worker_smoke \
            /assets/model.tflite \
            "/app/data/geomodel/BirdNET+_Geomodel_V3.0.4_Global_14K_FP16.tflite" \
            /assets/labels.csv \
            "/app/data/geomodel/BirdNET+_Geomodel_V3.0.4_Global_14K_Labels.txt" \
            /assets/soundscape32.wav
    '
