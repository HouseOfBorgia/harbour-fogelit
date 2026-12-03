import QtQuick 2.0
import Sailfish.Silica 1.0

// Compact visual cue for the BirdNET+ V3 taxon_group column.
// The mapping is intentionally explicit so unsupported groups still get a
// neutral glyph instead of an empty square.
Label {
    id: glyph

    property string taxon: ""

    width: Theme.iconSizeSmall
    horizontalAlignment: Text.AlignHCenter
    font.pixelSize: Theme.fontSizeLarge
    color: Theme.secondaryHighlightColor

    text: {
        switch (taxon) {
        case "Aves":           return "🐦"
        case "Amphibia":       return "🐸"
        case "Insecta":        return "🐛"
        case "Mammalia":       return "🐾"
        case "Reptilia":       return "🦎"
        case "Actinopterygii": return "🐟"
        case "Arachnida":      return "🕷️"
        case "Anthropogenic":  return "🧍"
        case "Music":          return "🎵"
        case "Geophony":       return "🌦️"
        default:               return "🐦"
        }
    }
}
