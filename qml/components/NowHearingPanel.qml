import QtQuick 2.0
import Sailfish.Silica 1.0
import "../js/fogelit.js" as F

// The stage of the main page, in the shape of the app icon's leaf.
// Idle: a live waveform and one line of guidance. While a bird is heard:
// its picture, names and confidence. Tapping a bird opens its details.
Item {
    id: panel

    // Pulley menu open: freeze animations and the waveform.
    property bool menuActive: false
    property bool showDetection: false
    property real fadeFactor: 1

    property string sciName: ""
    property string commonLocal: ""
    property string commonEn: ""
    property real confidence: 0
    property string imagePath: ""

    property bool live: false
    property string hint: ""

    signal openDetails()

    // Dark tints weigh more on light ambiences.
    readonly property real _tint: Theme.colorScheme === Theme.DarkOnLight ? 0.55 : 1.0

    readonly property real bigR: Math.round(Math.min(width, height) * 0.2)
    // Inner padding from the straight edges.
    readonly property real inset: 2 * Theme.paddingLarge
    // Bottom padding: lifts the content until its bottom-left corner (the
    // confidence meter's end) is 3/4 of the inner padding away from the big
    // bottom-left curve, so the meter never crowds the leaf's edge.
    readonly property real bottomInset: {
        var r = bigR
        var dx = r - inset
        if (dx <= 0) return inset
        var reach = r - 0.75 * inset
        if (reach <= dx) return Math.max(inset, r)
        return Math.max(inset, Math.ceil(r - Math.sqrt(reach * reach - dx * dx)))
    }

    Leaf {
        anchors.fill: parent
        bigRadius: panel.bigR
        smallRadius: Theme.paddingMedium
        // Frosted, neutral surface so it suits every ambience; the edge
        // carries the ambience colour. Over the wallpaper translucency
        // comes out roughly squared, hence the seemingly high alphas.
        colorA: mouse.pressed ? Theme.rgba(Theme.highlightColor, 0.5)
                              : Theme.rgba(Theme.primaryColor, 0.3 * panel._tint)
        colorB: mouse.pressed ? Theme.rgba(Theme.highlightColor, 0.35)
                              : Theme.rgba(Theme.primaryColor, 0.14 * panel._tint)
        borderColor: Theme.rgba(Theme.highlightColor, 0.6)
        borderWidth: Math.max(1, Math.round(Theme.paddingSmall / 3))
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: panel.showDetection
        onClicked: panel.openDetails()
    }

    // --- Idle: waveform + guidance -------------------------------------
    Item {
        id: idleLayer
        anchors.fill: parent
        anchors.margins: panel.inset
        anchors.bottomMargin: panel.bottomInset
        opacity: panel.showDetection ? 0 : 1
        visible: opacity > 0
        Behavior on opacity {
            enabled: !panel.menuActive
            FadeAnimation { duration: 400 }
        }

        LiveWaveform {
            id: wave
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -hintLabel.height / 2
            width: parent.width
            height: Math.round(parent.height * 0.42)
            running: panel.live && Qt.application.active && !panel.menuActive
            level: AudioCapture.level
        }

        Label {
            id: hintLabel
            anchors {
                left: parent.left; right: parent.right
                bottom: parent.bottom
            }
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryHighlightColor
            text: panel.hint
        }
    }

    // --- A bird is singing ----------------------------------------------
    Item {
        id: birdLayer
        anchors.fill: parent
        anchors.margins: panel.inset
        anchors.bottomMargin: panel.bottomInset
        opacity: panel.showDetection ? panel.fadeFactor : 0
        visible: opacity > 0
        Behavior on opacity {
            enabled: !panel.menuActive
            FadeAnimation { duration: 400 }
        }

        Label {
            anchors {
                left: parent.left
                right: tile.left; rightMargin: Theme.paddingMedium
                top: parent.top
            }
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.highlightColor
            truncationMode: TruncationMode.Fade
            text: qsTr("Singing now")
        }

        SpeciesTile {
            id: tile
            anchors { top: parent.top; right: parent.right }
            // A true leaf like the list thumbnails; its curve is never tighter
            // than the panel's (radius ≥ bigR - inset), so the gap only grows.
            width: Math.round(Math.min(parent.height * 0.44, parent.width * 0.4))
            sciName: panel.sciName
            imagePath: panel.imagePath
            highlighted: mouse.pressed
        }

        Column {
            anchors {
                left: parent.left; right: parent.right
                bottom: parent.bottom
            }
            spacing: Theme.paddingSmall

            Label {
                width: parent.width
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font.family: Theme.fontFamilyHeading
                font.pixelSize: Theme.fontSizeExtraLarge
                color: mouse.pressed ? Theme.highlightColor : Theme.primaryColor
                text: F.displayName(panel.commonLocal, panel.commonEn, panel.sciName)
            }
            Label {
                width: parent.width
                truncationMode: TruncationMode.Fade
                font.pixelSize: Theme.fontSizeSmall
                font.italic: true
                color: Theme.secondaryColor
                text: panel.sciName
            }
            Label {
                width: parent.width
                visible: text !== ""
                truncationMode: TruncationMode.Fade
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: F.otherName(panel.commonLocal, panel.commonEn)
            }
            Item { width: 1; height: Theme.paddingSmall }
            ConfidenceMeter {
                width: parent.width
                confidence: panel.confidence
            }
        }
    }
}
