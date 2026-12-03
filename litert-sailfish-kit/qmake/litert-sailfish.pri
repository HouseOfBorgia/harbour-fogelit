# Reusable LiteRT integration for Sailfish OS Harbour apps.
#
# Usage: set TARGET before including this .pri:
#
#   TARGET = harbour-myapp
#   include(path/to/litert-sailfish-kit/qmake/litert-sailfish.pri)
#
# Optional overrides:
#   LITERT_KIT_ROOT      kit directory (default: parent of this .pri)
#   LITERT_APP_LIB_PATH  private install path (default: /usr/share/$$TARGET/lib)
#   LITERT_APP_LICENSE_PATH (default: /usr/share/$$TARGET/licenses)

LITERT_KIT_ROOT = $$PWD/..
LITERT_KIT_ARTIFACTS = $$LITERT_KIT_ROOT/artifacts/aarch64
LITERT_KIT_INCLUDE = $$LITERT_KIT_ROOT/include

isEmpty(LITERT_APP_LIB_PATH): LITERT_APP_LIB_PATH = /usr/share/$$TARGET/lib
isEmpty(LITERT_APP_LICENSE_PATH): LITERT_APP_LICENSE_PATH = /usr/share/$$TARGET/licenses

contains(QMAKE_HOST.arch, aarch64)|contains(QT_ARCH, arm64) {
    DEFINES += HAS_LITERT LITERT_NO_ABSL
    INCLUDEPATH += $$LITERT_KIT_INCLUDE
    LIBS += -L$$LITERT_KIT_ARTIFACTS -lLiteRt
    QMAKE_RPATHDIR += $$LITERT_APP_LIB_PATH

    SOURCES += $$LITERT_KIT_ROOT/src/litert_runtime.cpp
    HEADERS += $$LITERT_KIT_ROOT/src/litert_runtime.h

    litertkitlib.files = $$LITERT_KIT_ARTIFACTS/libLiteRt.so
    litertkitlib.path = $$LITERT_APP_LIB_PATH

    litertkitlic.files = $$LITERT_KIT_ROOT/licenses/LICENSE \
                         $$LITERT_KIT_ROOT/licenses/LICENSE.tensorflow \
                         $$LITERT_KIT_ROOT/licenses/LICENSE.flatbuffers
    litertkitlic.path = $$LITERT_APP_LICENSE_PATH

    INSTALLS += litertkitlib litertkitlic
} else {
    message("LiteRT kit: native inference disabled for this target; use the explicit mock hook for plumbing tests")
}
