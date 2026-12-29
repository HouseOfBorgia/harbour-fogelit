import QtQuick 2.0
import Sailfish.Silica 1.0
import "../js/fogelit.js" as F

// One species heard a moment ago. Stays fully visible for holdMs after it
// was last heard, then fades out over fadeMs and is removed by the page.
ListItem {
    id: row

    property string sciName: ""
    property string commonLocal: ""
    property string commonEn: ""
    property real confidence: 0
    property string imagePath: ""
    // Epoch milliseconds (~1.8e12) overflow a 32-bit QML int; use real.
    property real lastSeenMs: 0
    property real ageMs: 0
    property int holdMs: 8000
    property int fadeMs: 2000
    property bool menuActive: false

    contentHeight: Theme.itemSizeLarge
    opacity: ageMs < holdMs ? 1.0 : Math.max(0, 1.0 - (ageMs - holdMs) / fadeMs)
    Behavior on opacity {
        enabled: !row.menuActive
        NumberAnimation { duration: 1000; easing.type: Easing.InOutQuad }
    }

    Timer {
        interval: 1000
        running: !row.menuActive && Qt.application.active
        repeat: true
        triggeredOnStart: true
        onTriggered: row.ageMs = Date.now() - row.lastSeenMs
    }

    SpeciesTile {
        id: tile
        x: Theme.horizontalPageMargin
        anchors.verticalCenter: parent.verticalCenter
        width: Theme.itemSizeMedium
        sciName: row.sciName
        imagePath: row.imagePath
        highlighted: row.highlighted
    }

    Column {
        anchors {
            left: tile.right; leftMargin: Theme.paddingLarge
            right: pct.left; rightMargin: Theme.paddingMedium
            verticalCenter: parent.verticalCenter
        }
        Label {
            width: parent.width
            truncationMode: TruncationMode.Fade
            color: row.highlighted ? Theme.highlightColor : Theme.primaryColor
            text: F.displayName(row.commonLocal, row.commonEn, row.sciName)
        }
        Label {
            width: parent.width
            truncationMode: TruncationMode.Fade
            font.pixelSize: Theme.fontSizeExtraSmall
            font.italic: true
            color: row.highlighted ? Theme.secondaryHighlightColor : Theme.secondaryColor
            text: row.sciName
        }
    }

    Label {
        id: pct
        anchors {
            right: parent.right; rightMargin: Theme.horizontalPageMargin
            verticalCenter: parent.verticalCenter
        }
        font.pixelSize: Theme.fontSizeSmall
        color: F.confidenceColor(row.confidence, Theme.colorScheme === Theme.DarkOnLight)
        text: F.percent(row.confidence)
    }
}
