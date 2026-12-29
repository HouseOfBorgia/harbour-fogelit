import QtQuick 2.0
import Sailfish.Silica 1.0
import "../js/fogelit.js" as F

// Thin rounded meter with the confidence level spelled out.
// Green ≥75 % (high), amber 40–75 % (medium), orange <40 % (low).
Item {
    id: meter

    property real confidence: 0
    property bool showLevel: true
    readonly property color tint: F.confidenceColor(confidence, Theme.colorScheme === Theme.DarkOnLight)

    height: levelLabel.height + Theme.paddingSmall + track.height

    Label {
        id: levelLabel
        anchors.left: parent.left
        visible: meter.showLevel
        font.pixelSize: Theme.fontSizeExtraSmall
        color: Theme.secondaryColor
        text: F.confidenceLevel(meter.confidence)
    }
    Label {
        anchors.right: parent.right
        anchors.baseline: levelLabel.baseline
        font.pixelSize: Theme.fontSizeExtraSmall
        font.bold: true
        color: meter.tint
        text: F.percent(meter.confidence)
    }
    Rectangle {
        id: track
        anchors.bottom: parent.bottom
        width: parent.width
        height: Math.max(4, Math.round(Theme.paddingSmall))
        radius: height / 2
        // Over the wallpaper translucency comes out roughly squared.
        color: Theme.rgba(Theme.primaryColor, 0.3)
        Rectangle {
            height: parent.height
            radius: parent.radius
            width: Math.max(height, parent.width * Math.min(1, Math.max(0, meter.confidence)))
            color: meter.tint
        }
    }
}
