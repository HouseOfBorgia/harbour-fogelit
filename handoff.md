# Handoff — harbour-fogelit (Fogelit for Sailfish OS)

> **Historical V2.4/Python notes only.** The current V3.0 native-LiteRT design,
> build instructions and file layout are in `README.md` and
> `3rdparty/litert/BUILD_NOTES.md`.

Date: 2026-09-25. Previous work done on a Mac (no Sailfish SDK/Qt), so **nothing
here has been compiled against Qt/Silica yet**. Python helper is tested;
C++/QML is carefully written for Qt 5.6 / Silica 1.0 but needs `sfdk build`
+ on-device testing by you.

## 1. What exists and where

```
harbour-fogelit/
  harbour-fogelit.pro          qmake project (TARGET must match qml/*.qml + icon basename)
  harbour-fogelit.desktop      SailJail perms: Audio;Location;Internet;MediaIndexing
  src/
    harbour-fogelit.cpp        entry: SailfishApp, context props AudioCapture/BirdNet/Journal/Wiki
    audiocapture.{h,cpp}        QAudioInput 48kHz mono + Butterworth HPF + 3s chunks / 1.5s hop
    birdnetengine.{h,cpp}       model download, labels/i18n, 3 inference backends (see §3)
    journalmodel.{h,cpp}        SQLite journal (~/.local/share/harbour-fogelit/journal.db)
    wikihelper.{h,cpp}          Wikipedia summary + Wikimedia Commons image cache + Macaulay link
  qml/
    harbour-fogelit.qml        ApplicationWindow + cover
    pages/MainPage.qml          live view: auto-start, stacked fading cards, mic/HPF, GPS
    pages/FirstRunPage.qml      first-launch 77MB BirdNET download
    pages/JournalPage.qml       journal list (tap → detail, swipe → delete)
    pages/DetailPage.qml        Wikipedia + image + Macaulay button
    pages/SettingsPage.qml      model status, threshold/sensitivity, HPF, date/GPS, file analysis
    components/DetectionCard.qml  trilingual + ConfidenceBar, 12s hold + 3s fade
    components/ConfidenceBar.qml  green ≥75 / amber ≥40 / orange <40
    cover/CoverPage.qml         pause/resume + journal count
  python/birdnet_infer.py       offline inference + `--daemon` JSON-lines child (Backend B)
  rpm/harbour-fogelit.{spec,yaml}
  icons/{86,108,128,172}x172/harbour-fogelit.png (+ svg source)
  translations/harbour-fogelit.ts  (stub only — run lupdate)
  README.md  (user-facing) | handoff.md (this file)
```

Settings persist via `QSettings` (org `harbour-fogelit`): useDate, useLocation,
threshold, sensitivity, hpfEnabled, hpfCutoffHz.

## 2. Build on your build computer

```bash
cd harbour-fogelit
sfdk build              # or open harbour-fogelit.pro in Sailfish IDE, target aarch64
sfdk deploy --rsync     # to device/emulator; then run harbour-fogelit
```

Prereqs in SDK target for Backend B: `python3`, `python3-numpy`
(`Requires: python3` already in spec; add numpy if your target has it).
For real scoring also `pip install tflite_runtime` on device (or vendor it —
see §3). Emulator without any of that still runs (mock backend).

Useful checks before touching code:
```bash
python3 -m py_compile python/birdnet_infer.py
sfdk check 2>/dev/null || harbour-qa harbour-fogelit-*.rpm  # Harbour API check
```

## 3. Inference backends (`BirdNet.backend` in UI)

Routing lives in `BirdNetEngine::runInference()` → `emitScored()` (threshold,
sensitivity curve, date/GPS gate, 4s per-species anti-spam, then
`liveDetection` + `detectionConfirmed`).

- **A — native TFLite (`tflite`)**: needs `tensorflow-lite-devel` in target,
  uncomment `DEFINES += HAS_TFLITE` / `LIBS += -ltensorflowlite` in `.pro`.
  `initTflite()` loads `modelDir()/audio-model.tflite`, input must be exactly
  144000 float32 (3s @48kHz; V2.4 embeds its own spectrogram layer). Output =
  largest head; logits→sigmoid if values fall outside [0,1]; index→species via
  `m_orderedSci` (**file order, never sorted** — this was a real bug, now fixed
  in both C++ and Python).
- **B — Python daemon (`python`, default)**: `startPythonDaemon()` spawns
  `python3 …/birdnet_infer.py --daemon --model-dir … --locale …` once via
  `QProcess`. Protocol (JSON lines, stdio):
  `→ {seq, pcm_b64 (144000 float32 LE base64), threshold:0.03, sensitivity,
  lat, lon, week, locale}` / `← {seq, detections:[{sci, conf}]}` plus
  `{"ready":true}` on boot and `{"cmd":"quit"}` on stop. Daemon verified on
  Mac (`PROTOCOL_OK`: loud sine detects, silence → none). `.pro` ships the
  script to `/usr/share/harbour-fogelit/python/`; `startPythonDaemon()`
  prefers that path, falls back to `SailfishApp::pathTo()` for SDK testing.
- **C — mock (`mock`)**: energy-gated rotating species from the real label
  list. Only when A and B both unavailable. Lets you exercise fade/stack/
  journal on the emulator.

Qt 5.6 notes already handled: no `QOverload` (uses `static_cast` to
`QProcess::error`), `SailfishApp::pathTo()` treated as path string.

## 4. First-launch model download

`BirdNetEngine::downloadModel()` fetches (follow-redirects on):
- `https://zenodo.org/records/15050749/files/BirdNET_v2.4_tflite.zip?download=1`
  (~77MB) → unzips with system `unzip` into
  `~/.local/share/harbour-fogelit/models/`
- `https://raw.githubusercontent.com/birdnet-team/BirdNET-Analyzer/main/labels/V2.4/BirdNET_GLOBAL_6K_V2.4_Labels_<locale>.txt`
  for UI locale + `en_us`. Locale mapping in `updateLocale()`; supported set
  is hardcoded there — extend if BirdNET adds files.
- `checkModel()` requires a `.tflite` + a labels file; `audioModelPath()`
  also does a shallow `*.tflite` fallback. After that the app is offline
  except Wikipedia/images on demand.

Python `ensure_model()` had a swapped `urlretrieve(url, file)` arg — fixed.
If you touch download code, re-test with empty `~/.local/share/harbour-fogelit/`.

## 5. Things to test (in order)

1. `sfdk build` clean; fix any Qt 5.6 API drift (especially `QtPositioning`,
   `QAudioInput`, `Theme.rgba`).
2. Fresh install → FirstRunPage → download → `BirdNet.backend` shows
   `python` (or `tflite` if you enabled A) in Settings + MainPage status.
3. Live mic: loud song → card appears instantly on top with local+EN+Latin,
   image fills in, confidence bar coloured; silence 12s → slow 3s fade;
   second simultaneous species stacks above.
4. Toggles: date/GPS off → "file-analysis mode" status; Settings → WAV path
   → Analyse file (`AudioCapture::feedFileBuffer`, 16-bit WAV only for now).
5. Journal survives restart; tap → Wikipedia summary (phone lang → EN
   fallback) + Commons image + Macaulay deep link; delete/clear works.
6. Cover pause/resume; GPS fix updates `BirdNet.setPosition`.

## 6. Known gaps / TODOs (highest value first)

- [x] **Location/season filtering**: official BirdNET Geomodel V3.0.4 is now
  bundled and applied by `applyGeoPrior()` with Off/Balanced/Strict modes.
  See `README.md` and `data/geomodel/CHECKSUMS.sha256`.
- [ ] **WAV-only file analysis**: `feedFileBuffer()` parses canonical 44-byte
  PCM16 headers only, assumes 48kHz. Add resampling + mp3/m4a via GStreamer
  or reject gracefully in UI.
- [ ] **Daemon robustness**: `predict_chunk()` reloads the TFLite interpreter
  per chunk (see `get_interp` stub in `run_daemon`). Cache it across requests.
  Add chunk queue/timeout in C++ so a slow daemon can't backlog audio.
- [ ] **Image relevance**: Commons `gsrsearch "<sci> bird"` + map/range title
  filter is crude. Prefer `Commons API + eBird taxon images` ranking; store
  `imagePath` into journal rows via `JournalModel::setImagePath` (prefetch
  exists in `WikiHelper::prefetch` but the journal write-back isn't wired).
- [ ] **Translations**: `translations/harbour-fogelit.ts` is a stub — run
  `lupdate`/`lrelease`, add at least fi/de/sv.
- [ ] **Harbour QA**: run `harbour-qa`, confirm `QtPositioning` + `QProcess
  python3` + `Internet` are accepted under your target store rules; adjust
  spec `Requires` (numpy package name varies by target).
- [ ] **Permissions/UX**: mic-in-use indicator, low-confidence hide option,
  journal search, and a proper file picker (`Sailfish.Pickers`) instead of
  the raw path field.

## 7. If something breaks

- No detections ever: check `BirdNet.backend` (mock = deps missing),
  `journal.db` writable, mic permission prompt, `threshold` slider.
- Daemon dies instantly: run it by hand on device:
  `python3 /usr/share/harbour-fogelit/python/birdnet_infer.py --daemon
  --model-dir ~/.local/share/harbour-fogelit/models --locale en_us`
  then paste a request line; stderr tells you what's missing (numpy/tflite).
- Model zip won't unzip: `unzip` missing on target → extend
  `python/birdnet_infer.py::ensure_model` fallback (already zipfile-based)
  or add `Requires: unzip`.
- Cards never fade / stuck faded: `liveModel.lastSeenMs` vs
  `DetectionCard.ageMs` (see `MainPage.upsertDetection` + card Timer) —
  that binding broke once before; fix history is in git-less edits, so read
  those two spots first.

Good luck — the architecture is deliberately boring (mic → chunks → one of
three scorers → one `emitScored`) so you can swap the scorer without touching
UI or journal.
