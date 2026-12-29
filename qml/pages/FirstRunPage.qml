import QtQuick 2.0
import Sailfish.Silica 1.0
import "../components"

// First launch: what Fogelit does, then a one-time download of the BirdNET
// library. Manual import is tucked away for phones without a good network.
Page {
    id: root
    allowedOrientations: Orientation.All
    // Never trap the user here if a download fails or the network is absent.
    backNavigation: true
    property string downloadError: ""

    function finish() {
        pageStack.pop()
        BirdNet.start()
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: col.height + Theme.paddingLarge * 2

        Column {
            id: col
            width: parent.width
            spacing: Theme.paddingLarge

            Item { width: 1; height: Theme.paddingLarge * 2 }

            // The icon's leaf in its own green, with the singing bird.
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(parent.width - 2 * Theme.horizontalPageMargin,
                                root.isPortrait ? Theme.itemSizeHuge * 2.6 : Theme.itemSizeHuge * 1.6)
                height: width
                Leaf {
                    anchors.fill: parent
                    colorA: "#47B531"
                    colorB: "#008C7E"
                    smallRadius: width * 0.02
                }
                Image {
                    anchors.fill: parent
                    anchors.margins: parent.width * 0.06
                    source: "../images/fogelit-hero.png"
                    sourceSize.width: width
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                font.family: Theme.fontFamilyHeading
                font.pixelSize: Theme.fontSizeExtraLarge
                color: Theme.highlightColor
                text: qsTr("Hear who is singing")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.secondaryHighlightColor
                text: qsTr("Fogelit recognises birds by their song, right on your phone. No account needed, and your audio never leaves the device.")
            }

            Item { width: 1; height: Theme.paddingSmall }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                preferredWidth: Theme.buttonWidthLarge
                visible: !BirdNet.modelReady
                enabled: !BirdNet.downloading && !BirdNet.importing
                text: BirdNet.downloading ? qsTr("Downloading…") : qsTr("Download bird library")
                onClicked: {
                    root.downloadError = ""
                    BirdNet.downloadModel()
                }
            }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                preferredWidth: Theme.buttonWidthLarge
                visible: BirdNet.modelReady
                text: qsTr("Start listening")
                onClicked: root.finish()
            }

            ProgressBar {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: BirdNet.downloading
                minimumValue: 0; maximumValue: 1
                value: BirdNet.downloadProgress
                valueText: Math.round(value * 100) + " %"
                label: qsTr("Downloading bird library")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: root.downloadError !== "" && !BirdNet.downloading && !BirdNet.modelReady
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.errorColor
                text: qsTr("%1. Check the connection and try again, or download in a browser below.").arg(root.downloadError)
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: !BirdNet.downloading
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: BirdNet.modelReady
                      ? qsTr("Bird library installed. Recognition works offline from now on.")
                      : qsTr("BirdNET by the Cornell Lab of Ornithology and Chemnitz University of Technology, about 77 MB. Downloaded once and checked before use.")
            }

            ManualImportSection {
                visible: !BirdNet.modelReady
            }

            Connections {
                target: BirdNet
                onDownloadFinished: {
                    if (ok && BirdNet.modelReady) root.finish()
                    else if (!ok) root.downloadError = BirdNet.downloadStatus
                }
                onImportFinished: {
                    if (ok && BirdNet.modelReady) root.finish()
                }
            }
        }
    }
}
