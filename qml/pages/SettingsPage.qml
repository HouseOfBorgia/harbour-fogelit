import QtQuick 2.0
import Sailfish.Silica 1.0
import "../components"

Page {
    id: root
    allowedOrientations: Orientation.All

    function localStatus() {
        if (!BirdNet.geoFilterEnabled) return qsTr("Off: all species are considered equally.")
        if (BirdNet.geoActive)
            return BirdNet.manualUse ? qsTr("On, using the place you entered.")
                                     : qsTr("On, using your location.")
        if (!BirdNet.useLocation && !BirdNet.manualUse)
            return qsTr("Waiting: turn on location or enter a place.")
        if (!BirdNet.modelReady) return qsTr("Waiting for the bird library.")
        return qsTr("Waiting for your location.")
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: col.height + Theme.paddingLarge

        PullDownMenu {
            MenuItem {
                text: qsTr("About Fogelit")
                onClicked: pageStack.animatorPush(Qt.resolvedUrl("AboutPage.qml"))
            }
        }

        Column {
            id: col
            width: parent.width

            PageHeader { title: qsTr("Settings") }

            // --- Bird library (only interesting until it is installed) ---
            Column {
                width: parent.width
                visible: !BirdNet.modelReady
                spacing: Theme.paddingMedium

                SectionHeader { text: qsTr("Bird library") }
                Label {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2 * Theme.horizontalPageMargin
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSizeSmall
                    color: Theme.secondaryHighlightColor
                    text: qsTr("Fogelit needs the BirdNET library once, about 77 MB. After that everything runs on your phone.")
                }
                Button {
                    anchors.horizontalCenter: parent.horizontalCenter
                    preferredWidth: Theme.buttonWidthLarge
                    enabled: !BirdNet.downloading && !BirdNet.importing
                    text: BirdNet.downloading ? qsTr("Downloading…") : qsTr("Download bird library")
                    onClicked: BirdNet.downloadModel()
                }
                ProgressBar {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2 * Theme.horizontalPageMargin
                    visible: BirdNet.downloading
                    minimumValue: 0; maximumValue: 1
                    value: BirdNet.downloadProgress
                    valueText: Math.round(value * 100) + " %"
                }
                Label {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2 * Theme.horizontalPageMargin
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: Theme.secondaryColor
                    text: BirdNet.downloadStatus
                }
                ManualImportSection { }
            }

            // --- Recognition ----------------------------------------------
            SectionHeader { text: qsTr("Recognition") }
            TextSwitch {
                text: qsTr("Only show birds")
                description: qsTr("Hide insects, frogs, mammals and human sounds.")
                checked: BirdNet.onlyBirds
                onClicked: BirdNet.onlyBirds = checked
            }
            Slider {
                width: parent.width
                label: qsTr("Minimum confidence")
                minimumValue: 0.05; maximumValue: 0.9; stepSize: 0.05
                value: BirdNet.threshold
                valueText: Math.round(value * 100) + " %"
                onReleased: BirdNet.threshold = value
            }
            Hint {
                text: qsTr("Birds below this are not shown or saved. Lower it to catch more, raise it for fewer mistakes.")
            }
            Slider {
                width: parent.width
                label: qsTr("Sensitivity")
                minimumValue: 0.5; maximumValue: 1.5; stepSize: 0.1
                value: BirdNet.sensitivity
                valueText: value.toFixed(1)
                onReleased: BirdNet.sensitivity = value
            }
            Hint {
                text: qsTr("Higher values pick up quieter and more distant song.")
            }

            // --- Local species --------------------------------------------
            SectionHeader { text: qsTr("Local species") }
            TextSwitch {
                text: qsTr("Prefer local species")
                description: qsTr("Ranks birds that live where you are at this time of year first. Works offline. Recordings you analyse always skip this.")
                checked: BirdNet.geoFilterEnabled
                onClicked: BirdNet.geoFilterEnabled = checked
            }
            ComboBox {
                id: geoStrengthCombo
                width: parent.width
                enabled: BirdNet.geoFilterEnabled
                label: qsTr("Strength")
                description: currentIndex === 1
                             ? qsTr("Hides birds that are very unlikely here now.")
                             : qsTr("Moves unlikely birds down but still shows them. Best for rare visitors.")
                // Sailfish Silica ComboBox uses a ContextMenu, not Qt's model.
                menu: ContextMenu {
                    MenuItem { text: qsTr("Balanced") }
                    MenuItem { text: qsTr("Strict") }
                }
                currentIndex: Math.max(0, BirdNet.geoMode - 1)
                onCurrentIndexChanged: {
                    if (currentIndex >= 0 && BirdNet.geoFilterEnabled
                            && BirdNet.geoMode !== currentIndex + 1)
                        BirdNet.geoMode = currentIndex + 1
                }
                Connections {
                    target: BirdNet
                    onGeoModeChanged: {
                        var idx = Math.max(0, BirdNet.geoMode - 1)
                        if (geoStrengthCombo.currentIndex !== idx)
                            geoStrengthCombo.currentIndex = idx
                    }
                }
            }
            TextSwitch {
                text: qsTr("Use location")
                description: qsTr("Your position stays on the phone and is saved with each observation.")
                checked: BirdNet.useLocation
                onClicked: BirdNet.useLocation = checked
            }
            TextSwitch {
                text: qsTr("Use time of year")
                description: qsTr("Helps rule out birds that are away for the season. Saved with each observation.")
                checked: BirdNet.useDate
                onClicked: BirdNet.useDate = checked
            }
            TextSwitch {
                text: qsTr("Enter a place instead")
                description: qsTr("For recordings made somewhere else.")
                checked: BirdNet.manualUse
                onClicked: BirdNet.manualUse = checked
            }
            Row {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                spacing: Theme.paddingMedium
                visible: BirdNet.manualUse
                TextField {
                    width: (parent.width - parent.spacing) / 2
                    textLeftMargin: 0
                    label: qsTr("Latitude")
                    text: BirdNet.manualLat.toFixed(4)
                    validator: DoubleValidator { bottom: -90; top: 90 }
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    EnterKey.iconSource: "image://theme/icon-m-enter-accept"
                    EnterKey.onClicked: {
                        if (!isNaN(Number(text))) BirdNet.manualLat = Number(text)
                        focus = false
                    }
                }
                TextField {
                    width: (parent.width - parent.spacing) / 2
                    textLeftMargin: 0
                    label: qsTr("Longitude")
                    text: BirdNet.manualLon.toFixed(4)
                    validator: DoubleValidator { bottom: -180; top: 180 }
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    EnterKey.iconSource: "image://theme/icon-m-enter-accept"
                    EnterKey.onClicked: {
                        if (!isNaN(Number(text))) BirdNet.manualLon = Number(text)
                        focus = false
                    }
                }
            }
            Hint {
                color: Theme.highlightColor
                text: root.localStatus()
            }

            // --- Microphone -----------------------------------------------
            SectionHeader { text: qsTr("Microphone") }
            TextSwitch {
                text: qsTr("Reduce low rumble")
                description: qsTr("Filters out wind, traffic and handling noise below the cutoff.")
                checked: AudioCapture.hpfEnabled
                onClicked: AudioCapture.hpfEnabled = checked
            }
            Slider {
                width: parent.width
                visible: AudioCapture.hpfEnabled
                label: qsTr("Cutoff")
                minimumValue: 200; maximumValue: 2000; stepSize: 50
                value: AudioCapture.hpfCutoffHz
                valueText: Math.round(value) + " Hz"
                onReleased: AudioCapture.hpfCutoffHz = Math.round(value)
            }

            // --- Online and storage ---------------------------------------
            SectionHeader { text: qsTr("Online and storage") }
            TextSwitch {
                text: qsTr("Online details")
                description: qsTr("Fetch Wikipedia summaries and photos. Recognition always stays on your phone.")
                checked: Wiki.onlineLookups
                onClicked: Wiki.onlineLookups = checked
            }
            TextSwitch {
                text: qsTr("Show photos")
                description: qsTr("Show saved bird photos. New photos are only fetched with online details on.")
                checked: Wiki.showImages
                onClicked: Wiki.showImages = checked
            }
            TextSwitch {
                text: qsTr("Save audio clips")
                description: BirdNet.saveDetections
                             ? qsTr("A 3-second clip of each observation goes to Documents/harbour-fogelit/recordings. Clips use storage; delete old ones there.")
                             : qsTr("Keep a 3-second clip of each observation in Documents.")
                checked: BirdNet.saveDetections
                onClicked: BirdNet.saveDetections = checked
            }

            Item { width: 1; height: Theme.paddingLarge }

            LinkItem {
                icon: "image://theme/icon-m-about"
                text: qsTr("About Fogelit")
                onClicked: pageStack.animatorPush(Qt.resolvedUrl("AboutPage.qml"))
            }
        }
        VerticalScrollDecorator {}
    }

    Component.onCompleted: {
        if (SelftestOpenSettings)
            console.log("[selftest] SettingsPage opened")
    }
}
