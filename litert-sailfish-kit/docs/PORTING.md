# Porting LiteRT to Sailfish OS — reusable kit notes

This is the reusable record of how the Sailfish OS aarch64 LiteRT port was done
for Fogelit, packaged as `litert-sailfish-kit`. It is written so the same
verified runtime and wrapper pattern can be copied into future Sailfish apps
that need offline native inference.

In this kit:

- `README.md` — how to consume the kit in a new app.
- `artifacts/aarch64/SHA256SUMS` — checksums of the shipped runtime.
- `qmake/litert-sailfish.pri` — qmake integration.
- `rpm/litert-private-lib-macros.spec.inc` — RPM private-library macros.
- `scripts/` — executable fetch, build and verification steps.
- `src/litert_runtime.*` — generic app-facing C++17 wrapper.

Scope of the port:

- SailfishOS `5.1.0.11`, aarch64 target.
- Qt 5 / Silica app, compiled as **C++17**.
- **CPU-only** LiteRT with XNNPACK, no GPU/NPU delegates.
- `libLiteRt.so` built from source and installed app-private.
- No Python in the shipping app. Python appears only in host/build scripts for
  source-tree patching.
- i486/emulator has no native runtime; it is plumbing/mock-only.

---

## 0. The short version

The port has three layers:

1. **Pinned source tree** — `.litert-src` plus all FetchContent dependencies in
   `.litert-deps`. The SDK build shell has no git and restricted network, so
   everything must already be local and inside the project directory.
2. **Two-stage host-tool build** — an x86_64 `flatc` is built in Ubuntu 24.04
   Docker only to satisfy CMake configuration, then an aarch64 `flatc` is built
   inside the Sailfish SDK shell and used for the real schema generation.
3. **Thin C++17 wrapper** — `BirdNetLiteRt` hides LiteRT headers behind a pimpl,
   uses `LITERT_NO_ABSL` plus a local span shim, and is owned by a dedicated
   `QThread` through `InferenceWorker`.

The shipped runtime is:

```text
artifacts/aarch64/libLiteRt.so
```

Current SHA-256:

```text
48473d7a89828b6d74793f5393f8654d66d9b4462af6f174a0af16166b001058
```

It is installed only as:

```text
/usr/share/<app>/lib/libLiteRt.so
```

---

## 1. Directory layout

| Path | Purpose | Shipped? |
| --- | --- | --- |
| `.litert-src/` | Pinned LiteRT checkout, including vendored TFLite | No |
| `.litert-deps/` | Pinned FetchContent dependency source trees | No |
| `.litert-host-tools/` | x86_64 `flatc` for CMake configure | No |
| `.litert-build/aarch64/` | SDK CMake build tree | No |
| `include/` | Vendored LiteRT headers + generated `build_config.h` | Headers only |
| `artifacts/aarch64/libLiteRt.so` | Stripped aarch64 runtime | Yes |
| `licenses/` | Upstream licence texts | Yes |

Important: the SDK build shell only mounts the project directory. The pinned
checkout and dependency cache therefore must live at the repository root as
`.litert-src` and `.litert-deps`. Do not overwrite them on later builds.

---

## 2. Pinned sources

The authoritative pins are recorded in the Fogelit `3rdparty/litert/BUILD_NOTES.md`.
The important
relationships are:

| Component | Ref |
| --- | --- |
| LiteRT | `v2.3.2` |
| TensorFlow Git submodule | `2adc36c677a558b93a454705059baac2b0cdf5a3` |
| TensorFlow CMake source actually used | `v2.21.0-rc0` / `a344c313f75bbe28d00abe63f5d49cd6f233b6d0` |
| FlatBuffers | `25.9.23` / `edbe17738352418245d7228e7fd9f12c3ddc34c4` |
| Abseil | `20260526.0` / `5650e9cf76d3be4318d5fa3af38ee483ddfd5e4a` |
| XNNPACK | `d89ef6669a14db203b3b7935b1b3862cb63fb6df` |
| OpenCL-Headers | `dcd5bede6859d26833cd85f0d6bbcee7382dc9b3` |

The old TensorFlow submodule is kept as provenance only. The TFLite sources
vendored by LiteRT `v2.3.2` expect the newer `v2.21.0-rc0` tree. Mixing the old
submodule headers with the vendored TFLite/XNNPACK sources produces ABI
mismatches, so CMake is pointed at `.litert-deps/tensorflow-cmake`.

If recreating `.litert-src` from scratch:

```bash
git clone --filter=blob:none https://github.com/google-ai-edge/LiteRT.git .litert-src
git -C .litert-src checkout --detach v2.3.2
git -C .litert-src third_party/tensorflow fetch --depth 1 origin \
    2adc36c677a558b93a454705059baac2b0cdf5a3
git -C .litert-src/third_party/tensorflow checkout --detach FETCH_HEAD
```

Then fetch all dependency trees:

```bash
./scripts/fetch-litert-deps.sh
```

That script runs in Docker, pins every ref, checksums tarballs, normalises file
ownership and runs `chmod -R a+rwX` because the host Docker step runs as root
while the SDK shell runs as a different user.

---

## 3. Why `ubuntu:24.04` appears in the build

This was not transient thinking. `ubuntu:24.04` is the reproducible **host
tooling container**. It is not the target OS and nothing from it ships in the
RPM.

It is used in four places:

| Script | Why Ubuntu 24.04 is used |
| --- | --- |
| `scripts/fetch-litert-deps.sh` | Needs `git`, `curl`, `ca-certificates`, `tar`, `unzip`; SDK shell has no git and limited network |
| `scripts/build-host-flatc.sh` | Builds x86_64 `flatc` with pinned `cmake==3.31.10` |
| `scripts/build-litert-host.sh` | Builds a host `libLiteRt.so` for smoke tests |
| `scripts/build-smoke.sh` | Compile and run native proof harnesses for the acoustic model and custom-op Geomodel path |

CMake is installed via pip inside the container:

```bash
python3 -m pip install --break-system-packages -q cmake==3.31.10
```

The aarch64 library itself is **never** built in Ubuntu. It is built by the
Sailfish SDK target:

```bash
sfdk -c target=SailfishOS-5.1.0.11-aarch64.default build-shell cmake ...
```

So the rule is:

> Ubuntu 24.04 = host tools and verification. Sailfish SDK = shipped aarch64
> binary.

---

## 4. Why there are two `flatc` binaries

This is the most confusing part of the port.

TFLite's CMake needs a `flatc` executable at configure time and also executes
it during schema generation. In a cross-build, the executable is run inside the
SDK shell, so an x86_64 binary cannot do the real generation.

The build therefore does this:

1. `scripts/build-host-flatc.sh` builds x86_64
   `.litert-host-tools/bin/flatc` in Ubuntu 24.04 Docker.
2. `scripts/build-litert-aarch64.sh` configures once with
   `-DTFLITE_HOST_TOOLS_DIR=$ROOT/.litert-host-tools/bin`. This only lets CMake
   find a path; the x86 binary is a placeholder.
3. It then builds target `flatbuffers-flatc` inside the Sailfish aarch64 shell.
4. It reconfigures with
   `-DTFLITE_HOST_TOOLS_DIR=$BUILD_DIR/flatbuffers-flatc/bin`.
5. Schema generation now runs the aarch64 `flatc` that the SDK shell can
   actually execute.

Do not skip step 4. Configuring only with the x86 `flatc` produces a build that
fails during schema generation.

---

## 5. Source-tree adjustments made by the build scripts

These are deliberate, scripted adjustments to `.litert-src` and
`.litert-deps`. They are not hand-edits to a downloaded archive and are repeated
deterministically by the scripts.

| Problem | Fix |
| --- | --- |
| Pinned TensorFlow keeps `schema.fbs` under `compiler/mlir/lite/schema`, but LiteRT CMake expects `tensorflow/lite/converter/schema/schema.fbs` | Copy it to the old path before configure |
| Generated TensorFlow headers assert FlatBuffers `24.3.25`, but LiteRT `v2.3.2` needs `25.9.23` | Relax the assertion to accept either pinned version |
| `tensor/CMakeLists.txt` unconditionally pulls SentencePiece/protobuf into TFLite's binary dir | Rename it to `CMakeLists.txt.disabled`; it is not part of the runtime |
| LiteRT vendor auto-detection forces NPU backends ON and tries to download vendor SDK headers | Add `LITERT_DISABLE_VENDOR_AUTODETECT` guards; keep GPU/NPU/Qualcomm/Samsung/Broadcom OFF |
| LiteRT calls `absl::MutexLock lock(mutex)` but pinned Abseil LTS expects a pointer | Normalise four calls to `absl::MutexLock lock(&mutex)` |
| LiteRT includes `CL/cl.h` unconditionally even with GPU OFF | Copy pinned OpenCL headers into `$BUILD_DIR/opencl_headers/` |
| OpenCL runtime objects also include `fp16.h` from a path CMake expects | Copy pinned FP16 headers into `$BUILD_DIR/FP16-source/include/` |

Python is used in the scripts only for these source-text substitutions. No
Python code or interpreter dependency is installed in the app RPM.

---

## 6. aarch64 build

Run:

```bash
./scripts/build-host-flatc.sh
./scripts/build-litert-aarch64.sh
```

The SDK target used is:

```text
SailfishOS-5.1.0.11-aarch64.default
```

Core CMake flags:

```text
-DCMAKE_BUILD_TYPE=Release
-DLITERT_BUILD_TESTS=OFF
-DLITERT_ENABLE_GPU=OFF
-DLITERT_ENABLE_NPU=OFF
-DLITERT_ENABLE_QUALCOMM=OFF
-DLITERT_ENABLE_SAMSUNG=OFF
-DLITERT_ENABLE_BROADCOM=OFF
-DLITERT_DISABLE_VENDOR_AUTODETECT=ON
-DTFLITE_HOST_TOOLS_DIR=<build-dir>/flatbuffers-flatc/bin
-DTFLITE_ENABLE_GPU=OFF
-DTFLITE_ENABLE_XNNPACK=ON
-DLITERT_DISABLE_KLEIDIAI=ON
-DCMAKE_POLICY_VERSION_MINIMUM=3.5
-DCMAKE_SHARED_LINKER_FLAGS_RELEASE=-Wl,--gc-sections
```

All FetchContent packages are supplied locally with
`-DFETCHCONTENT_SOURCE_DIR_*` arguments. CMake never needs network access.

Target built:

```text
litert_runtime_c_api_shared_lib
```

The script then:

- strips `libLiteRt.so` with the SDK `strip`,
- copies it to `artifacts/aarch64/libLiteRt.so`,
- copies generated `build_config.h` into `include/litert/build_common/`,
- checks ELF class/machine with `readelf`,
- prints dynamic `NEEDED` entries and the artifact SHA-256.

Expected ELF:

```text
Class:                             ELF64
Machine:                           AArch64
```

---

## 7. C++17 compatibility layer

SailfishOS Qt5 is not C++20-clean, but upstream LiteRT's C++ wrapper headers
prefer `std::span` in newer modes. The app solves this without forcing a global
`-std=c++20`:

- compile the app and wrapper at C++17,
- define `LITERT_NO_ABSL`,
- vendor `include/litert/cc/litert_compat_span.h`,
- patch the vendored `litert_api_types.h` to use the shim in C++17 mode.

The shim is a non-owning pointer/size view passed to the stable C API. It does
not change the runtime ABI.

`src/litert_runtime.h` uses a pimpl:

```cpp
struct Impl;
std::unique_ptr<Impl> d;
```

so no LiteRT header leaks into app headers. Only `src/litert_runtime.cpp`
includes LiteRT headers. The app-facing boundary is plain
`std::vector<float>` / `std::string`.

---

## 8. App integration

`qmake/litert-sailfish.pri` enables native inference only for aarch64:

```qmake
TARGET = harbour-myapp
include(path/to/litert-sailfish-kit/qmake/litert-sailfish.pri)
```

It adds `HAS_LITERT`, `LITERT_NO_ABSL`, the vendored include path, the private
library link, the app-private RPATH, the wrapper sources, and licence install
rules.

The RPM keeps the runtime private using
`rpm/litert-private-lib-macros.spec.inc`:

```spec
%define __provides_exclude_from ^/usr/share/%{name}/lib/.*\.so$
%define __requires_exclude ^libLiteRt\.so.*$
```

Licences are installed app-private under `/usr/share/<app>/licenses/`.

The final SailJail line stays:

```text
Permissions=Microphone;Location;Internet;Documents;
```

No new permission is needed for native inference.

---

## 9. Runtime wrapper and thread model

`litertkit::LiteRtRuntime` owns one LiteRT environment and compiled model. It
exposes:

- `initialize(modelPath, inputShape, error, options)`
- `predict(input, count, error)`
- `runtimeVersion()`, `inputElements()`, `outputElements()`, `outputIndex()`

`Options` carries the CPU thread count, optional output index, and a list of
scoped custom ops.

Important runtime details:

- CPU accelerator only; XNNPACK thread count defaults to 1 and is clamped to
  `1..4`.
- The input shape is app-controlled at runtime. BirdNET V3 stores a `[1,1]`
  placeholder input that must be resized before buffers are allocated,
  otherwise `MirrorPad` fails.
- Prediction order follows the model output. The app maps scores to labels.

Keep the wrapper on a dedicated `QThread`. The GUI thread should only dispatch
work and receive results. This keeps LiteRT initialisation and inference off
the Silica GUI thread.

The i486 build does not define `HAS_LITERT`, does not link `libLiteRt.so`, and
reports `unavailable`. The mock backend is selected only by the explicit
`[selftest] mockBackend=true` hook. An unavailable backend logs a warning and
drops chunks; it never fabricates detections.

---

## 10. Custom `FlexErf` kernel

The BirdNET Geomodel TFLite export implements GELU with TensorFlow's `FlexErf`
op. A full Flex delegate would drag in much more of TensorFlow, so the wrapper
registers just that kernel:

- class `ElementwiseCustomOp : public litert::CustomOpKernel`,
- `litertkit::flexErfOp()` supplies the `"FlexErf"` name, version `1`, and an
  element-wise `std::erf` transform,
- `GetOutputLayouts()` copies the input layout,
- `Run()` applies the transform to float buffers.

It is registered only when the app adds `flexErfOp()` to
`Options::customOps`. The acoustic model uses no custom ops and never sees the
kernel.

This pattern is useful in future ports: prefer a scoped custom kernel for one
missing op over enabling an entire delegate.

---

## 11. Verification ladder

Run these in order.

```bash
./scripts/fetch-deps.sh
./scripts/build-host-flatc.sh
./scripts/build-litert-host.sh
./scripts/build-smoke.sh
./scripts/build-litert-aarch64.sh
```

### Host native smoke

`scripts/build-smoke.sh` must report:

```text
labels=11725 wav_samples=3840000
LiteRT v2.3.2 (source build; Sailfish kit 1.0.0) input=96000 outputs=11725
8682  Poecile atricapillus  0.914558
4874  Haemorhous mexicanus  0.408275
```

When the Geomodel test asset is available it must also report:

```text
LiteRT v2.3.2 (source build; Sailfish kit 1.0.0) input=3 outputs=14082
GEOMODEL CUSTOM-OP SMOKE: PASS
```

This proves the wrapper can initialise and run a model registered through the
scoped `FlexErf` custom-op path.

### App builds and store checks

Always clean generated files before switching qmake targets:

```bash
rm -f *.o moc_* qrc_*.cpp harbour-fogelit Makefile .qmake.stash
sfdk -c target=SailfishOS-5.1.0.11-aarch64.default build
rm -f *.o moc_* qrc_*.cpp harbour-fogelit Makefile .qmake.stash
sfdk -c target=SailfishOS-5.1.0.11-i486.default build
```

Mixed aarch64/i486 objects otherwise produce link errors such as
`undefined reference to 'operator new(unsigned int)'`.

Store checks:

```bash
sfdk -c target=SailfishOS-5.1.0.11-aarch64.default check \
    RPMS/harbour-fogelit-0.5.1-1.aarch64.rpm
sfdk -c target=SailfishOS-5.1.0.11-i486.default check \
    RPMS/harbour-fogelit-0.5.1-1.i486.rpm
```

The aarch64 result has one expected rpmlint warning:

```text
arch-dependent-file-in-usr-share .../lib/libLiteRt.so
```

It is configured with `TreatErrorsAsWarnings` because the library is
app-private. The i486 result is clean.

### Emulator plumbing

Use the explicit hook only:

```ini
[selftest]
mockBackend=true
wav=/tmp/soundscape32.wav
openSettings=true
```

Launch with:

```bash
sfdk emulator exec -t -- invoker --type=silica-qt5 /usr/bin/harbour-fogelit
```

With `mockBackend=true`, the app must log `backend=mock` and accept the WAV.
Without it, a build with no native runtime must log
`dropping chunk: inference backend unavailable` for every chunk.
`openSettings=true` exercises the deferred pull-down navigation path and must
log `SettingsPage opened`; it has no UI control and is never set by the app.

---

## 12. Known gotchas

1. **Never overwrite `.litert-src` or `.litert-deps`.** They are pinned inputs.
2. **Do not let vendor auto-detection back ON NPU backends.** Keep
   `LITERT_DISABLE_VENDOR_AUTODETECT=ON`.
3. **Do not use the x86 `flatc` for schema generation.** It is configure-only.
4. **Do not mix old TensorFlow submodule headers with the CMake tree.**
5. **Do not force Qt5 to C++20.** Use `LITERT_NO_ABSL` and the span shim.
6. **Clean objects before changing SDK target.**
7. **Do not ship host libs, Docker artifacts, `.litert-build` or source caches.**
8. **Do not add a silent mock fallback.** Unavailable means drop chunks.
9. **Do not let `libLiteRt.so` become a public RPM dependency.** Keep the spec
   macros and app-private path.
10. **Check licence installation.** LiteRT and statically linked TFLite/
    FlatBuffers licences are Apache-2.0 and are shipped verbatim.

---

## 13. Reusable future-project checklist

- [ ] Pin LiteRT and every FetchContent dependency by commit/tag.
- [ ] Put `.litert-src` and `.litert-deps` inside the project root.
- [ ] Build x86_64 `flatc` in a pinned Ubuntu container.
- [ ] Configure once with x86 `flatc`, build target `flatc`, reconfigure with
      target `flatc`.
- [ ] Keep GPU/NPU/vendor delegates OFF; enable only XNNPACK.
- [ ] Apply source patches with repeatable scripts, not manual edits.
- [ ] Build `litert_runtime_c_api_shared_lib` with the Sailfish SDK shell.
- [ ] Strip and `readelf` the result; record SHA-256.
- [ ] Vendor only headers, generated config, licence texts and aarch64 `.so`.
- [ ] Use pimpl + `LITERT_NO_ABSL` + C++17 span shim.
- [ ] Run inference on a dedicated `QThread`.
- [ ] Exclude the private lib from RPM provides/requires via spec macros.
- [ ] Verify with host smoke, target build, `sfdk check`, and emulator plumbing.
- [ ] Document the expected warning for app-private target binaries.

---

## 14. Current verified artefacts in this tree

```text
artifacts/aarch64/libLiteRt.so   48473d7a89828b6d74793f5393f8654d66d9b4462af6f174a0af16166b001058
include/litert/build_common/build_config.h
                                  f7fad7cda1e35553e314dab6edd487358f1eef84fd6c2dbccf5bf1bd45b58772
```

Licence texts are in `licenses/`. Artifact checksums are in
`artifacts/aarch64/SHA256SUMS`.

This kit records the working state first proven by `harbour-fogelit 0.5.0-1`.
