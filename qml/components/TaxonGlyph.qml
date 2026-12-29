import QtQuick 2.0
import Sailfish.Silica 1.0

// Stand-in for a species without a photo, tinted with the ambience colour:
// the singing bird of the Fogelit artwork for birds, sound bars for every
// other source BirdNET V3 recognises (insects, frogs, mammals, noise…).
HighlightImage {
    id: glyph

    property string taxon: ""
    readonly property bool isBird: taxon === "" || taxon === "Aves"

    source: isBird ? "../images/glyph-bird.png" : "../images/glyph-sound.png"
    sourceSize.width: Math.max(1, Math.round(width))
    sourceSize.height: Math.max(1, Math.round(height))
    fillMode: Image.PreserveAspectFit
    smooth: true
    color: Theme.highlightColor
}
