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

    readonly property real bigR: Math.round(Math.min(width, height) * 0.24)
    readonly property real pad: Theme.paddingLarge
    // How far above the bottom edge content must stay so that, at its left
    // margin, it clears the big bottom-left curve by paddingSmall.
    readonly property real safeBottom: {
        var r = bigR
        var inset = Math.max(0, pad - Theme.paddingSmall)
        return Math.max(pad, Math.ceil(r - Math.sqrt(Math.max(0, r * r - (r - inset) * (r - inset)))))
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
        anchors.margins: panel.pad
        anchors.bottomMargin: panel.safeBottom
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
        anchors.margins: panel.pad
        anchors.bottomMargin: panel.safeBottom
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
            width: Math.round(Math.min(parent.height * 0.44, parent.width * 0.42))
            // Concentric with the panel's top-right curve.
            bigRadius: Math.max(width * 0.25, panel.bigR - panel.pad)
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
