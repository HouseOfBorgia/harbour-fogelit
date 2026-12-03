#!/bin/bash
# Rebuild the Sailfish OS aarch64 LiteRT artifact for the reusable kit.
# Prerequisites: Sailfish SDK aarch64 target installed and a pinned LiteRT
# source checkout at $LITERT_SRC (default below).  Run from anywhere.
set -euo pipefail

KIT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SOURCE_ROOT="$KIT_ROOT"
if [ ! -d "$SOURCE_ROOT/.litert-src" ] && [ -d "$KIT_ROOT/../.litert-src" ]; then
    SOURCE_ROOT="$(cd "$KIT_ROOT/.." && pwd)"
fi
# The SDK build shell only mounts the project directory, so the source checkout
# must live inside it (copy your pinned clone to .litert-src).
LITERT_SRC="${LITERT_SRC:-$SOURCE_ROOT/.litert-src}"
# Pre-fetched dependency source trees. The SDK build shell has no git and limited
# network access, so all FetchContent dependencies are supplied locally.
DEPS="${DEPS:-$SOURCE_ROOT/.litert-deps}"
# flatc must be an x86_64 executable that CMake can run while cross-building.
HOST_TOOLS="${HOST_TOOLS:-$KIT_ROOT/.litert-host-tools}"
BUILD_DIR="${BUILD_DIR:-$KIT_ROOT/.litert-build/aarch64}"
TARGET="${SFDK_TARGET:-SailfishOS-5.1.0.11-aarch64.default}"
ARTIFACTS="${ARTIFACTS:-$KIT_ROOT/artifacts/aarch64}"
GENERATED_INCLUDE="${GENERATED_INCLUDE:-$KIT_ROOT/include/litert/build_common}"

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

# LiteRT's CMake expects this schema at the old TFLite path. The pinned TF
# checkout keeps it under compiler/mlir/lite/schema instead.
SCHEMA_DST="$TF/tensorflow/lite/converter/schema/schema.fbs"
mkdir -p "$(dirname "$SCHEMA_DST")"
cp "$TF/tensorflow/compiler/mlir/lite/schema/schema.fbs" "$SCHEMA_DST"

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

# The tensor/ examples subdirectory unconditionally pulls SentencePiece +
# protobuf into the same binary dir TFLite uses and breaks configuration. It
# is not part of the runtime we ship, so disable it for this source copy.
TENSOR_CMAKE="$LITERT_SRC/tensor/CMakeLists.txt"
if [ -f "$TENSOR_CMAKE" ]; then
    mv "$TENSOR_CMAKE" "$TENSOR_CMAKE.disabled"
fi

# Vendor headers are auto-downloaded and then force their dispatch backends ON,
# even when the corresponding LITERT_ENABLE_* option is OFF. Add a guard so a
# CPU-only build stays CPU-only and needs no Qualcomm/Samsung SDK downloads.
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

VENDORS_CMAKE="$LITERT_SRC/litert/vendors/CMakeLists.txt"
python3 - "$VENDORS_CMAKE" <<'PY'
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

[ -x "$HOST_TOOLS/bin/flatc" ] || {
    echo "missing host flatc: $HOST_TOOLS/bin/flatc" >&2
    echo "build it in Docker from $DEPS/flatbuffers" >&2
    exit 1;
}

# TFLite's Eigen module rewrites files inside the dependency source tree.
# The host build may have created them as root, so normalize permissions before
# running CMake inside the SDK shell.
chmod -R a+rwX "$DEPS"

for dep in abseil-cpp cpuinfo eigen farmhash fft2d flatbuffers gemmlowp \
           ml_dtypes neon2sse ruy safeint xnnpack FP16 FXdiv pthreadpool \
           psimd protobuf tensorflow-cmake opencl_headers; do
    [ -d "$DEPS/$dep" ] || { echo "missing dependency source: $DEPS/$dep" >&2; exit 1; }
done

mkdir -p "$BUILD_DIR"
# LiteRT's CMake looks for OpenCL headers at this build-directory path, even
# when GPU support is disabled. Supply the pinned headers to the SDK build.
mkdir -p "$BUILD_DIR/opencl_headers"
cp -a "$DEPS/opencl_headers/CL" "$BUILD_DIR/opencl_headers/"
# The OpenCL runtime objects also include fp16.h. LiteRT looks for it at this
# build-directory path even though the source directory is supplied to CMake.
mkdir -p "$BUILD_DIR/FP16-source/include"
cp -a "$DEPS/FP16/include/." "$BUILD_DIR/FP16-source/include/"

configure() {
    local flatc_dir="$1"
    sfdk -c target="$TARGET" build-shell cmake \
        -S "$LITERT_SRC/litert" \
        -B "$BUILD_DIR" \
        -DCMAKE_BUILD_TYPE=Release \
        -DTFLITE_SOURCE_DIR="$LITERT_SRC/tflite" \
        -DTENSORFLOW_SOURCE_DIR="$TF" \
        -DTFLITE_HOST_TOOLS_DIR="$flatc_dir" \
        -DLITERT_DISABLE_VENDOR_AUTODETECT=ON \
        -DLITERT_BUILD_TESTS=OFF \
        -DLITERT_ENABLE_GPU=OFF \
        -DLITERT_ENABLE_NPU=OFF \
        -DLITERT_ENABLE_QUALCOMM=OFF \
        -DLITERT_ENABLE_SAMSUNG=OFF \
        -DLITERT_ENABLE_BROADCOM=OFF \
        -DTFLITE_ENABLE_GPU=OFF \
        -DTFLITE_ENABLE_XNNPACK=ON \
        -DLITERT_DISABLE_KLEIDIAI=ON \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
        -DCMAKE_SHARED_LINKER_FLAGS_RELEASE=-Wl,--gc-sections \
        -DCPUINFO_SOURCE_DIR="$DEPS/cpuinfo" \
        -DFP16_SOURCE_DIR="$DEPS/FP16" \
        -DFXDIV_SOURCE_DIR="$DEPS/FXdiv" \
        -DPTHREADPOOL_SOURCE_DIR="$DEPS/pthreadpool" \
        -DPSIMD_SOURCE_DIR="$DEPS/psimd" \
        "-DFETCHCONTENT_SOURCE_DIR_ABSEIL-CPP=$DEPS/abseil-cpp" \
        -DFETCHCONTENT_SOURCE_DIR_CPUINFO="$DEPS/cpuinfo" \
        -DFETCHCONTENT_SOURCE_DIR_EIGEN="$DEPS/eigen" \
        -DFETCHCONTENT_SOURCE_DIR_FARMHASH="$DEPS/farmhash" \
        -DFETCHCONTENT_SOURCE_DIR_FFT2D="$DEPS/fft2d" \
        -DFETCHCONTENT_SOURCE_DIR_FLATBUFFERS="$DEPS/flatbuffers" \
        -DFETCHCONTENT_SOURCE_DIR_GEMMLOWP="$DEPS/gemmlowp" \
        -DFETCHCONTENT_SOURCE_DIR_ML_DTYPES="$DEPS/ml_dtypes" \
        -DFETCHCONTENT_SOURCE_DIR_NEON2SSE="$DEPS/neon2sse" \
        -DFETCHCONTENT_SOURCE_DIR_PROTOBUF="$DEPS/protobuf" \
        -DFETCHCONTENT_SOURCE_DIR_RUY="$DEPS/ruy" \
        -DFETCHCONTENT_SOURCE_DIR_SAFEINT="$DEPS/safeint" \
        -DFETCHCONTENT_SOURCE_DIR_XNNPACK="$DEPS/xnnpack"
}

echo "== configuring aarch64 build (x86 flatc placeholder) =="
configure "$HOST_TOOLS/bin"

# CMake only checks that flatc exists while configuring. The executable is
# actually run inside the SDK build shell, so it must be an aarch64 binary.
echo "== building target-architecture flatc =="
sfdk -c target="$TARGET" build-shell cmake --build "$BUILD_DIR" \
    --target flatbuffers-flatc -j"$(nproc)"

echo "== reconfiguring with target flatc =="
configure "$BUILD_DIR/flatbuffers-flatc/bin"

echo "== building libLiteRt.so =="
sfdk -c target="$TARGET" build-shell cmake --build "$BUILD_DIR" \
    --target litert_runtime_c_api_shared_lib -j"$(nproc)"

LIB="$(find "$BUILD_DIR" -name libLiteRt.so -type f | head -n1)"
[ -n "$LIB" ] || { echo "libLiteRt.so not found in $BUILD_DIR" >&2; exit 1; }

echo "== vendoring kit artifacts =="
mkdir -p "$ARTIFACTS" "$GENERATED_INCLUDE"
cp "$LIB" "$ARTIFACTS/libLiteRt.so"
cp "$BUILD_DIR/include/litert/build_common/build_config.h" \
   "$GENERATED_INCLUDE/build_config.h"
sfdk -c target="$TARGET" build-shell strip --strip-unneeded \
    "$ARTIFACTS/libLiteRt.so"

echo "== artifact checks =="
sfdk -c target="$TARGET" build-shell readelf -h \
    "$ARTIFACTS/libLiteRt.so" | grep -E 'Class:|Machine:'
sfdk -c target="$TARGET" build-shell readelf -d \
    "$ARTIFACTS/libLiteRt.so" | grep NEEDED || true
( cd "$ARTIFACTS" && sha256sum libLiteRt.so build_config.h > SHA256SUMS )
cat "$ARTIFACTS/SHA256SUMS"

echo "OK: $ARTIFACTS/libLiteRt.so"
