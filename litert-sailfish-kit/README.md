# `litert-sailfish-kit` 1.0.0

Reusable Sailfish OS aarch64 LiteRT port for offline native inference.

This kit packages the working Fogelit port so future Sailfish apps can use the
same verified runtime without repeating the source-pinning, `flatc` and CMake
debugging.

## Design decision

Do **not** rebuild LiteRT from source in every app, and do **not** install it as
a phone-wide shared library for Harbour apps.

The recommended pattern is:

> Build the runtime once in this kit, verify it, then vendor the exact artifact
> privately into each app.

Each app ships its own copy under `/usr/share/<app>/lib/libLiteRt.so`. That
keeps Harbour validation happy, avoids install-order problems, avoids ABI
coupling between apps, and keeps licences with the app.

The cost is about 11 MB per app, which is small compared with a typical offline
model download.

## Contents

```text
litert-sailfish-kit/
  KIT_VERSION
  README.md
  artifacts/aarch64/          verified libLiteRt.so, build_config.h, SHA256SUMS
  docs/PORTING.md             full porting runbook and reasoning
  include/                    vendored LiteRT headers (C++17 compatible)
  licenses/                   Apache-2.0 licence texts
  qmake/litert-sailfish.pri   one-line qmake integration
  rpm/litert-private-lib-macros.spec.inc
  scripts/                    reproducible fetch/build/verify scripts
  src/litert_runtime.*        generic wrapper
  tests/                      host smoke tests (acoustic + custom-op Geomodel)
```

## Use in a new app

1. Copy this directory to `3rdparty/litert-sailfish-kit` in the new project.

2. Set `TARGET` first, then include the `.pri`:

   ```qmake
   TARGET = harbour-myapp
   include(3rdparty/litert-sailfish-kit/qmake/litert-sailfish.pri)
   ```

   The `.pri` automatically:

   - enables `HAS_LITERT` and `LITERT_NO_ABSL` on aarch64 only,
   - adds `include/` and links `artifacts/aarch64/libLiteRt.so`,
   - sets the RPATH to `/usr/share/harbour-myapp/lib`,
   - installs the library and licence texts,
   - adds `litert_runtime.cpp` and `.h` to the build.

3. Add the two RPM macros from
   `rpm/litert-private-lib-macros.spec.inc` to the `>> macros` section of the
   app spec.

4. Keep the app's SailJail permissions unchanged. Native inference needs no
   new permission.

5. Use the wrapper:

   ```cpp
   #include "litert_runtime.h"

   std::string error;
   litertkit::LiteRtRuntime engine;
   litertkit::Options options;
   options.threads = 1;

   if (!engine.initialize(modelPath, {1, 96000}, &error, options)) {
       qWarning() << "LiteRT init failed:" << error.c_str();
       return;
   }

   std::vector<float> scores = engine.predict(samples.data(), samples.size(), &error);
   ```

   `Options::outputIndex` defaults to `-1`, which selects the largest float32
   output. Set it explicitly for models with multiple useful outputs.

6. For a model that needs one missing Flex op, add a scoped custom kernel
   instead of enabling the full Flex delegate:

   ```cpp
   litertkit::Options options;
   options.customOps.push_back(litertkit::flexErfOp());
   engine.initialize(geomodelPath, {1, 3}, &error, options);
   ```

   `flexErfOp()` is the exact kernel used by the BirdNET Geomodel export. Add
   other `litertkit::CustomOp` entries the same way.

## Verification

Host verification is reproducible in Ubuntu 24.04 Docker:

```bash
./scripts/verify-host.sh
```

It must print, for the BirdNET V3 test assets:

```text
labels=11725 wav_samples=3840000
LiteRT v2.3.2 (source build; Sailfish kit 1.0.0) input=96000 outputs=11725
```

and rank `Poecile atricapillus` first. When the Geomodel test asset is present
it must also print:

```text
LiteRT v2.3.2 (source build; Sailfish kit 1.0.0) input=3 outputs=14082
GEOMODEL CUSTOM-OP SMOKE: PASS
```

To rebuild the shipped aarch64 artifact when the pin or flags change:

```bash
./scripts/build-litert-aarch64.sh
```

Set `SFDK_TARGET` if your SDK target differs from
`SailfishOS-5.1.0.11-aarch64.default`.

After rebuilding, update `KIT_VERSION` and `artifacts/aarch64/SHA256SUMS`, then
copy the new artifact into every consuming app.

## Rebuilding from source

The scripts keep the SDK shell offline:

- `.litert-src/` — pinned LiteRT checkout.
- `.litert-deps/` — pinned FetchContent dependencies.

Fetch them with:

```bash
./scripts/fetch-deps.sh
```

Never overwrite these caches. They are inputs, not generated output.

The full explanation of pins, source patches, the two-`flatc` build, qmake/RPM
integration and known gotchas is in `docs/PORTING.md`.

## Versioning

Current kit:

```text
litert-sailfish-kit 1.0.0
LiteRT v2.3.2
SailfishOS 5.1.0.11 aarch64
```

Artifact checksums are in `artifacts/aarch64/SHA256SUMS`. Treat the kit as a
versioned dependency: record the kit version and artifact SHA-256 in each
consuming app.

## Limits

- aarch64 only. i486/emulator builds get no native runtime.
- Mock backends must stay behind an explicit app test hook.
- This kit does not ship a model. Models are app-owned and app-verified.
- For official Harbour apps, keep the runtime app-private. A shared system
  package is only sensible with a custom repository and a real ABI policy.
