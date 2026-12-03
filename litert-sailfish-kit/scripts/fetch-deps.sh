#!/bin/bash
# Pre-fetch every LiteRT/TFLite FetchContent dependency into .litert-deps.
# The Sailfish SDK build shell has no git and restricted network access; this
# script runs on the host through Docker and uses only pinned refs.
set -euo pipefail

KIT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ROOT="$KIT_ROOT"
if [ ! -d "$ROOT/.litert-deps" ] && [ -d "$KIT_ROOT/../.litert-deps" ]; then
    ROOT="$(cd "$KIT_ROOT/.." && pwd)"
fi
DEPS="${DEPS:-$ROOT/.litert-deps}"

docker run --rm -v "$DEPS:/deps" -w /deps -e DEPS=/deps \
    -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" ubuntu:24.04 bash -lc '
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq git curl ca-certificates tar unzip >/dev/null
git config --global --add safe.directory "*"

fetch_git() {
    name="$1"; url="$2"; rev="$3"
    if [ -d "$name/.git" ] && git -C "$name" rev-parse --verify -q "$rev^{commit}" >/dev/null; then
        want="$(git -C "$name" rev-parse "$rev^{commit}")"
        have="$(git -C "$name" rev-parse HEAD)"
        if [ "$have" = "$want" ]; then
            echo "already present: $name @ $rev"
            return
        fi
    elif [ -d "$name" ]; then
        echo "present but not a git checkout of $rev, replacing: $name" >&2
    fi
    rm -rf "$name"
    git init -q "$name"
    git -C "$name" remote add origin "$url"
    git -C "$name" fetch -q --depth 1 origin "$rev"
    git -C "$name" checkout -q --detach FETCH_HEAD
    echo "fetched $name @ $rev"
}

fetch_url() {
    name="$1"; url="$2"; archive="$3"; expected="$4"
    if [ -d "$name" ]; then
        echo "already present: $name"
        return
    fi
    curl -fsSL "$url" -o "$archive"
    echo "$expected  $archive" | sha256sum -c - >/dev/null || {
        echo "checksum mismatch: $name ($archive)" >&2
        exit 1
    }
    mkdir "$name.tmp"
    case "$archive" in
        *.zip)
            unzip -q "$archive" -d "$name.tmp"
            # GitHub zip archives have one top-level directory. Move its
            # contents up so every dependency has the same layout.
            top="$(find "$name.tmp" -mindepth 1 -maxdepth 1 -type d | head -n1)"
            count="$(find "$name.tmp" -mindepth 1 -maxdepth 1 | wc -l)"
            if [ "$count" -eq 1 ] && [ -n "$top" ]; then
                mv "$top" "$name"
            else
                mv "$name.tmp" "$name"
            fi
            ;;
        *)
            tar -xf "$archive" -C "$name.tmp" --strip-components=1
            mv "$name.tmp" "$name"
            ;;
    esac
    rm -f "$archive"
    [ -d "$name.tmp" ] && rm -rf "$name.tmp"
    echo "fetched $name"
}

# TensorFlow Lite dependencies. These revisions are the ones declared by the
# vendored LiteRT/TFLite CMake modules in .litert-src/tflite, so the delegate
# headers and libraries are compiled from the same API version.
fetch_git abseil-cpp https://github.com/abseil/abseil-cpp 5650e9cf76d3be4318d5fa3af38ee483ddfd5e4a
fetch_git cpuinfo https://github.com/pytorch/cpuinfo 8ce83db858065145192c97af90cb668ad72a12e9
fetch_git eigen https://gitlab.com/libeigen/eigen.git ea13a98decd497a8c5588fb5de71b57bcf10d864
fetch_git farmhash https://github.com/google/farmhash 0d859a811870d10f53a594927d0d0b97573ad06d
fetch_url fft2d https://storage.googleapis.com/mirror.tensorflow.org/github.com/petewarden/OouraFFT/archive/v1.0.tar.gz fft2d.tar.gz 5f4dabc2ae21e1f537425d58a49cdca1c49ea11db0d6271e2a4b27e9697548eb
# The bundled LiteRT v2.3.2 generated schema requires FlatBuffers 25.9.23
# (edbe17738352418245d7228e7fd9f12c3ddc34c4); the older TensorFlow submodule
# generated header is patched by the build scripts to accept the newer library.
fetch_git flatbuffers https://github.com/google/flatbuffers edbe17738352418245d7228e7fd9f12c3ddc34c4
fetch_git gemmlowp https://github.com/google/gemmlowp 16e8662c34917be0065110bfcd9cc27d30f52fdf
fetch_git ml_dtypes https://github.com/jax-ml/ml_dtypes 00d98cd92ade342fef589c0470379abb27baebe9
fetch_url neon2sse https://storage.googleapis.com/mirror.tensorflow.org/github.com/intel/ARM_NEON_2_x86_SSE/archive/a15b489e1222b2087007546b4912e21293ea86ff.tar.gz neon2sse.tar.gz 019fbc7ec25860070a1d90e12686fc160cfb33e22aa063c80f52b363f1361e9d
fetch_git ruy https://github.com/google/ruy 3286a34cc8de6149ac6844107dfdffac91531e72
fetch_git safeint https://github.com/dcleblanc/SafeInt 72f0745e26091af6d1186fd91426377f16688ba7
fetch_git xnnpack https://github.com/google/XNNPACK d89ef6669a14db203b3b7935b1b3862cb63fb6df
fetch_git protobuf https://github.com/protocolbuffers/protobuf 90b73ac3f0b10320315c2ca0d03a5a9b095d2f66
# The TFLite source vendored by LiteRT v2.3.2 expects TensorFlow v2.21.0-rc0.
# The older Git submodule is kept only as source provenance; CMake builds against
# this pinned revision so its headers and the vendored TFLite source agree.
fetch_git tensorflow-cmake https://github.com/tensorflow/tensorflow a344c313f75bbe28d00abe63f5d49cd6f233b6d0
# The LiteRT runtime includes CL/cl.h unconditionally, even in CPU-only builds.
# Pin the same OpenCL-Headers revision the TensorFlow CMake module declares.
fetch_git opencl_headers https://github.com/KhronosGroup/OpenCL-Headers dcd5bede6859d26833cd85f0d6bbcee7382dc9b3

# XNNPACK configure-time dependencies. PSimd is pinned to the commit
# resolved by the host build rather than its moving master branch.
fetch_url FP16 https://github.com/Maratyszcza/FP16/archive/0a92994d729ff76a58f692d3028ca1b64b145d91.zip FP16.zip e66e65515fa09927b348d3d584c68be4215cfe664100d01c9dbc7655a5716d70
fetch_url FXdiv https://github.com/Maratyszcza/FXdiv/archive/b408327ac2a15ec3e43352421954f5b1967701d1.zip FXdiv.zip ab7dfb08829bee33dca38405d647868fb214ac685e379ec7ef2bebcd234cd44d
# The pinned XNNPACK uses the Google-hosted pthreadpool revision below.
fetch_url pthreadpool https://github.com/google/pthreadpool/archive/15a6644ba1c45f1acc16ac1e883efc3e56c6bed2.zip pthreadpool.zip 9b9fb1179b71021c0c048504eab636424c58e9c8374404754ece6d7cd90f26d4
fetch_git psimd https://github.com/Maratyszcza/psimd.git 072586a71b55b7f8c584153d223e95687148a900

chown -R "$HOST_UID:$HOST_GID" /deps
# Some TFLite CMake modules rewrite small files inside their source trees.
# The host build runs as root and the SDK shell runs as a different user, so
# keep the shared tree writable by both.
chmod -R a+rwX /deps

echo
echo "Dependency sources in $DEPS:"
du -sh /deps
'

echo "OK: dependency sources are in $DEPS"
