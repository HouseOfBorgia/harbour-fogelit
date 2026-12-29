TARGET = harbour-fogelit

CONFIG += sailfishapp
# Keep the Qt5 app at C++17. The vendored LiteRT headers provide a small span
# shim for their LITERT_NO_ABSL API mode so no global -std=c++20 flag is needed.

QT += concurrent multimedia positioning network sql
PKGCONFIG += sailfishapp

# Native inference: LiteRT v2.3.2 built from source for the Sailfish aarch64
# target. The i486 SDK emulator intentionally has no native runtime; its
# plumbing tests use the explicit mock hook only.
LITERT_ROOT = $$PWD/3rdparty/litert
contains(QMAKE_HOST.arch, aarch64)|contains(QT_ARCH, arm64) {
    DEFINES += HAS_LITERT LITERT_NO_ABSL
    INCLUDEPATH += $$LITERT_ROOT/include
    LIBS += -L$$LITERT_ROOT/aarch64 -lLiteRt
    QMAKE_RPATHDIR += /usr/share/harbour-fogelit/lib
    SOURCES += src/litertbackend.cpp

    litertlib.files = $$LITERT_ROOT/aarch64/libLiteRt.so
    litertlib.path = /usr/share/harbour-fogelit/lib

    # Ship the upstream licence texts with the app-private runtime.
    litertlic.files = $$PWD/3rdparty/litert/LICENSE \
                      $$PWD/3rdparty/litert/LICENSE.tensorflow \
                      $$PWD/3rdparty/litert/LICENSE.flatbuffers
    litertlic.path = /usr/share/harbour-fogelit/licenses
    INSTALLS += litertlib litertlic
}

SOURCES += \
    src/harbour-fogelit.cpp \
    src/audiocapture.cpp \
    src/birdnetengine.cpp \
    src/inferenceworker.cpp \
    src/journalmodel.cpp \
    src/wikihelper.cpp

HEADERS += \
    src/audiocapture.h \
    src/birdnetengine.h \
    src/inferenceworker.h \
    src/litertbackend.h \
    src/journalmodel.h \
    src/wikihelper.h

# Official BirdNET Geomodel V3.0.4. Bundled so filtering stays offline and
# needs no new SailJail permission or runtime download.
geomodel.files = $$PWD/data/geomodel/BirdNET+_Geomodel_V3.0.4_Global_14K_FP16.tflite \
                 $$PWD/data/geomodel/BirdNET+_Geomodel_V3.0.4_Global_14K_Labels.txt \
                 $$PWD/data/geomodel/CHECKSUMS.sha256 \
                 $$PWD/data/geomodel/LICENSE \
                 $$PWD/data/geomodel/LICENSE-MODELS.md \
                 $$PWD/data/geomodel/ACCEPTABLE_USE.md
geomodel.path = /usr/share/harbour-fogelit/data/geomodel
INSTALLS += geomodel

DISTFILES += \
    qml/harbour-fogelit.qml \
    qml/pages/MainPage.qml \
    qml/pages/FirstRunPage.qml \
    qml/pages/JournalPage.qml \
    qml/pages/DetailPage.qml \
    qml/pages/SettingsPage.qml \
    qml/pages/AboutPage.qml \
    qml/components/ConfidenceMeter.qml \
    qml/components/DetectionRow.qml \
    qml/components/Fact.qml \
    qml/components/Hint.qml \
    qml/components/Leaf.qml \
    qml/components/LinkItem.qml \
    qml/components/LiveWaveform.qml \
    qml/components/ManualImportSection.qml \
    qml/components/NowHearingPanel.qml \
    qml/components/SpeciesTile.qml \
    qml/components/TaxonGlyph.qml \
    qml/js/fogelit.js \
    qml/cover/CoverPage.qml \
    qml/images/fogelit-hero.png \
    qml/images/glyph-bird.png \
    qml/images/glyph-sound.png \
    harbour-fogelit.desktop \
    rpm/harbour-fogelit.spec \
    rpm/harbour-fogelit.yaml \
    tests/litert_smoke.cc \
    tests/geomodel_worker_smoke.cc \
    scripts/build-litert-aarch64.sh \
    scripts/fetch-litert-deps.sh \
    scripts/build-host-flatc.sh \
    scripts/build-litert-host.sh \
    scripts/build-litert-smoke.sh \
    scripts/build-geomodel-worker-smoke.sh \
    3rdparty/litert/LICENSE \
    3rdparty/litert/LICENSE.tensorflow \
    3rdparty/litert/LICENSE.flatbuffers \
    3rdparty/litert/include/litert/cc/litert_compat_span.h \
    3rdparty/litert/BUILD_NOTES.md \
    3rdparty/litert/CHECKSUMS.sha256 \
    docs/LITERT_SAILFISH_PORTING.md \
    data/geomodel/BirdNET+_Geomodel_V3.0.4_Global_14K_FP16.tflite \
    data/geomodel/BirdNET+_Geomodel_V3.0.4_Global_14K_Labels.txt \
    data/geomodel/CHECKSUMS.sha256 \
    data/geomodel/LICENSE \
    data/geomodel/LICENSE-MODELS.md \
    data/geomodel/ACCEPTABLE_USE.md \
    README.md \
    LICENSE

SAILFISHAPP_ICONS = 86x86 108x108 128x128 172x172

# to disable building translations every time, comment out the
# following CONFIG line
CONFIG += sailfishapp_i18n

TRANSLATIONS += translations/harbour-fogelit.ts

# Harbour store: allowed QML imports are checked by harbour-qa.
# We only use: QtQuick, Sailfish.Silica, QtMultimedia (recording),
# QtPositioning (GPS), QtQuick.LocalStorage is NOT used (C++ SQLite instead).
