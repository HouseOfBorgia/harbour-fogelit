# Fogelit for Sailfish OS — offline BirdNET recognition

Beautiful, simple, modern Harbour app (Sailfish Silica) that **starts recognising
immediately on launch**, fully **offline** after a one-time BirdNET download.

BirdNET+ V3.0 Global 12K (11,725 classes, 32 kHz / 3 s input) runs on-device
through an **app-private native LiteRT runtime**. No Python, no cloud service,
no audio ever leaves the phone.

## Features

- **Instant-on:** the main page checks the cached model and starts recognition
  shortly after launch; mic opens and 3 s / 96,000-sample chunks stream into
  BirdNET. Chunks are non-overlapping
  by default to keep phones cool and responsive; set
  `[general] emitHopSamples=48000` for the old 1.5 s sliding window.
- **Fully local after first launch:** the V3.0 FP16 pruned TFLite model and
  `Labels.csv` are downloaded from Zenodo record `24162518` (~77 MB total) and
  cached in `~/.local/share/harbour-fogelit/models/`. All requests use an
  explicit User-Agent and a record-URL fallback because Zenodo rejects the
  Qt default UA with HTTP 403.
- **Native inference:** `src/litertbackend.*` wraps LiteRT v2.3.2 (CPU only,
  XNNPACK, one thread). `src/inferenceworker.*` owns that wrapper on a dedicated
  `QThread`; the GUI thread only dispatches chunks and receives scores.
  `libLiteRt.so` is built from source with the Sailfish aarch64 toolchain and
  installed app-private under `/usr/share/harbour-fogelit/lib`.
- **Offline location/season filter:** the official BirdNET Geomodel V3.0.4
  FP16 TFLite and labels are bundled in the RPM. A separate LiteRT instance maps
  `[latitude, longitude, week]` to 14,082 occurrence probabilities, which are
  used only to re-rank acoustic scores. It is recomputed when the effective
  position, date toggle or week changes — never per audio chunk. Settings has a
  `Geo/date filter` switch plus `Balanced` (default) and `Strict` strengths
  (`p < 0.15` official plausibility cut). Turning the switch off leaves all
  acoustic scores unchanged while remembering the selected strength. Uploaded
  WAV files bypass the prior because their place and time are unknown.
  The Geomodel is a coarse prior, not a precise distribution model; vagrants are
  best handled with `Balanced` or with the switch off.
- **Bounded backpressure:** at most one chunk is in flight and one is pending.
  Extra chunks are dropped and counted, so slow phone CPUs cannot grow an
  unbounded queue or starve QML. `[perf] ...` log lines show timings, queue
  state and RSS. LiteRT uses one XNNPACK CPU thread by default so the GUI keeps
  a core; set `[general] inferenceThreads=2` to `4` in QSettings and restart
  only if the device has spare cores.
- **No silent fake scores:** if the native runtime cannot load the model, the
  backend reports `unavailable` and drops chunks. The mock backend exists only
  behind the explicit QSettings hook `[selftest] mockBackend=true`, used for
  emulator plumbing tests. `[selftest] inferenceDelayMs=<n>` slows the worker
  artificially for backpressure stress tests, and `[selftest] openSettings=true`
  exercises the deferred pull-down navigation probe used to verify the Settings
  page.
- **Multilingual names:** `Labels.csv` columns `common_name_<lang>` drive
  device-locale → English → Latin fallback. Row order is classifier output
  order and is never sorted.
- **Opt-in online details:** Wikipedia and Wikimedia Commons lookups are off by
  default (`onlineLookups=false`). Cached images remain available offline.
  “View in Macaulay Library” (`media.ebird.org/catalog?taxonCode=…`) is a free
  deep link shown for attribution.
- **Live view (0.5.3 redesign):** the main screen is a leaf-shaped panel in the
  form of the app icon. Idle, it shows a live 5 Hz waveform and one line of
  guidance; while a bird is heard (debounced, pinned 8 s, 2 s fade) it shows
  the bird's picture, names and confidence. Displaced birds move into the
  “Also heard” list. One round play/pause button sits under the panel with a
  plain-language status line (listening, paused, microphone busy, recording
  progress, local-species filter state).
- **Calm pulley menu:** Settings, Analyse a recording and Journal. While the
  pulley menu is open, live-list mutations and fade/waveform animations pause
  and pending detections replay on close, avoiding compositor stalls.
- **WAV analysis / upload:** the 32 kHz WAV loader feeds the same 96,000-sample
  chunks through `AudioCapture::feedFileBuffer()`, one at a time and paced by
  inference completion; the microphone stays off. Pick a recording with the
  `Analyse a recording` pulley action; the status line shows its progress.
  Uploaded recordings bypass the geo/date filter. Upstream whoBIRD only *saves* WAVs per
  detection (and filters its journal); it has no WAV upload flow, so this
  override is a Fogelit design choice, not whoBIRD parity.
- **Only show birds:** BirdNET V3 also labels insects, mammals, amphibians and
  human sounds. The default `Only show birds` switch hides those classes from
  the live view and journal (including stored rows) while recognition stays
  entirely local.
- **Confidence meter + colour:** green ≥75 % High, amber 40–75 % Medium,
  orange <40 % Low, with deeper shades on light ambiences
  (`qml/js/fogelit.js`). Sensitivity is applied once in `emitScored()`.
- **Journal:** every confirmed detection → SQLite (`journal.db`) via
  `JournalModel`, grouped by Today / Yesterday / date with a species count.
  Tap → `DetailPage`: photo (when cached or fetched), how often and since when
  the species was heard (`Journal.speciesStats()`), and an in-place switch for
  opt-in Wikipedia details. Exports, backups and saved WAVs are written under
  Documents only; saving and sharing confirm with a transient notification.

Date and location feed the bundled Geomodel. `10,874` of the `11,725` acoustic
classes have a Geomodel counterpart; the remaining `851` classes (including
anthropogenic/geophony classes) are left unchanged. Coordinates are still stored
with each journal row.

## Project layout

```
harbour-fogelit.pro
src/harbour-fogelit.cpp      app entry, context props, selftest WAV hook
src/audiocapture.{h,cpp}      QAudioInput 32 kHz mono + 3 s chunker + WAV loader
src/birdnetengine.{h,cpp}     download, labels/i18n, dispatch, backpressure, journal
src/inferenceworker.{h,cpp}   dedicated QThread owning LiteRT init/predict
src/litertbackend.{h,cpp}     non-Qt LiteRT C++ wrapper (pimpl, std::vector API)
src/journalmodel.{h,cpp}      SQLite journal (QAbstractListModel → QML)
src/wikihelper.{h,cpp}        Wikipedia + Wikimedia Commons + Macaulay links
3rdparty/litert/              vendored headers, LICENSE, build provenance, aarch64 lib
data/geomodel/                bundled Geomodel TFLite, labels, licenses, SHA-256
scripts/fetch-litert-deps.sh  pinned FetchContent source cache
scripts/build-host-flatc.sh   configure-time flatc placeholder for cross-build
scripts/build-litert-aarch64.sh  reproducible LiteRT cross-build
scripts/build-litert-host.sh  host runtime for the smoke test
scripts/build-litert-smoke.sh host-side native inference proof
scripts/build-geomodel-worker-smoke.sh  host proof of both models via InferenceWorker
tests/litert_smoke.cc         native wrapper smoke-test source
tests/geomodel_worker_smoke.cc  acoustic + Geomodel worker smoke-test source
qml/pages/                    Silica pages (main, journal, detail, settings, about, first run)
qml/components/               Leaf (icon-shaped ShaderEffect), SpeciesTile, NowHearingPanel, …
qml/js/fogelit.js             shared confidence/date/name formatting
```

## Requirements

- **Sailfish OS 5.0 or newer.** The binary needs GLIBC 2.38.
- **aarch64 only** for real recognition. There is no armv7hl build: LiteRT is
  only vendored for aarch64. Do not upload an armv7hl RPM to the store. The
  i486 build is only for emulator UI tests and uses the explicit mock backend.

## Build (Sailfish SDK)

The aarch64 RPM expects the vendored runtime at
`3rdparty/litert/aarch64/libLiteRt.so`. Rebuild it from pinned sources with:

```bash
./scripts/fetch-litert-deps.sh   # once, into .litert-deps/
./scripts/build-host-flatc.sh    # configure-time placeholder only
./scripts/build-litert-aarch64.sh
```

Then build the app normally:

```bash
sfdk -c target=SailfishOS-5.1.0.11-aarch64.default build
sfdk -c target=SailfishOS-5.1.0.11-aarch64.default check
```

The i486 emulator target intentionally has **no** native runtime. It uses the
explicit mock hook for full-pipe UI/journal verification only; real scores are
only possible on aarch64.

Permissions (`harbour-fogelit.desktop` → SailJail):
`Microphone;Location;Internet;Documents;`.
The Geomodel uses the existing `Location` permission locally and needs no new
permission or network access. `Internet` is only for the user-requested acoustic
model download and opt-in Wikipedia lookups. All app-written exports, backups
and recordings stay under Documents.

The model can also be imported without the in-app downloader: copy the exact
`BirdNET+_V3.0_Global_12K_FP16_pruned.tflite` and
`BirdNET+_V3.0_Global_12K_Labels.csv` files from
`https://zenodo.org/records/24162518` into
`~/Documents/harbour-fogelit/models/`, then use **Verify & import staged files**.
Sizes, TFLite/CSV headers and SHA-256 are checked before an atomic copy.

## Native runtime verification

The full reusable porting record — pinned sources, why Ubuntu 24.04 is used for
host tooling, the two-`flatc` build, qmake/RPM integration and the verification
ladder — is in `docs/LITERT_SAILFISH_PORTING.md`.

That runbook is also packaged as a standalone, reusable porting kit in
`litert-sailfish-kit/`, with a distributable archive at
`litert-sailfish-kit-1.0.0.tar.bz2`. The recommended pattern for other Sailfish
apps is to vendor the verified aarch64 runtime privately from that kit rather
than rebuilding LiteRT per app or installing a phone-wide shared library.

The same `src/litertbackend.cpp` used by the app is verified on the host before
the aarch64 runtime is vendored:

```bash
./scripts/fetch-litert-deps.sh
./scripts/build-litert-host.sh
./scripts/build-litert-smoke.sh
```

It must report `labels=11725`, `input=96000`, `outputs=11725` and rank
`Poecile atricapillus` ≈ 0.9146 first for `soundscape32.wav`.

The combined worker path, including the bundled Geomodel assets and its one-op
`FlexErf` kernel, is verified with:

```bash
./scripts/build-geomodel-worker-smoke.sh
```

It must report `acoustic classes: 11725, geo classes: 14082`, rank
`Parus major` first for Helsinki week 47, and end with `WORKER SMOKE: PASS`.

## Inference backends

`BirdNet.backend` in the UI shows one of:

| Value | Meaning |
| --- | --- |
| `litert` | native CPU inference, aarch64 only |
| `unavailable` | native model/runtime failed; chunks are dropped, never mocked |
| `mock` | only when `[selftest] mockBackend=true` is set |

V3.0 `predictions` are already sigmoid probabilities in `[1,11725]`. The app
does **not** apply softmax or a second sigmoid. `emitScored()` applies the
optional Geomodel prior, then shapes them once with the user sensitivity and
threshold.

## Performance instrumentation

Every model init and prediction logs one `[perf]` line with elapsed ms, in-flight
and pending state, processed/dropped chunk counts and `VmRSS` from
`/proc/self/status`, plus the owning thread name/pointer for `initialize()` and
`predict()` (expected: `fogelit-inference`, never the GUI thread). On the device:

```sh
devel-su journalctl -f -o cat -t harbour-fogelit
```

To prove the bounded queue under a deliberately slow CPU, set the QSettings hook
`[selftest] inferenceDelayMs=4000`. The UI must stay responsive while
`pending` never exceeds 1 and `dropped` increases.

## File-analysis mode

After the model is cached, Settings → File analysis accepts PCM/float
8/16/24/32-bit WAV at any sample rate, up to 10 minutes and 128 MB. Decoding and
resampling to 32 kHz mono happen off the GUI thread. From CLI/QML the equivalent
hook is:

```qml
AudioCapture.feedFileBuffer("/home/defaultuser/Documents/soundscape.wav")
```

A verified sample is `Poecile atricapillus` ≈ 0.9146 and
`Haemorhous mexicanus` ≈ 0.4083 for `soundscape32.wav`.

## Licence

Fogelit's own source code is licensed under the **GNU General Public License
v3.0 or later** (see `LICENSE`). Bundled and downloaded third-party parts keep
their own licences:

- LiteRT / TensorFlow Lite, FlatBuffers: Apache-2.0 (`3rdparty/litert/`)
- BirdNET Geomodel: Apache-2.0 model, MIT source (`data/geomodel/`)
- BirdNET+ V3.0 acoustic model: **CC BY-NC-SA 4.0**. It is not included in
  this repository or the RPM and is downloaded by the user at first launch.
  Its non-commercial terms mean Fogelit must stay free of charge.

## Credits

- BirdNET: Kahl, Wood & Klinck — Cornell Lab of Ornithology + TU Chemnitz
  (CC BY-NC-SA 4.0 for the model; cite `kahl2021birdnet`).
- BirdNET Geomodel: BirdNET team, Apache-2.0 model and MIT source. See
  `data/geomodel/LICENSE`, `LICENSE-MODELS.md`, `ACCEPTABLE_USE.md` and
  `CHECKSUMS.sha256`.
- LiteRT / TensorFlow Lite: Google LLC, Apache-2.0. See
  `3rdparty/litert/LICENSE` and `3rdparty/litert/BUILD_NOTES.md`.
- Images: Wikimedia Commons (free) with Macaulay Library/eBird deep links.
- Wikipedia summaries via the REST API.
