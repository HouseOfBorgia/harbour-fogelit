import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Pickers 1.0
import QtPositioning 5.2
import "../components"

Page {
    id: root
    allowedOrientations: Orientation.All

    // "Previously heard" rows, newest first.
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
            root.fileStatus = qsTr("Analysing %1 (geo/date filter bypassed)").arg(name)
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

    function statusText() {
        if (!BirdNet.modelReady) return qsTr("Recognition off — model missing, open Settings")
        if (AudioCapture.micInUse)
            return qsTr("Recognition off — microphone in use")
        if (BirdNet.captureError !== "")
            return qsTr("Recognition off — %1").arg(BirdNet.captureError)

        var recognition = BirdNet.fileAnalysis ? qsTr("WAV analysis on")
                          : BirdNet.listening ? qsTr("Recognition on")
                                              : qsTr("Recognition off")
        var position = !BirdNet.useLocation ? qsTr("GPS off")
                       : BirdNet.manualUse ? qsTr("manual position")
                                           : qsTr("GPS on")
        var geo = !BirdNet.geoFilterEnabled ? qsTr("geo/date filter off")
                  : BirdNet.fileAnalysisGeoOverride ? qsTr("geo/date filter bypassed for WAV")
                                                    : qsTr("geo/date filter on")
        return recognition + ", " + position + ", " + geo
    }

    function headerStatus() {
        if (AudioCapture.micInUse || BirdNet.captureError !== "")
            return qsTr("Paused — mic in use")
        if (BirdNet.fileAnalysis) return qsTr("Analysing file…")
        return BirdNet.listening ? qsTr("Listening…") : qsTr("Paused")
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
                root.fileStatus = message
            }
        }
        onFileAnalysisComplete: {
            root.fileStatus = qsTr("WAV analysis complete")
        }
    }
    Connections {
        target: Wiki
        onImageReady: {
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
            title: qsTr("Upload WAV")
            onSelectedContentPropertiesChanged: {
                if (selectedContentProperties.filePath) {
                    root.uploadWavPath = selectedContentProperties.filePath
                    uploadTimer.start()
                }
            }
        }
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        PullDownMenu {
            id: pullMenu
            MenuItem {
                text: qsTr("Upload .wav…")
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
            MenuItem {
                text: qsTr("Settings")
                onClicked: root.openPage(Qt.resolvedUrl("SettingsPage.qml"))
            }
            MenuItem {
                text: BirdNet.fileAnalysis ? qsTr("Stop analysis")
                                           : (BirdNet.listening ? qsTr("Pause listening") : qsTr("Start listening"))
                onClicked: root.toggleListening()
            }
        }

        Column {
            id: column
            width: parent.width
            spacing: Theme.paddingMedium

            PageHeader {
                title: qsTr("Fogelit")
                description: root.headerStatus()
            }

            // Status: static dot (no infinite animation) + explicit pause/play.
            Row {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                spacing: Theme.paddingMedium

                Rectangle {
                    id: dot
                    width: Theme.iconSizeSmall; height: width; radius: width / 2
                    anchors.verticalCenter: parent.verticalCenter
                    color: !BirdNet.modelReady ? Theme.secondaryColor
                         : (AudioCapture.micInUse || BirdNet.captureError !== "")
                           ? "#FF5722"
                           : BirdNet.listening ? "#4CAF50" : Theme.secondaryHighlightColor
                }
                Label {
                    width: parent.width - dot.width - playButton.width - 2 * Theme.paddingMedium
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSizeSmall
                    color: Theme.secondaryColor
                    text: root.statusText()
                }
                IconButton {
                    id: playButton
                    anchors.verticalCenter: parent.verticalCenter
                    icon.source: BirdNet.listening ? "image://theme/icon-m-pause"
                                                   : "image://theme/icon-m-play"
                    onClicked: root.toggleListening()
                }
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: root.fileStatus !== ""
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: root.fileStatus
            }

            // Mic controls are separate full-width rows. Putting a TextSwitch
            // in a Row with a ProgressBar made Silica size the switch to the
            // whole row, so the two toggles rendered on top of each other.
            Column {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                spacing: Theme.paddingSmall

                Row {
                    width: parent.width
                    spacing: Theme.paddingMedium
                    Label {
                        id: micLabel
                        width: 90
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Mic level")
                        color: Theme.secondaryColor
                        font.pixelSize: Theme.fontSizeSmall
                    }
                    ProgressBar {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - micLabel.width - parent.spacing
                        minimumValue: 0; maximumValue: 1
                        value: AudioCapture.level
                    }
                }
                TextSwitch {
                    width: parent.width
                    text: qsTr("Mic on")
                    description: BirdNet.listening ? qsTr("Listening — tap to pause")
                                                   : (BirdNet.fileAnalysis ? qsTr("WAV analysis in progress")
                                                                           : qsTr("Paused — tap to start"))
                    checked: BirdNet.listening
                    onClicked: root.toggleListening()
                }
                TextSwitch {
                    id: hpfSwitch
                    width: parent.width
                    checked: AudioCapture.hpfEnabled
                    text: qsTr("High-pass filter")
                    description: qsTr("%1 Hz — reduces wind and handling noise").arg(AudioCapture.hpfCutoffHz)
                    onClicked: AudioCapture.hpfEnabled = checked
                }
            }

            // Live level history: ~6 s of mic peaks at 5 Hz. Repainting is
            // suspended while the pulley menu is open or the app is inactive.
            Canvas {
                id: waveCanvas
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                height: 72
                visible: BirdNet.listening
                property var hist: []
                property int buckets: 32
                Timer {
                    interval: 200
                    running: waveCanvas.visible && Qt.application.active && !root.menuActive
                    repeat: true
                    onTriggered: {
                        var h = waveCanvas.hist
                        h.push(AudioCapture.level)
                        while (h.length > waveCanvas.buckets) h.shift()
                        waveCanvas.requestPaint()
                    }
                }
                onPaint: {
                    var ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    var n = hist.length
                    if (n === 0) return
                    var bw = width / buckets
                    for (var i = 0; i < n; i++) {
                        var v = Math.min(1, hist[i] * 4)
                        var bh = Math.max(4, v * (height - 8))
                        var bx = width - (n - i) * bw
                        ctx.fillStyle = v > 0.66 ? "#4CAF50" : (v > 0.33 ? "#FFC107" : "#FF5722")
                        ctx.fillRect(bx + 1, (height - bh) / 2, bw - 2, bh)
                    }
                }
            }

            SectionHeader { text: qsTr("Currently hearing…") }

            Loader {
                id: currentCardLoader
                width: parent.width
                active: BirdNet.hasCurrentDetection && !root.menuActive
                sourceComponent: Component {
                    DetectionCard {
                        // The delegate's parent is null until the Loader creates
                        // it, so bind to the Loader id instead of parent.width.
                        width: currentCardLoader.width
                        pinned: true
                        cardSci: BirdNet.currentSciName
                        cardLocal: BirdNet.currentCommonName
                        cardEn: BirdNet.currentCommonEn
                        cardConf: BirdNet.currentConfidence
                        cardTime: BirdNet.currentTimestamp
                        cardImage: Wiki.cachedImage(BirdNet.currentSciName)
                        ageMs: BirdNet.currentElapsedMs
                        holdMs: 8000
                        fadeMs: 2000
                        onClicked: pageStack.push(Qt.resolvedUrl("DetailPage.qml"), {
                            sciName: cardSci, commonLocal: cardLocal,
                            commonEn: cardEn, confidence: cardConf
                        })
                    }
                }
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: previousModel.count === 0 && !BirdNet.hasCurrentDetection && BirdNet.listening
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeMedium
                text: qsTr("Point your phone at the song… detections appear here instantly.")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: previousModel.count === 0 && !BirdNet.hasCurrentDetection && !BirdNet.listening
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                text: BirdNet.fileAnalysis ? qsTr("Analysing a recording — results appear below.")
                                           : qsTr("Listening paused.")
            }

            SectionHeader { text: qsTr("Previously heard") }

            // Gapped list: each card is a separate row with breathing room,
            // not a single flat reordering stack.
            Column {
                width: parent.width
                spacing: Theme.paddingMedium
                Repeater {
                    id: previousList
                    model: previousModel
                    delegate: DetectionCard {
                        width: parent.width
                        cardSci: model.sciName
                        cardLocal: model.commonLocal
                        cardEn: model.commonEn
                        cardConf: model.confidence
                        cardTime: model.timestamp
                        cardImage: model.imagePath
                        lastSeenMs: model.lastSeenMs
                        ageMs: Date.now() - model.lastSeenMs
                        holdMs: root.holdMs
                        fadeMs: root.fadeMs
                        menuActive: root.menuActive
                        onClicked: pageStack.push(Qt.resolvedUrl("DetailPage.qml"), {
                            sciName: cardSci, commonLocal: cardLocal,
                            commonEn: cardEn, confidence: cardConf
                        })
                    }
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
