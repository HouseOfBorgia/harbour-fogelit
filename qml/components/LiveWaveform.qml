import QtQuick 2.0
import Sailfish.Silica 1.0

// Rolling microphone level as mirrored rounded bars, newest on the right.
// Samples at 5 Hz and only while `running`: the page stops it while the
// pulley menu is open or the app is in the background.
Canvas {
    id: wave

    property bool running: false
    property real level: 0
    property int bars: 36
    property color barColor: Theme.highlightColor
    property var history: []

    onRunningChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    Timer {
        interval: 200
        repeat: true
        running: wave.running && wave.visible
        onTriggered: {
            var h = wave.history
            // Raw peaks sit low; lift quiet song without clipping loud song.
            h.push(Math.min(1, Math.sqrt(Math.max(0, wave.level) * 4)))
            while (h.length > wave.bars) h.shift()
            wave.requestPaint()
        }
    }

    onPaint: {
        var ctx = getContext("2d")
        ctx.clearRect(0, 0, width, height)
        var step = width / bars
        var bw = Math.max(2, step * 0.45)
        var mid = height / 2
        ctx.lineCap = "round"
        ctx.lineWidth = bw
        ctx.strokeStyle = String(barColor)
        var n = history.length
        for (var i = 0; i < bars; i++) {
            // Pad the left with silence until the history fills up.
            var v = (wave.running && i >= bars - n) ? history[i - (bars - n)] : 0
            var half = Math.max(bw * 0.15, v * (mid - bw / 2))
            var x = i * step + step / 2
            // Older samples fade towards the left edge.
            ctx.globalAlpha = wave.running ? 0.25 + 0.75 * (i / (bars - 1)) : 0.25
            ctx.beginPath()
            ctx.moveTo(x, mid - half)
            ctx.lineTo(x, mid + half)
            ctx.stroke()
        }
        ctx.globalAlpha = 1
    }
}
