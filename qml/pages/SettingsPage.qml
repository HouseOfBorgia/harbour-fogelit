import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Pickers 1.0

Page {
    id: root
    allowedOrientations: Orientation.All

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: col.height + Theme.paddingLarge

        Column {
            id: col
            width: parent.width
            spacing: Theme.paddingMedium
            PageHeader { title: qsTr("Settings") }

            SectionHeader { text: qsTr("BirdNET model (offline)") }
            DetailItem {
                label: qsTr("Status")
                value: BirdNet.downloadStatus
            }
            ProgressBar {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: BirdNet.downloadProgress > 0 && BirdNet.downloadProgress < 1
                minimumValue: 0; maximumValue: 1
                value: BirdNet.downloadProgress
            }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !BirdNet.modelReady
                enabled: !BirdNet.downloading
                text: qsTr("Download model (~77 MB)")
                onClicked: BirdNet.downloadModel()
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("The download is checksum-verified. After it is installed, everything runs locally — no audio ever leaves your phone.")
            }

            SectionHeader { text: qsTr("Import from browser download") }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("Copy both exact V3 files into %1, then verify them here. The app checks size and SHA-256 before copying them into its private store.").arg(BirdNet.stagingDir)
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
                visible: !BirdNet.modelReady
                enabled: !BirdNet.importing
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
                    : (BirdNet.stagedModelsAvailable ? qsTr("Both files found.") : qsTr("Staged files not found yet."))
            }

            SectionHeader { text: qsTr("Recognition") }
            DetailItem {
                label: qsTr("Engine")
                value: BirdNet.backend // litert | unavailable | mock (selftest only)
            }
            TextSwitch {
                text: qsTr("Only show birds")
                description: qsTr("BirdNET V3 also recognises insects, mammals, amphibians and human sounds. Hide those classes from the live view and journal so bird detections are easier to spot.")
                checked: BirdNet.onlyBirds
                onClicked: BirdNet.onlyBirds = checked
            }
            TextSwitch {
                text: qsTr("Use date")
                description: qsTr("Supplies the week number to the offline location and season filter, and is stored with journal rows.")
                checked: BirdNet.useDate
                onClicked: BirdNet.useDate = checked
            }
            TextSwitch {
                text: qsTr("Use location")
                description: qsTr("Supplies GPS coordinates to the offline location and season filter, and is stored with journal rows.")
                checked: BirdNet.useLocation
                onClicked: BirdNet.useLocation = checked
            }
            TextSwitch {
                text: qsTr("Manual position")
                description: qsTr("Type coordinates instead of GPS — for analysing recordings from other places.")
                checked: BirdNet.manualUse
                onClicked: BirdNet.manualUse = checked
            }
            Row {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                spacing: Theme.paddingMedium
                visible: BirdNet.manualUse
                TextField {
                    id: latField
                    width: (parent.width - parent.spacing) / 2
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
                    id: lonField
                    width: (parent.width - parent.spacing) / 2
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
            SectionHeader { text: qsTr("Location & season filter") }
            TextSwitch {
                text: qsTr("Geo/date filter")
                description: qsTr("Turn the offline location and season filter off without losing the selected strength. Uploaded WAV files always bypass this filter because their origin is unknown.")
                checked: BirdNet.geoFilterEnabled
                onClicked: BirdNet.geoFilterEnabled = checked
            }
            DetailItem {
                label: qsTr("Status")
                value: BirdNet.fileAnalysisGeoOverride
                       ? qsTr("Bypassed for uploaded WAV")
                       : BirdNet.geoStatus
            }
            ComboBox {
                id: geoStrengthCombo
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                enabled: BirdNet.geoFilterEnabled
                label: qsTr("Filter strength")
                description: qsTr("Balanced re-ranks unlikely local candidates. Strict applies the official 0.15 plausibility threshold. The switch above turns the filter completely off.")
                // Sailfish Silica ComboBox uses a ContextMenu, not Qt's model.
                menu: ContextMenu {
                    MenuItem { text: qsTr("Balanced") }
                    MenuItem { text: qsTr("Strict") }
                }
                currentIndex: Math.max(0, BirdNet.geoMode - 1)
                onCurrentIndexChanged: {
                    if (currentIndex >= 0 && BirdNet.geoMode !== currentIndex + 1)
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
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("The official BirdNET Geomodel V3.0.4 is bundled with the app. It runs fully offline from latitude, longitude and week — no network, no new permission. %1 acoustic classes have a Geomodel counterpart; the rest are left unchanged.").arg(BirdNet.geoMappedSpecies)
            }
            Slider {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                label: qsTr("Confidence threshold")
                minimumValue: 0.05; maximumValue: 0.9; stepSize: 0.05
                value: BirdNet.threshold
                valueText: Math.round(value * 100) + "%"
                onReleased: BirdNet.threshold = value
            }
            Slider {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                label: qsTr("Sensitivity")
                minimumValue: 0.5; maximumValue: 1.5; stepSize: 0.1
                value: BirdNet.sensitivity
                valueText: value.toFixed(1)
                onReleased: BirdNet.sensitivity = value
            }
            TextSwitch {
                text: qsTr("Online lookups")
                description: qsTr("Off by default. When on, Wikipedia summaries and Commons images use the Internet; recognition stays local.")
                checked: Wiki.onlineLookups
                onClicked: Wiki.onlineLookups = checked
            }
            TextSwitch {
                text: qsTr("Show bird images")
                description: qsTr("Use locally cached images. New images are only fetched when online lookups are enabled.")
                checked: Wiki.showImages
                onClicked: Wiki.showImages = checked
            }
            TextSwitch {
                text: qsTr("Save audio per detection")
                description: qsTr("Keep the 3 s WAV of every detection in Documents/harbour-fogelit/recordings.")
                checked: BirdNet.saveDetections
                onClicked: BirdNet.saveDetections = checked
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: BirdNet.saveDetections
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("Warning: saved recordings consume storage — clean up Documents/harbour-fogelit/recordings yourself.")
            }

            SectionHeader { text: qsTr("High-pass filter (noise)") }
            TextSwitch {
                text: qsTr("Reduce background rumble")
                description: qsTr("High-pass filter cuts wind, traffic and handling noise.")
                checked: AudioCapture.hpfEnabled
                onClicked: AudioCapture.hpfEnabled = checked
            }
            Slider {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                enabled: AudioCapture.hpfEnabled
                label: qsTr("Cutoff frequency")
                minimumValue: 200; maximumValue: 2000; stepSize: 50
                value: AudioCapture.hpfCutoffHz
                valueText: Math.round(value) + " Hz"
                onReleased: AudioCapture.hpfCutoffHz = Math.round(value)
            }

            SectionHeader { text: qsTr("File analysis mode") }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("To analyse a playback instead of live audio: stop listening, then use Choose file to pick a WAV under Documents (any rate, 8/16/24/32-bit PCM; max 10 minutes). Uploaded recordings bypass the geo/date filter.")
            }
            TextField {
                id: fileField
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                placeholderText: qsTr("dawn.wav")
                label: qsTr("WAV file")
                EnterKey.iconSource: "image://theme/icon-m-enter-accept"
                EnterKey.onClicked: analyseBtn.clicked()
            }
            Label {
                id: fileErrorLabel
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: text !== ""
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.paddingMedium
                Button {
                    text: qsTr("Choose file…")
                    onClicked: pageStack.push(filePickerComponent)
                }
                Button {
                    id: analyseBtn
                    enabled: BirdNet.modelReady && fileField.text !== ""
                             && !BirdNet.listening && !AudioCapture.fileAnalysisBusy
                    text: AudioCapture.fileAnalysisBusy ? qsTr("Decoding…") : qsTr("Analyse file")
                    onClicked: {
                        fileErrorLabel.text = ""
                        BirdNet.prepareFileAnalysis(true)
                        var err = AudioCapture.feedFileBuffer(fileField.text)
                        if (err !== "") {
                            fileErrorLabel.text = err
                            BirdNet.stop()
                        }
                    }
                }
            }
            Component {
                id: filePickerComponent
                FilePickerPage {
                    nameFilters: [ "*.wav", "*.WAV" ]
                    onSelectedContentPropertiesChanged: {
                        fileField.text = selectedContentProperties.filePath
                        fileErrorLabel.text = ""
                    }
                }
            }

            SectionHeader { text: qsTr("Language") }
            DetailItem {
                label: qsTr("Bird names in")
                value: BirdNet.uiLocale
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("Names follow the phone language automatically, always shown together with English and Latin.")
            }

            SectionHeader { text: qsTr("Privacy") }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("Recognition runs entirely on your phone. Date and position are used only by the bundled offline Geomodel to re-rank likely local species, and are stored with journal rows. Wikipedia lookups are opt-in and off by default.")
            }
        }
        VerticalScrollDecorator {}
    }

    Connections {
        target: AudioCapture
        onFileAnalysisFinished: {
            if (!ok) {
                fileErrorLabel.text = message
                BirdNet.stop()
            } else {
                fileErrorLabel.text = message
            }
        }
        onFileAnalysisComplete: {
            fileErrorLabel.text = qsTr("Analysis complete")
        }
    }
    Connections {
        target: BirdNet
        onImportFinished: {
            if (!ok) fileErrorLabel.text = message
        }
    }

    Component.onCompleted: {
        if (SelftestOpenSettings)
            console.log("[selftest] SettingsPage opened")
    }
}
