import QtQuick 2.0
import Sailfish.Silica 1.0

// Confidence meter + colour denoting accuracy.
// Green ≥75% (High), Amber 40–75% (Medium), Deep-orange <40% (Low).
Item {
    id: bar
    property double confidence: 0
    height: confRow.height

    function confColor(c) {
        if (c >= 0.75) return "#4CAF50"
        if (c >= 0.40) return "#FFC107"
        return "#FF5722"
    }
    function confLabel(c) {
        if (c >= 0.75) return qsTr("High")
        if (c >= 0.40) return qsTr("Medium")
        return qsTr("Low")
    }

    Row {
        id: confRow
        width: parent.width
        spacing: Theme.paddingSmall

        ProgressBar {
            id: pbar
            width: parent.width - pctLabel.width - Theme.paddingSmall
            anchors.verticalCenter: parent.verticalCenter
            minimumValue: 0; maximumValue: 1
            value: bar.confidence
        }
        Label {
            id: pctLabel
            anchors.verticalCenter: parent.verticalCenter
            font.pixelSize: Theme.fontSizeExtraSmall
            color: bar.confColor(bar.confidence)
            text: Math.round(bar.confidence * 100) + "% • " + bar.confLabel(bar.confidence)
        }
    }
}
