.pragma library

// Shared presentation helpers. Kept free of Silica context so every page and
// the cover format confidence, names and dates the same way.

// Confidence colour: green (high), amber (medium), orange (low). Light
// ambiences get deeper shades so the text keeps its contrast.
function confidenceColor(c, lightTheme) {
    if (c >= 0.75) return lightTheme ? "#2E7D32" : "#7BD67F"
    if (c >= 0.40) return lightTheme ? "#9A6400" : "#FFCF4D"
    return lightTheme ? "#B9420F" : "#FF9A70"
}

function confidenceLevel(c) {
    if (c >= 0.75) return qsTr("High confidence")
    if (c >= 0.40) return qsTr("Medium confidence")
    return qsTr("Low confidence")
}

function percent(c) {
    return qsTr("%1 %").arg(Math.round(c * 100))
}

function displayName(local, en, sci) {
    if (local && local !== "") return local
    if (en && en !== "") return en
    return sci || ""
}

// Second name line: English when the main name is in another language.
function otherName(local, en) {
    return (en && local && en !== local) ? en : ""
}

// ISO "yyyy-MM-ddTHH:mm:ss" (local time) → Date without timezone surprises.
function parseIso(iso) {
    if (!iso || iso.length < 10) return null
    var d = new Date(Number(iso.substr(0, 4)), Number(iso.substr(5, 2)) - 1,
                     Number(iso.substr(8, 2)),
                     iso.length >= 16 ? Number(iso.substr(11, 2)) : 0,
                     iso.length >= 16 ? Number(iso.substr(14, 2)) : 0,
                     iso.length >= 19 ? Number(iso.substr(17, 2)) : 0)
    return isNaN(d.getTime()) ? null : d
}

function sameDay(a, b) {
    return a.getFullYear() === b.getFullYear() && a.getMonth() === b.getMonth()
            && a.getDate() === b.getDate()
}

// "Today", "Yesterday", "Monday 7 December" or "7 December 2025".
function dayLabel(iso) {
    var d = parseIso(iso)
    if (!d) return iso || ""
    var now = new Date()
    if (sameDay(d, now)) return qsTr("Today")
    var y = new Date(now.getFullYear(), now.getMonth(), now.getDate() - 1)
    if (sameDay(d, y)) return qsTr("Yesterday")
    var weekAgo = new Date(now.getFullYear(), now.getMonth(), now.getDate() - 6)
    if (d >= weekAgo) return Qt.formatDate(d, "dddd d MMMM")
    if (d.getFullYear() === now.getFullYear()) return Qt.formatDate(d, "d MMMM")
    return Qt.formatDate(d, "d MMMM yyyy")
}

function timeLabel(iso) {
    var d = parseIso(iso)
    return d ? Qt.formatTime(d, "hh:mm") : ""
}

function shortDate(iso) {
    var d = parseIso(iso)
    if (!d) return ""
    var now = new Date()
    if (sameDay(d, now)) return qsTr("Today")
    return d.getFullYear() === now.getFullYear() ? Qt.formatDate(d, "d MMM")
                                                 : Qt.formatDate(d, "d MMM yyyy")
}

function fileName(path) {
    if (!path) return ""
    return path.substring(path.lastIndexOf("/") + 1)
}
