import QtQuick 2.0
import Sailfish.Silica 1.0
import "../components"
import "../js/fogelit.js" as F

Page {
    id: root
    property string sciName: ""
    property string commonLocal: ""
    property string commonEn: ""
    property double confidence: 0
    allowedOrientations: Orientation.All

    property var stats: ({ count: 0, first: "", last: "", best: 0 })
    readonly property string photo: Wiki.imageUrl
    readonly property bool bigPhoto: photo !== "" && Wiki.showImages
    readonly property string displayName: F.displayName(commonLocal, commonEn, sciName)

    Component.onCompleted: {
        Wiki.fetch(sciName, commonEn)
        stats = Journal.speciesStats(sciName)
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: col.height + Theme.paddingLarge * 2

        Column {
            id: col
            width: parent.width
            spacing: Theme.paddingLarge

            Item { width: 1; height: Theme.paddingLarge }

            // A photo, when one is cached or fetched, takes the whole width.
            SpeciesTile {
                x: Theme.horizontalPageMargin
                visible: root.bigPhoto
                width: parent.width - 2 * Theme.horizontalPageMargin
                height: Math.round(width * (root.isPortrait ? 0.75 : 0.45))
                bigRadius: Math.min(width, height) * 0.3
                sciName: root.sciName
                imagePath: root.bigPhoto ? root.photo : ""
            }

            Item {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                height: Math.max(smallTile.visible ? smallTile.height : 0, names.height)

                SpeciesTile {
                    id: smallTile
                    visible: !root.bigPhoto
                    width: Theme.itemSizeHuge
                    sciName: root.sciName
                    busy: Wiki.loading
                }

                Column {
                    id: names
                    // Explicit x/y: clearing an anchor at runtime would leave
                    // the old centred offset behind once the photo arrives.
                    x: smallTile.visible ? smallTile.width + Theme.paddingLarge : 0
                    y: smallTile.visible ? Math.max(0, (smallTile.height - height) / 2) : 0
                    width: parent.width - x
                    spacing: Theme.paddingSmall
                    Label {
                        width: parent.width
                        wrapMode: Text.Wrap
                        font.family: Theme.fontFamilyHeading
                        font.pixelSize: Theme.fontSizeExtraLarge
                        color: Theme.highlightColor
                        text: root.displayName
                    }
                    Label {
                        width: parent.width
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.fontSizeMedium
                        font.italic: true
                        color: Theme.secondaryHighlightColor
                        text: root.sciName
                    }
                    Label {
                        width: parent.width
                        visible: text !== ""
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.fontSizeSmall
                        color: Theme.secondaryHighlightColor
                        text: F.otherName(root.commonLocal, root.commonEn)
                    }
                }
            }

            // Three facts side by side.
            Row {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                readonly property real cell: width / 3

                Fact {
                    width: parent.cell
                    value: F.percent(root.confidence)
                    valueColor: F.confidenceColor(root.confidence, Theme.colorScheme === Theme.DarkOnLight)
                    label: F.confidenceLevel(root.confidence)
                }
                Fact {
                    width: parent.cell
                    visible: root.stats.count > 0
                    value: root.stats.count
                    label: qsTr("Observations")
                }
                Fact {
                    width: parent.cell
                    visible: root.stats.count > 0
                    value: F.shortDate(root.stats.first)
                    label: qsTr("First heard")
                }
            }

            SectionHeader { text: qsTr("About") }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: Wiki.onlineLookups
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeSmall
                lineHeight: 1.15
                color: Theme.highlightColor
                text: Wiki.loading ? qsTr("Loading from Wikipedia…")
                                   : (Wiki.summary !== "" ? Wiki.summary
                                                          : qsTr("Wikipedia has no summary for this species."))
            }

            // Online details are opt-in: offer them here instead of a dead end.
            Column {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: !Wiki.onlineLookups
                spacing: Theme.paddingMedium
                Label {
                    width: parent.width
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSizeSmall
                    color: Theme.secondaryHighlightColor
                    text: qsTr("Fogelit stays offline unless you allow it. Turn on online details to see a Wikipedia summary and photo. Recognition always stays on your phone.")
                }
                Button {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Turn on online details")
                    onClicked: {
                        Wiki.onlineLookups = true
                        Wiki.fetch(root.sciName, root.commonEn)
                    }
                }
            }

            Column {
                width: parent.width

                LinkItem {
                    visible: Wiki.wikiUrl !== ""
                    icon: "image://theme/icon-m-website"
                    text: qsTr("Read on Wikipedia")
                    onClicked: Qt.openUrlExternally(Wiki.wikiUrl)
                }
                LinkItem {
                    icon: "image://theme/icon-m-file-image"
                    text: qsTr("Photos on Macaulay Library")
                    onClicked: Qt.openUrlExternally(Wiki.macaulayUrl(root.sciName))
                }
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeTiny
                color: Theme.secondaryColor
                text: qsTr("Photos from Wikimedia Commons. More photos and recordings from the Macaulay Library at the Cornell Lab of Ornithology.")
            }
        }
        VerticalScrollDecorator {}
    }
}
