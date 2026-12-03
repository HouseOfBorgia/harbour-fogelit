#!/bin/bash
# Build the x86_64 libLiteRt.so used by tests/litert_smoke.cc.
# This is never shipped in the RPM; it only validates the native wrapper.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LITERT_SRC="${LITERT_SRC:-$ROOT/.litert-src}"
DEPS="${DEPS:-$ROOT/.litert-deps}"
BUILD_DIR="${BUILD_DIR:-/tmp/opencode/litert-host-build}"
EXPECTED_LITERT=d30595a09f74b4c4c4f669eafeb26928a92deb5a
EXPECTED_TF_SUBMODULE=2adc36c677a558b93a454705059baac2b0cdf5a3
EXPECTED_TF_CMAKE=a344c313f75bbe28d00abe63f5d49cd6f233b6d0

echo "== verifying pinned sources =="
[ "$(git -C "$LITERT_SRC" rev-parse HEAD)" = "$EXPECTED_LITERT" ] || {
    echo "LiteRT source is not at $EXPECTED_LITERT" >&2; exit 1; }

TF_SUBMODULE="$LITERT_SRC/third_party/tensorflow"
if [ ! -f "$TF_SUBMODULE/.git" ]; then
    echo "gitdir: $LITERT_SRC/.git/modules/third_party/tensorflow" > "$TF_SUBMODULE/.git"
fi
[ "$(git -C "$TF_SUBMODULE" rev-parse HEAD)" = "$EXPECTED_TF_SUBMODULE" ] || {
    echo "TensorFlow submodule is not at $EXPECTED_TF_SUBMODULE" >&2; exit 1; }

# The TFLite source vendored by LiteRT needs a newer TensorFlow tree than the
# Git submodule. CMake and the generated header patches use this pinned copy.
TF="$DEPS/tensorflow-cmake"
[ -d "$TF" ] || { echo "missing TensorFlow CMake source: $TF" >&2; exit 1; }
[ "$(git -C "$TF" rev-parse HEAD)" = "$EXPECTED_TF_CMAKE" ] || {
    echo "TensorFlow CMake source is not at $EXPECTED_TF_CMAKE" >&2; exit 1; }

[ -d "$DEPS/opencl_headers/CL" ] || {
    echo "missing OpenCL-Headers source: $DEPS/opencl_headers" >&2
    echo "run scripts/fetch-litert-deps.sh first" >&2
    exit 1; }

# TFLite builds its own `flatc` from the FlatBuffers pin inside BUILD_DIR. A
# cache from the previous 24.x pin generates incompatible schema headers, so
# discard it (with Docker, because the build files are root-owned).
flatc_is_25() {
    [ -x "$1" ] && "$1" --version 2>/dev/null | grep -q '^flatc version 25\.9\.23$'
}
if [ -e "$BUILD_DIR" ] && ! flatc_is_25 "$BUILD_DIR/flatbuffers-flatc/bin/flatc"; then
    echo "== removing stale host build (FlatBuffers flatc pin mismatch) =="
    docker run --rm -v "$BUILD_DIR:/build" ubuntu:24.04 rm -rf /build
fi

# LiteRT's generated schema requires FlatBuffers 25.9.23, while the pinned
# TensorFlow submodule has generated headers that assert 24.3.25. The 24.x
# generated code works with the 25.x runtime, so relax those assertions to
# accept either pinned version. This is applied to the source checkout only.
python3 - "$TF" <<'PY'
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
old = """static_assert(FLATBUFFERS_VERSION_MAJOR == 24 &&
              FLATBUFFERS_VERSION_MINOR == 3 &&
              FLATBUFFERS_VERSION_REVISION == 25,
             "Non-compatible flatbuffers version included");"""
new = """static_assert((FLATBUFFERS_VERSION_MAJOR == 24 &&
               FLATBUFFERS_VERSION_MINOR == 3 &&
               FLATBUFFERS_VERSION_REVISION == 25) ||
              (FLATBUFFERS_VERSION_MAJOR == 25 &&
               FLATBUFFERS_VERSION_MINOR == 9 &&
               FLATBUFFERS_VERSION_REVISION == 23),
              "Non-compatible flatbuffers version included");"""
patched = 0
for path in root.rglob("*_generated.h"):
    text = path.read_text(encoding="utf-8", errors="surrogateescape")
    if old in text:
        path.write_text(text.replace(old, new), encoding="utf-8", errors="surrogateescape")
        patched += 1
print(f"patched {patched} TensorFlow generated FlatBuffers headers")
PY

# LiteRT v2.3.2 calls absl::MutexLock with a mutex reference in a few CPU-only
# files, but the pinned Abseil LTS accepts a pointer. Normalize those calls.
python3 - "$LITERT_SRC" <<'PY'
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
files = [
    "litert/c/litert_environment.cc",
    "litert/c/litert_compiled_model.cc",
    "litert/runtime/open_cl_memory.cc",
]
replacements = {
    "absl::MutexLock lock(environment_create_mutex);":
        "absl::MutexLock lock(&environment_create_mutex);",
    "absl::MutexLock lock(compiled_model_create_mutex);":
        "absl::MutexLock lock(&compiled_model_create_mutex);",
    "absl::MutexLock lock(mutex_);":
        "absl::MutexLock lock(&mutex_);",
}
patched = 0
for rel in files:
    path = root / rel
    text = path.read_text(encoding="utf-8", errors="surrogateescape")
    for old, new in replacements.items():
        if old in text:
            text = text.replace(old, new)
            patched += 1
    path.write_text(text, encoding="utf-8", errors="surrogateescape")
print(f"patched {patched} LiteRT MutexLock calls")
PY

python3 - "$LITERT_SRC/litert/vendors/CMakeLists.txt" <<'PY'
import sys
path = sys.argv[1]
text = open(path, encoding="utf-8").read()
patches = {
    "if(NOT NEUROPILOT_HEADERS_DIR)\n":
        "if(NOT NEUROPILOT_HEADERS_DIR AND NOT LITERT_DISABLE_VENDOR_AUTODETECT)\n",
    "if(HAVE_MEDIATEK_NEURON_HDR)\n":
        "if(HAVE_MEDIATEK_NEURON_HDR AND NOT LITERT_DISABLE_VENDOR_AUTODETECT)\n",
    "if(NOT QAIRT_HEADERS_DIR)\n":
        "if(NOT QAIRT_HEADERS_DIR AND NOT LITERT_DISABLE_VENDOR_AUTODETECT)\n",
    "if(QAIRT_HEADERS_DIR AND NOT LITERT_ENABLE_QUALCOMM)\n":
        "if(QAIRT_HEADERS_DIR AND NOT LITERT_ENABLE_QUALCOMM AND NOT LITERT_DISABLE_VENDOR_AUTODETECT)\n",
    "if(NOT LITECORE_HEADERS_DIR)\n":
        "if(NOT LITECORE_HEADERS_DIR AND NOT LITERT_DISABLE_VENDOR_AUTODETECT)\n",
    "if(LITECORE_HEADERS_DIR AND NOT LITERT_ENABLE_SAMSUNG)\n":
        "if(LITECORE_HEADERS_DIR AND NOT LITERT_ENABLE_SAMSUNG AND NOT LITERT_DISABLE_VENDOR_AUTODETECT)\n",
}
for old, new in patches.items():
    if new not in text:
        text = text.replace(old, new)
open(path, "w", encoding="utf-8").write(text)
PY

docker run --rm \
    -v "$ROOT:/app" \
    -v "$BUILD_DIR:/build" \
    -w /app \
    ubuntu:24.04 bash -lc '
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq build-essential git python3 python3-pip ca-certificates >/dev/null
python3 -m pip install --break-system-packages -q cmake==3.31.10
# The LiteRT CMake looks for OpenCL headers at this build-directory path, even
# when GPU support is disabled. Use the pinned source instead of system headers.
mkdir -p /build/opencl_headers
cp -a /app/.litert-deps/opencl_headers/CL /build/opencl_headers/
# The OpenCL runtime objects also include fp16.h. LiteRT looks for it at this
# build-directory path even though the source directory is supplied to CMake.
mkdir -p /build/FP16-source/include
cp -a /app/.litert-deps/FP16/include/. /build/FP16-source/include/
cmake -S /app/.litert-src/litert -B /build \
    -DCMAKE_BUILD_TYPE=Release \
    -DTFLITE_SOURCE_DIR=/app/.litert-src/tflite \
    -DTENSORFLOW_SOURCE_DIR=/app/.litert-deps/tensorflow-cmake \
    -DLITERT_DISABLE_VENDOR_AUTODETECT=ON \
    -DLITERT_BUILD_TESTS=OFF \
    -DLITERT_ENABLE_GPU=OFF -DLITERT_ENABLE_NPU=OFF \
    -DLITERT_ENABLE_QUALCOMM=OFF -DLITERT_ENABLE_SAMSUNG=OFF -DLITERT_ENABLE_BROADCOM=OFF \
    -DTFLITE_ENABLE_GPU=OFF -DTFLITE_ENABLE_XNNPACK=ON -DLITERT_DISABLE_KLEIDIAI=ON \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DCMAKE_SHARED_LINKER_FLAGS_RELEASE=-Wl,--gc-sections \
    -DCPUINFO_SOURCE_DIR=/app/.litert-deps/cpuinfo \
    -DFP16_SOURCE_DIR=/app/.litert-deps/FP16 \
    -DFXDIV_SOURCE_DIR=/app/.litert-deps/FXdiv \
    -DPSIMD_SOURCE_DIR=/app/.litert-deps/psimd \
    -DPTHREADPOOL_SOURCE_DIR=/app/.litert-deps/pthreadpool \
    "-DFETCHCONTENT_SOURCE_DIR_ABSEIL-CPP=/app/.litert-deps/abseil-cpp" \
    -DFETCHCONTENT_SOURCE_DIR_CPUINFO=/app/.litert-deps/cpuinfo \
    -DFETCHCONTENT_SOURCE_DIR_EIGEN=/app/.litert-deps/eigen \
    -DFETCHCONTENT_SOURCE_DIR_FARMHASH=/app/.litert-deps/farmhash \
    -DFETCHCONTENT_SOURCE_DIR_FFT2D=/app/.litert-deps/fft2d \
    -DFETCHCONTENT_SOURCE_DIR_FLATBUFFERS=/app/.litert-deps/flatbuffers \
    -DFETCHCONTENT_SOURCE_DIR_GEMMLOWP=/app/.litert-deps/gemmlowp \
    -DFETCHCONTENT_SOURCE_DIR_ML_DTYPES=/app/.litert-deps/ml_dtypes \
    -DFETCHCONTENT_SOURCE_DIR_NEON2SSE=/app/.litert-deps/neon2sse \
    -DFETCHCONTENT_SOURCE_DIR_PROTOBUF=/app/.litert-deps/protobuf \
    -DFETCHCONTENT_SOURCE_DIR_RUY=/app/.litert-deps/ruy \
    -DFETCHCONTENT_SOURCE_DIR_SAFEINT=/app/.litert-deps/safeint \
    -DFETCHCONTENT_SOURCE_DIR_XNNPACK=/app/.litert-deps/xnnpack
cmake --build /build --target litert_runtime_c_api_shared_lib -j$(nproc)
find /build -name libLiteRt.so -type f -print
'
