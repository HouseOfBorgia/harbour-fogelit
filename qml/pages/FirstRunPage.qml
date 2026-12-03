import QtQuick 2.0
import Sailfish.Silica 1.0

// First launch: explain + download or import the BirdNET library locally.
Page {
    id: root
    allowedOrientations: Orientation.All
    // Never trap the user here if a download fails or the network is absent.
    backNavigation: true

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: col.height + Theme.paddingLarge

        Column {
            id: col
            width: parent.width
            spacing: Theme.paddingLarge
            PageHeader { title: qsTr("Welcome to Fogelit") }

            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 2 * Theme.itemSizeHuge; height: width
                source: "../images/fogelit-hero.png"
                smooth: true
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: Theme.fontSizeMedium
                text: qsTr("Real-time recognition of 11,725 bird and sound species — fully offline after one model import.")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryColor
                text: qsTr("BirdNET+ V3.0 Global 12K (Cornell Lab + TU Chemnitz). Audio never leaves your phone.")
            }

            SectionHeader { text: qsTr("Download in the app") }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                enabled: !BirdNet.downloading && !BirdNet.modelReady
                text: qsTr("Download model (~77 MB)")
                onClicked: BirdNet.downloadModel()
            }
            ProgressBar {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: BirdNet.downloading
                minimumValue: 0; maximumValue: 1
                value: BirdNet.downloadProgress
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryColor
                wrapMode: Text.Wrap
                text: BirdNet.downloadStatus
            }

            SectionHeader { text: qsTr("Or import from a browser download") }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("Open %1 in a browser and copy these two exact files into %2:")
                    .arg("https://zenodo.org/records/24162518")
                    .arg(BirdNet.stagingDir)
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.primaryColor
                text: "BirdNET+_V3.0_Global_12K_FP16_pruned.tflite\nBirdNET+_V3.0_Global_12K_Labels.csv"
            }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                enabled: !BirdNet.importing && !BirdNet.modelReady
                text: qsTr("Verify & import staged files")
                onClicked: BirdNet.importStagedModels()
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: BirdNet.importStatus !== ""
                    ? BirdNet.importStatus
                    : (BirdNet.stagedModelsAvailable
                        ? qsTr("Both files found — ready to verify.")
                        : qsTr("Waiting for both files with the exact names above."))
            }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: BirdNet.modelReady
                text: qsTr("Start listening")
                onClicked: {
                    pageStack.pop()
                    BirdNet.start()
                }
            }

            Connections {
                target: BirdNet
                onDownloadFinished: {
                    if (ok && BirdNet.modelReady) {
                        pageStack.pop()
                        BirdNet.start()
                    }
                }
                onImportFinished: {
                    if (ok && BirdNet.modelReady) {
                        pageStack.pop()
                        BirdNet.start()
                    }
                }
            }
        }
    }
}
