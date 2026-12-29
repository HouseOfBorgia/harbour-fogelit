import QtQuick 2.0
import Sailfish.Silica 1.0

// Fallback for phones where the in-app download fails: fetch the two files
// in a browser, then let the app check and import them.
ExpandingSection {
    title: qsTr("Download in a browser instead")

    content.sourceComponent: Column {
        width: parent ? parent.width : 0
        spacing: Theme.paddingMedium

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * Theme.horizontalPageMargin
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryHighlightColor
            text: qsTr("Open %1 in a browser, save these two files to %2, then tap Check files.")
                  .arg("zenodo.org/records/24162518")
                  .arg(BirdNet.stagingDir)
        }
        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * Theme.horizontalPageMargin
            wrapMode: Text.WrapAnywhere
            font.pixelSize: Theme.fontSizeExtraSmall
            color: Theme.highlightColor
            text: "BirdNET+_V3.0_Global_12K_FP16_pruned.tflite\nBirdNET+_V3.0_Global_12K_Labels.csv"
        }
        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            enabled: !BirdNet.importing && !BirdNet.downloading
            text: BirdNet.importing ? qsTr("Checking…") : qsTr("Check files")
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
                     ? qsTr("Both files found. Tap Check files.")
                     : qsTr("Waiting for both files with exactly these names."))
        }
        Item { width: 1; height: Theme.paddingMedium }
    }
}
