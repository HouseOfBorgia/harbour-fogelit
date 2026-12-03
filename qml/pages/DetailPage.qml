import QtQuick 2.0
import Sailfish.Silica 1.0
import "../components"

Page {
    id: root
    property string sciName: ""
    property string commonLocal: ""
    property string commonEn: ""
    property double confidence: 0
    allowedOrientations: Orientation.All

    Component.onCompleted: Wiki.fetch(sciName, commonEn)

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: col.height + Theme.paddingLarge

        Column {
            id: col
            width: parent.width
            spacing: Theme.paddingMedium

            PageHeader {
                title: commonLocal !== "" ? commonLocal : commonEn
                description: sciName
            }

            ConfidenceBar {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                confidence: root.confidence
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryColor
                wrapMode: Text.Wrap
                text: (commonEn !== "" && commonEn !== commonLocal ? commonEn + "\n" : "")
                      + sciName + "  •  " + Math.round(confidence * 100) + "%"
                      + " (" + BirdNet.confidenceLabel(confidence) + ")"
            }

            // Bird image (free Wikimedia Commons cache; Macaulay link below)
            Rectangle {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                height: parent.width - 2 * Theme.horizontalPageMargin
                radius: Theme.paddingMedium
                color: Theme.secondaryHighlightColor
                opacity: Wiki.imageUrl === "" ? 0.12 : 1.0
                Image {
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectCrop
                    smooth: true; asynchronous: true
                    source: {
                        if (Wiki.imageUrl === "") return ""
                        if (Wiki.imageUrl.indexOf("https://") === 0) return Wiki.imageUrl
                        return BirdNet.fileUrl(Wiki.imageUrl)
                    }
                    visible: status === Image.Ready
                }
                BusyIndicator { anchors.centerIn: parent; running: Wiki.loading; size: BusyIndicatorSize.Large }
                TaxonGlyph {
                    anchors.centerIn: parent
                    visible: !Wiki.loading && Wiki.imageUrl === ""
                    taxon: BirdNet.taxonGroup(sciName)
                    font.pixelSize: Theme.fontSizeHuge
                }
            }

            SectionHeader { text: qsTr("About this bird") }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.primaryColor
                text: Wiki.loading ? qsTr("Loading Wikipedia…") : (Wiki.summary !== "" ? Wiki.summary : qsTr("No summary available."))
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: !Wiki.onlineLookups
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("Offline: showing only locally cached images. Enable online lookups in Settings if you want Wikipedia details.")
            }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: Wiki.wikiUrl !== ""
                text: qsTr("Open Wikipedia")
                onClicked: Qt.openUrlExternally(Wiki.wikiUrl)
            }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("View in Macaulay Library")
                onClicked: Qt.openUrlExternally(Wiki.macaulayUrl(sciName))
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Photos: Wikimedia Commons (free). Recordings & more photos: Macaulay Library / eBird.")
            }
        }
        VerticalScrollDecorator {}
    }
}
