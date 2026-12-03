import QtQuick 2.0
import Sailfish.Silica 1.0

CoverBackground {
    // The cover can only fit a single short line. Follow the debounced
    // detection, not the raw stream, so the name does not flicker between
    // simultaneous singers.
    Label {
        anchors.centerIn: parent
        width: parent.width - 2 * Theme.paddingLarge
        font.pixelSize: Theme.fontSizeSmall
        color: Theme.primaryColor
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        text: {
            if (BirdNet.hasCurrentDetection)
                return BirdNet.currentCommonName !== ""
                     ? BirdNet.currentCommonName : BirdNet.currentCommonEn
            if (AudioCapture.micInUse || BirdNet.captureError !== "")
                return qsTr("Paused — mic in use")
            if (BirdNet.fileAnalysis)
                return qsTr("Analysing file…")
            return BirdNet.listening ? qsTr("Listening…") : qsTr("Paused")
        }
    }
    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.paddingLarge
        font.pixelSize: Theme.fontSizeExtraSmall
        color: Theme.secondaryColor
        text: Journal.count > 0 ? qsTr("%n bird(s) in journal", "", Journal.count) : ""
    }
    CoverActionList {
        CoverAction {
            iconSource: BirdNet.listening ? "image://theme/icon-cover-pause" : "image://theme/icon-cover-play"
            // A tap after a mic conflict retries explicitly instead of leaving
            // the user with a dead cover button.
            onTriggered: BirdNet.listening ? BirdNet.stop() : BirdNet.start()
        }
    }
}
