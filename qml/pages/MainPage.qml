import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Pickers 1.0
import QtPositioning 5.2
import "../components"

Page {
    id: root
    allowedOrientations: Orientation.All

    // "Also heard" rows, newest first.
    // Roles: sciName, commonLocal, commonEn, confidence, timestamp, lastSeenMs, imagePath
    ListModel { id: previousModel }

    property bool modelReady: BirdNet.modelReady
    // Live-card lifetime: 8 s fully visible + 2 s fade = 10 s total.
    property int holdMs: 8000
    property int fadeMs: 2000
    property date currentDate: new Date()
    property var pinnedDetection: null
    // True while the pulley menu is being dragged/open. Continuous UI work is
    // suspended in this state: on some devices animating the whole page under
    // Silica's pulley dimmer made the compositor drop frames and kill apps.
    property bool menuActive: false
    property bool resumeAfterMenu: false
    // One ordered queue: live detections and current-species changes must
    // replay in the order the engine emitted them, or a species can land in
    // the wrong list after the pulley menu closes.
    property var pendingEvents: []
    // Navigation started from a pull-down is deferred until its close
    // animation finishes; pushing during it fails with "operation in progress".
    property var pendingNavigation: null
    property string uploadWavPath: ""
    property string uploadName: ""
    property string fileStatus: ""

    function openPage(page, props) {
        if (pullMenu.active || root.menuActive) {
            root.pendingNavigation = { "page": page, "props": props || {} }
            return
        }
        pageStack.push(page, props || {})
    }

    function flushPendingNavigation() {
        if (!root.pendingNavigation) return
        var nav = root.pendingNavigation
        root.pendingNavigation = null
        root.openPage(nav.page, nav.props)
    }

    function visibleDetection(sci) {
        return !BirdNet.onlyBirds || BirdNet.isBird(sci)
    }

    function toggleListening() {
        if (BirdNet.fileAnalysis || BirdNet.listening) BirdNet.stop()
        else BirdNet.start()
    }

    function analyseUploadedWav(path) {
        if (path === "" || !BirdNet.modelReady) return
        root.fileStatus = ""
        if (BirdNet.listening || BirdNet.fileAnalysis) BirdNet.stop()
        // Recordings have no trustworthy date/place: bypass the geo prior.
        BirdNet.prepareFileAnalysis(true)
        var err = AudioCapture.feedFileBuffer(path)
        if (err !== "") {
            root.fileStatus = err
            BirdNet.stop()
        } else {
            var name = path.substring(path.lastIndexOf("/") + 1)
            root.uploadName = name
            root.fileStatus = qsTr("Analysing %1").arg(name)
        }
    }

    function removeFromPrevious(sci) {
        for (var j = previousModel.count - 1; j >= 0; j--) {
            if (previousModel.get(j).sciName === sci) previousModel.remove(j)
        }
    }

    function upsertPrevious(sci, local, en, conf, ts) {
        if (sci === "" || sci === BirdNet.currentSciName || !root.visibleDetection(sci)) return
        var now = Date.now()
        for (var i = 0; i < previousModel.count; i++) {
            if (previousModel.get(i).sciName === sci) {
                previousModel.remove(i)
                break
            }
        }
        previousModel.insert(0, {
            "sciName": sci, "commonLocal": local, "commonEn": en,
            "confidence": conf, "timestamp": ts, "lastSeenMs": now,
            "imagePath": Wiki.cachedImage(sci)
        })
        while (previousModel.count > 6) previousModel.remove(previousModel.count - 1)
    }

    // The cover and the pinned card follow the engine's debounced choice.
    // A rival must stay on top for 3 s before it gets here; the same species
    // refreshes immediately and cancels a pending switch.
    function applyCurrent(sci, local, en, conf, ts) {
        var old = root.pinnedDetection
        if (old && old.sci !== "" && sci !== "" && old.sci !== sci) {
            // Only a species displaced by a *different* new champion joins
            // "Previously heard". A bird that simply finished its 10 s
            // lifetime (sci === "") just fades out; re-adding it here made a
            // lone species reappear in the previous list after expiring.
            upsertPrevious(old.sci, old.local, old.en, old.conf, old.ts)
        }
        if (sci === "" || !root.visibleDetection(sci)) {
            root.pinnedDetection = null
        } else {
            root.pinnedDetection = { sci: sci, local: local, en: en, conf: conf, ts: ts }
            removeFromPrevious(sci)
        }
    }

    function flushPending() {
        while (pendingEvents.length > 0) {
            var e = pendingEvents.shift()
            if (e[0] === "current") applyCurrent(e[1], e[2], e[3], e[4], e[5])
            else upsertPrevious(e[1], e[2], e[3], e[4], e[5])
        }
    }

    // Main state line under the panel.
    function stateText() {
        if (!BirdNet.modelReady) return qsTr("Not set up yet")
        if (AudioCapture.micInUse || BirdNet.captureError !== "")
            return qsTr("Microphone in use")
        if (BirdNet.fileAnalysis) {
            if (AudioCapture.fileAnalysisBusy) return qsTr("Opening recording…")
            return qsTr("Analysing recording, %1 %").arg(Math.round(AudioCapture.fileProgress * 100))
        }
        return BirdNet.listening ? qsTr("Listening") : qsTr("Paused")
    }

    // Second line: what shapes the results right now.
    function contextText() {
        if (!BirdNet.modelReady) return qsTr("Download the bird library once to start")
        if (AudioCapture.micInUse || BirdNet.captureError !== "")
            return qsTr("Close the other app using it, then tap play")
        if (root.fileStatus !== "" && !BirdNet.listening) return root.fileStatus
        if (BirdNet.fileAnalysis && BirdNet.fileAnalysisGeoOverride)
            return qsTr("Recordings are checked against all species")
        if (!BirdNet.geoFilterEnabled) return qsTr("Considering species worldwide")
        if (BirdNet.geoActive)
            return BirdNet.manualUse ? qsTr("Tuned to your chosen place and the season")
                                     : qsTr("Tuned to your location and the season")
        if (!BirdNet.useLocation && !BirdNet.manualUse)
            return qsTr("Turn on location to prefer local species")
        return qsTr("Waiting for your location…")
    }

    function panelHint() {
        if (!BirdNet.modelReady) return qsTr("Fogelit needs the BirdNET library once. After that it works without a network.")
        if (AudioCapture.micInUse || BirdNet.captureError !== "")
            return qsTr("Another app is using the microphone")
        if (BirdNet.fileAnalysis) return qsTr("Birds found in the recording appear here")
        if (BirdNet.listening) return qsTr("Hold your phone towards the song")
        return qsTr("Tap play to start listening")
    }

    function openDetails(sci, local, en, conf) {
        pageStack.push(Qt.resolvedUrl("DetailPage.qml"), {
            sciName: sci, commonLocal: local, commonEn: en, confidence: conf
        })
    }

    PositionSource {
        id: gps
        // Background listening is allowed while the app is covered, but GPS
        // is only updated while active to avoid needless power drain.
        active: BirdNet.useLocation && Qt.application.active
        updateInterval: 10000
        onPositionChanged: {
            if (position.coordinate.isValid) {
                BirdNet.setPosition(position.coordinate.latitude,
                                    position.coordinate.longitude)
            }
        }
    }

    Connections {
        target: BirdNet
        onLiveDetection: {
            if (root.menuActive) {
                if (root.pendingEvents.length < 32)
                    root.pendingEvents.push(["live", sciName, commonLocal, commonEn, confidence, timestamp])
                return
            }
            upsertPrevious(sciName, commonLocal, commonEn, confidence, timestamp)
        }
        onCurrentDetectionUpdated: {
            if (root.menuActive) {
                if (root.pendingEvents.length < 32)
                    root.pendingEvents.push(["current", sciName, commonLocal, commonEn, confidence, timestamp])
                return
            }
            applyCurrent(sciName, commonLocal, commonEn, confidence, timestamp)
        }
        onListeningChanged: {
            if (BirdNet.listening) root.fileStatus = ""
        }
        onModelReadyChanged: {
            if (BirdNet.modelReady && !BirdNet.listening && !BirdNet.fileAnalysis)
                BirdNet.start()
        }
        onOnlyBirdsChanged: {
            if (!BirdNet.onlyBirds) return
            for (var i = previousModel.count - 1; i >= 0; i--) {
                if (!BirdNet.isBird(previousModel.get(i).sciName))
                    previousModel.remove(i)
            }
            if (root.pinnedDetection && !BirdNet.isBird(root.pinnedDetection.sci))
                root.pinnedDetection = null
        }
    }
    Connections {
        target: AudioCapture
        onFileAnalysisFinished: {
            if (!ok) {
                root.fileStatus = message
                BirdNet.stop()
            } else {
                // The engine's message carries the full path; the name is enough.
                root.fileStatus = root.uploadName !== ""
                        ? qsTr("Analysing %1").arg(root.uploadName) : ""
            }
        }
        onFileAnalysisComplete: {
            root.fileStatus = root.uploadName !== ""
                    ? qsTr("Finished analysing %1").arg(root.uploadName)
                    : qsTr("Finished analysing the recording")
        }
    }
    Connections {
        target: Wiki
        onImageReady: {
            if (sciName === BirdNet.currentSciName) root.imageEpoch++
            for (var i = 0; i < previousModel.count; i++) {
                if (previousModel.get(i).sciName === sciName)
                    previousModel.setProperty(i, "imagePath", localPath)
            }
        }
    }

    // Age-out timer: previous cards older than holdMs fade slowly, then are
    // removed. The pinned card is expired by the engine after 10 s.
    Timer {
        interval: 1000; running: true; repeat: true
        onTriggered: {
            root.currentDate = new Date()
            if (root.menuActive) return
            var now = Date.now()
            for (var i = previousModel.count - 1; i >= 0; i--) {
                var age = now - previousModel.get(i).lastSeenMs
                if (age > holdMs + fadeMs) previousModel.remove(i)
            }
        }
    }

    Component.onCompleted: {
        // Defer: the initial page push animation is still in progress here
        // and pageStack.push() would fail ("operation in progress").
        startTimer.start()
        if (SelftestOpenSettings) selftestSettingsTimer.start()
    }

    Timer {
        id: startTimer
        interval: 800; running: false; repeat: false
        onTriggered: {
            BirdNet.checkModel()
            if (!BirdNet.modelReady) {
                pageStack.push(Qt.resolvedUrl("FirstRunPage.qml"))
            } else {
                BirdNet.start()
            }
        }
    }
    Timer {
        id: navigationTimer
        interval: 300; running: false; repeat: false
        onTriggered: root.flushPendingNavigation()
    }
    // Emulator-only probe for the pull-down navigation fix. It enters through
    // the same "menu active -> pending -> deferred push" path as a real tap.
    Timer {
        id: selftestSettingsTimer
        interval: 2000; running: false; repeat: false
        onTriggered: {
            if (!SelftestOpenSettings) return
            root.menuActive = true
            root.openPage(Qt.resolvedUrl("SettingsPage.qml"))
            root.menuActive = false
            navigationTimer.start()
        }
    }
    Timer {
        id: uploadTimer
        interval: 300; running: false; repeat: false
        onTriggered: {
            if (root.uploadWavPath !== "") {
                var path = root.uploadWavPath
                root.uploadWavPath = ""
                root.analyseUploadedWav(path)
            }
        }
    }
    Component {
        id: uploadPickerComponent
        FilePickerPage {
            nameFilters: [ "*.wav", "*.WAV" ]
            title: qsTr("Choose a WAV recording")
            onSelectedContentPropertiesChanged: {
                if (selectedContentProperties.filePath) {
                    root.uploadWavPath = selectedContentProperties.filePath
                    uploadTimer.start()
                }
            }
        }
    }

    // Bumped when a photo arrives so the panel re-reads the image cache.
    property int imageEpoch: 0
    readonly property bool showCurrent: BirdNet.hasCurrentDetection
                                        && root.visibleDetection(BirdNet.currentSciName)

    SilicaFlickable {
        id: flick
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        PullDownMenu {
            id: pullMenu
            MenuItem {
                text: qsTr("Settings")
                onClicked: root.openPage(Qt.resolvedUrl("SettingsPage.qml"))
            }
            MenuItem {
                text: qsTr("Analyse a recording")
                enabled: BirdNet.modelReady
                onClicked: {
                    if (BirdNet.listening || BirdNet.fileAnalysis) BirdNet.stop()
                    root.fileStatus = ""
                    root.openPage(uploadPickerComponent)
                }
            }
            MenuItem {
                text: qsTr("Journal")
                onClicked: root.openPage(Qt.resolvedUrl("JournalPage.qml"))
            }
        }

        Column {
            id: column
            width: parent.width

            PageHeader { title: qsTr("Fogelit") }

            NowHearingPanel {
                id: panel
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                height: root.isPortrait
                        ? Math.round(width * 0.78)
                        : Math.max(Theme.itemSizeHuge * 2,
                                   root.height - Theme.itemSizeLarge - statusRow.height - 2 * Theme.paddingLarge)
                menuActive: root.menuActive
                showDetection: root.showCurrent
                fadeFactor: BirdNet.currentElapsedMs < root.holdMs
                            ? 1.0 : Math.max(0, 1.0 - (BirdNet.currentElapsedMs - root.holdMs) / root.fadeMs)
                sciName: BirdNet.currentSciName
                commonLocal: BirdNet.currentCommonName
                commonEn: BirdNet.currentCommonEn
                confidence: BirdNet.currentConfidence
                imagePath: {
                    root.imageEpoch
                    return Wiki.showImages ? Wiki.cachedImage(BirdNet.currentSciName) : ""
                }
                live: BirdNet.listening || BirdNet.fileAnalysis
                hint: root.panelHint()
                onOpenDetails: root.openDetails(sciName, commonLocal, commonEn, confidence)
            }

            Item {
                id: statusRow
                width: parent.width
                height: Math.max(playBox.height, statusCol.height) + 2 * Theme.paddingLarge

                Item {
                    id: playBox
                    x: Theme.horizontalPageMargin
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.itemSizeMedium
                    height: width
                    opacity: playButton.enabled ? 1.0 : Theme.opacityLow

                    Rectangle {
                        anchors.fill: parent
                        radius: width / 2
                        color: Theme.rgba(Theme.highlightColor, playButton.down ? 0.6 : 0.32)
                        border.width: Math.max(1, Math.round(Theme.paddingSmall / 3))
                        border.color: Theme.rgba(Theme.highlightColor, 0.6)
                    }
                    IconButton {
                        id: playButton
                        anchors.fill: parent
                        enabled: BirdNet.modelReady
                        icon.source: (BirdNet.listening || BirdNet.fileAnalysis)
                                     ? "image://theme/icon-m-pause" : "image://theme/icon-m-play"
                        onClicked: root.toggleListening()
                    }
                }

                Column {
                    id: statusCol
                    anchors {
                        left: playBox.right; leftMargin: Theme.paddingLarge
                        right: parent.right; rightMargin: Theme.horizontalPageMargin
                        verticalCenter: parent.verticalCenter
                    }
                    Label {
                        width: parent.width
                        truncationMode: TruncationMode.Fade
                        color: Theme.highlightColor
                        text: root.stateText()
                    }
                    Label {
                        width: parent.width
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.fontSizeExtraSmall
                        color: Theme.secondaryHighlightColor
                        text: root.contextText()
                    }
                }

                // Without the library the panel offers the way forward.
                Button {
                    id: setupButton
                    visible: !BirdNet.modelReady
                    anchors {
                        right: parent.right; rightMargin: Theme.horizontalPageMargin
                        verticalCenter: parent.verticalCenter
                    }
                    preferredWidth: Theme.buttonWidthExtraSmall
                    text: qsTr("Set up")
                    onClicked: pageStack.push(Qt.resolvedUrl("FirstRunPage.qml"))
                }
            }

            SectionHeader {
                text: qsTr("Also heard")
                visible: previousModel.count > 0
            }

            Repeater {
                id: previousList
                model: previousModel
                delegate: DetectionRow {
                    width: column.width
                    sciName: model.sciName
                    commonLocal: model.commonLocal
                    commonEn: model.commonEn
                    confidence: model.confidence
                    imagePath: Wiki.showImages ? model.imagePath : ""
                    lastSeenMs: model.lastSeenMs
                    ageMs: Date.now() - model.lastSeenMs
                    holdMs: root.holdMs
                    fadeMs: root.fadeMs
                    menuActive: root.menuActive
                    onClicked: root.openDetails(sciName, commonLocal, commonEn, confidence)
                }
            }
        }

        VerticalScrollDecorator {}
    }

    // Track pulley state so animations/canvas can idle while the page is
    // transformed by Silica's dimmer (was implicated in a device-wide stall).
    Connections {
        target: pullMenu
        onActiveChanged: {
            root.menuActive = pullMenu.active
            if (pullMenu.active) {
                // Free the GUI thread completely while Silica drags the whole
                // page under its dimmer. File analysis is left running.
                root.resumeAfterMenu = BirdNet.listening
                if (BirdNet.listening) BirdNet.stop()
            } else {
                if (root.resumeAfterMenu && !BirdNet.listening && !BirdNet.fileAnalysis)
                    BirdNet.start()
                root.resumeAfterMenu = false
                root.flushPending()
                navigationTimer.start()
            }
        }
    }
}
