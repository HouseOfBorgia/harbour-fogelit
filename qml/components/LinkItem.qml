import QtQuick 2.0
import Sailfish.Silica 1.0

// A full-width row with an icon that opens something outside the app.
BackgroundItem {
    id: link
    property string icon: ""
    property string text: ""

    width: parent ? parent.width : 0
    height: Theme.itemSizeSmall

    Icon {
        id: glyph
        x: Theme.horizontalPageMargin
        anchors.verticalCenter: parent.verticalCenter
        source: link.icon
        highlighted: link.highlighted
    }
    Label {
        anchors {
            left: glyph.right; leftMargin: Theme.paddingLarge
            right: parent.right; rightMargin: Theme.horizontalPageMargin
            verticalCenter: parent.verticalCenter
        }
        truncationMode: TruncationMode.Fade
        color: link.highlighted ? Theme.highlightColor : Theme.primaryColor
        text: link.text
    }
}
