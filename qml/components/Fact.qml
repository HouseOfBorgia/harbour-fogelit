import QtQuick 2.0
import Sailfish.Silica 1.0

// A value over a small caption, for short facts shown side by side.
Column {
    id: fact
    property string value: ""
    property string label: ""
    property color valueColor: Theme.highlightColor

    spacing: Theme.paddingSmall / 2

    Label {
        width: parent.width
        truncationMode: TruncationMode.Fade
        font.family: Theme.fontFamilyHeading
        font.pixelSize: Theme.fontSizeLarge
        color: fact.valueColor
        text: fact.value
    }
    Label {
        width: parent.width
        wrapMode: Text.Wrap
        font.pixelSize: Theme.fontSizeExtraSmall
        color: Theme.secondaryHighlightColor
        text: fact.label
    }
}
