import QtQuick 2.0
import Sailfish.Silica 1.0

// One live detection: local name + English + Latin, free image,
// confidence meter + colour. Stays after the song ends, then fades slowly.
// The pinned "Currently hearing" card sets pinned: true and gets its age from
// BirdNet.currentElapsedMs (8 s visible + 2 s fade, 10 s total).
ListItem {
    id: card
    property string cardSci: ""
    property string cardLocal: ""
    property string cardEn: ""
    property double cardConf: 0
    property string cardTime: ""
    property string cardImage: ""
    // Epoch milliseconds (~1.8e12) overflow a 32-bit QML int, which made
    // previous-list cards compute a garbage age and render invisible while
    // still taking up space. Use real (double) for both.
    property real ageMs: 0
    property real lastSeenMs: 0
    property int holdMs: 8000
    property int fadeMs: 2000
    property bool menuActive: false
    property bool pinned: false

    contentHeight: Math.max(thumbBox.height, textCol.height) + 2 * Theme.paddingMedium

    // Fade logic: full opacity while heard recently, then slow fade.
    opacity: ageMs < holdMs ? 1.0 : Math.max(0, 1.0 - (ageMs - holdMs) / fadeMs)
    // Disable the animation while the pulley menu is open: animating several
    // cards under Silica's dimmer is needless GPU work during the drag.
    Behavior on opacity {
        enabled: !card.menuActive
        NumberAnimation { duration: 1200; easing.type: Easing.InOutQuad }
    }

    // Previous-list cards recompute their age from lastSeenMs every tick.
    // The pinned card is driven by the engine's debounce clock instead.
    Timer {
        interval: 1000
        running: !card.pinned && !card.menuActive && Qt.application.active
        repeat: true; triggeredOnStart: true
        onTriggered: card.ageMs = Date.now() - card.lastSeenMs
    }

    Row {
        x: Theme.horizontalPageMargin
        width: parent.width - 2 * Theme.horizontalPageMargin
        spacing: Theme.paddingMedium
        anchors.verticalCenter: parent.verticalCenter

        Rectangle {
            id: thumbBox
            width: Theme.itemSizeMedium; height: Theme.itemSizeMedium
            radius: Theme.paddingSmall
            color: Theme.rgba(Theme.secondaryHighlightColor, 0.15)
            Image {
                anchors.fill: parent
                fillMode: Image.PreserveAspectCrop
                smooth: true
                source: BirdNet.fileUrl(card.cardImage)
                asynchronous: true
                visible: status === Image.Ready
            }
            TaxonGlyph {
                anchors.centerIn: parent
                visible: card.cardImage === ""
                taxon: BirdNet.taxonGroup(card.cardSci)
            }
        }

        Column {
            id: textCol
            width: parent.width - thumbBox.width - Theme.paddingMedium
            spacing: Theme.paddingSmall

            Label {
                width: parent.width
                truncationMode: TruncationMode.Fade
                font.pixelSize: Theme.fontSizeMedium
                color: Theme.primaryColor
                text: card.cardLocal !== "" ? card.cardLocal : card.cardEn
            }
            Label {
                width: parent.width
                truncationMode: TruncationMode.Fade
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryColor
                font.italic: true
                text: card.cardSci
            }
            Label {
                width: parent.width
                truncationMode: TruncationMode.Fade
                visible: card.cardEn !== "" && card.cardEn !== card.cardLocal
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: card.cardEn
            }
            ConfidenceBar {
                width: parent.width
                confidence: card.cardConf
            }
        }
    }
}
