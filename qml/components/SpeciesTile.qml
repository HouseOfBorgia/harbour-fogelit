import QtQuick 2.0
import Sailfish.Silica 1.0

// A species picture in the Fogelit leaf shape. Falls back to a taxon glyph
// on a tinted leaf when no photo is cached (online lookups are opt-in).
Item {
    id: tile

    property string sciName: ""
    // Local file path or https:// URL; "" for none.
    property string imagePath: ""
    property bool highlighted: false
    property bool busy: false
    property alias bigRadius: leaf.bigRadius

    readonly property bool hasPhoto: photo.status === Image.Ready
    // Dark tints weigh more on light ambiences.
    readonly property real _tint: Theme.colorScheme === Theme.DarkOnLight ? 0.6 : 1.0

    width: Theme.itemSizeMedium
    height: width

    Image {
        id: photo
        visible: false
        asynchronous: true
        smooth: true
        sourceSize.width: Math.max(1, Math.round(tile.width * 1.5))
        source: {
            if (tile.imagePath === "") return ""
            if (tile.imagePath.indexOf("https://") === 0) return tile.imagePath
            return BirdNet.fileUrl(tile.imagePath)
        }
    }

    Leaf {
        id: leaf
        anchors.fill: parent
        image: tile.hasPhoto ? photo : null
        // Translucency over the wallpaper comes out roughly squared.
        colorA: tile.highlighted ? Theme.rgba(Theme.highlightColor, 0.6)
                                 : Theme.rgba(Theme.primaryColor, 0.34 * tile._tint)
        colorB: tile.highlighted ? Theme.rgba(Theme.highlightColor, 0.4)
                                 : Theme.rgba(Theme.primaryColor, 0.18 * tile._tint)
    }

    TaxonGlyph {
        anchors.centerIn: parent
        visible: !tile.hasPhoto && !tile.busy
        taxon: BirdNet.taxonGroup(tile.sciName)
        highlighted: tile.highlighted
        width: Math.round(tile.width * (isBird ? 0.66 : 0.6))
        height: width
    }

    BusyIndicator {
        anchors.centerIn: parent
        running: tile.busy && !tile.hasPhoto
        size: tile.width > Theme.itemSizeHuge ? BusyIndicatorSize.Large : BusyIndicatorSize.Medium
    }
}
