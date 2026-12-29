import QtQuick 2.0
import Sailfish.Silica 1.0
import "../components"
import "../js/fogelit.js" as F

CoverBackground {
    id: cover

    readonly property bool hearing: BirdNet.hasCurrentDetection

    // The icon's leaf, large and faint, as the cover's backdrop.
    Leaf {
        width: cover.width * 1.1
        height: width
        x: cover.width * 0.32
        y: cover.height * 0.42
        colorA: Theme.rgba(Theme.primaryColor, 0.3)
        colorB: Theme.rgba(Theme.primaryColor, 0.1)
        borderColor: Theme.rgba(Theme.highlightColor, 0.55)
        borderWidth: Math.max(1, Math.round(Theme.paddingSmall / 3))
    }

    Column {
        anchors {
            left: parent.left; right: parent.right
            top: parent.top; topMargin: Theme.paddingLarge
            leftMargin: Theme.paddingLarge; rightMargin: Theme.paddingLarge
        }
        spacing: Theme.paddingSmall

        Label {
            width: parent.width
            font.pixelSize: Theme.fontSizeExtraSmall
            color: Theme.highlightColor
            truncationMode: TruncationMode.Fade
            text: {
                if (cover.hearing) return qsTr("Singing now")
                if (AudioCapture.micInUse || BirdNet.captureError !== "")
                    return qsTr("Microphone in use")
                if (BirdNet.fileAnalysis) return qsTr("Analysing")
                return BirdNet.listening ? qsTr("Listening") : qsTr("Paused")
            }
        }
        // The debounced choice, not the raw stream, so the name does not
        // flicker between simultaneous singers.
        Label {
            width: parent.width
            visible: cover.hearing
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            font.family: Theme.fontFamilyHeading
            font.pixelSize: Theme.fontSizeLarge
            color: Theme.primaryColor
            text: F.displayName(BirdNet.currentCommonName, BirdNet.currentCommonEn,
                                BirdNet.currentSciName)
        }
        Label {
            width: parent.width
            visible: cover.hearing
            truncationMode: TruncationMode.Fade
            font.pixelSize: Theme.fontSizeExtraSmall
            font.italic: true
            color: Theme.secondaryColor
            text: BirdNet.currentSciName
        }
    }

    Label {
        anchors {
            left: parent.left; leftMargin: Theme.paddingLarge
            right: parent.right; rightMargin: Theme.paddingLarge
            bottom: parent.bottom; bottomMargin: Theme.itemSizeSmall + Theme.paddingSmall
        }
        visible: Journal.speciesCount > 0
        font.pixelSize: Theme.fontSizeExtraSmall
        color: Theme.secondaryColor
        wrapMode: Text.Wrap
        text: qsTr("%n species in journal", "", Journal.speciesCount)
    }

    CoverActionList {
        enabled: BirdNet.modelReady
        CoverAction {
            iconSource: (BirdNet.listening || BirdNet.fileAnalysis)
                        ? "image://theme/icon-cover-pause" : "image://theme/icon-cover-play"
            // A tap after a microphone conflict retries explicitly.
            onTriggered: (BirdNet.listening || BirdNet.fileAnalysis) ? BirdNet.stop() : BirdNet.start()
        }
    }
}
