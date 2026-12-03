import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Share 1.0
import "../components"

Page {
    id: root
    allowedOrientations: Orientation.All
    property string exportInfo: ""

    // Invisible host for remorse actions launched from the pulley menu.
    ListItem {
        id: clearRemorse
        width: 0; height: 0; visible: false
    }

    ShareAction {
        id: shareAction
        title: qsTr("Share journal")
    }

    SilicaListView {
        id: list
        anchors.fill: parent
        model: Journal
        header: PageHeader { title: qsTr("Journal") }
        section.property: "sectionDate"
        section.criteria: ViewSection.FullString
        section.delegate: SectionHeader { text: section }

        delegate: ListItem {
            id: item
            // Space for the taller of thumbnail/text plus symmetric padding.
            contentHeight: Math.max(photoBox.height, infoCol.height) + 2 * Theme.paddingMedium
            Row {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                spacing: Theme.paddingMedium
                anchors.verticalCenter: parent.verticalCenter
                Rectangle {
                    id: photoBox
                    width: Theme.iconSizeLarge; height: Theme.iconSizeLarge
                    radius: Theme.paddingSmall
                    color: Theme.rgba(Theme.secondaryHighlightColor, 0.15)
                    Image {
                        id: journalThumb
                        anchors.fill: parent; fillMode: Image.PreserveAspectCrop
                        source: BirdNet.fileUrl(model.imagePath)
                        asynchronous: true
                        visible: status === Image.Ready
                    }
                    // Online image lookup is opt-in, so most rows have no
                    // cached photo. Always show an offline taxon cue there.
                    TaxonGlyph {
                        anchors.centerIn: parent
                        taxon: BirdNet.taxonGroup(model.sciName)
                        visible: !journalThumb.visible
                    }
                }
                Column {
                    id: infoCol
                    width: parent.width - Theme.iconSizeLarge - confDot.width - 2 * Theme.paddingMedium
                    spacing: Theme.paddingSmall
                    anchors.verticalCenter: parent.verticalCenter
                    Label {
                        width: parent.width; truncationMode: TruncationMode.Fade
                        text: model.commonLocal !== "" ? model.commonLocal : model.commonEn
                        color: Theme.primaryColor
                    }
                    Label {
                        width: parent.width; truncationMode: TruncationMode.Fade
                        font.pixelSize: Theme.fontSizeExtraSmall; color: Theme.secondaryColor
                        font.italic: true
                        text: model.sciName + "  •  " + Qt.formatDateTime(model.timestamp, "d MMM hh:mm")
                    }
                    ConfidenceBar { width: parent.width; confidence: model.confidence }
                }
                Rectangle {
                    id: confDot
                    width: 12; height: 12; radius: 6
                    anchors.verticalCenter: parent.verticalCenter
                    color: BirdNet.confidenceColor(model.confidence)
                }
            }
            menu: ContextMenu {
                MenuItem {
                    text: qsTr("Details (cached / opt-in Wikipedia)")
                    onClicked: pageStack.push(Qt.resolvedUrl("DetailPage.qml"), {
                        sciName: model.sciName, commonLocal: model.commonLocal,
                        commonEn: model.commonEn, confidence: model.confidence
                    })
                }
                MenuItem {
                    text: qsTr("Delete")
                    onClicked: item.remorseAction(qsTr("Deleting"), function() { Journal.removeAt(index) })
                }
            }
            onClicked: pageStack.push(Qt.resolvedUrl("DetailPage.qml"), {
                sciName: model.sciName, commonLocal: model.commonLocal,
                commonEn: model.commonEn, confidence: model.confidence
            })
        }

        PullDownMenu {
            MenuItem {
                text: qsTr("Clear journal")
                onClicked: clearRemorse.remorseAction(qsTr("Clearing journal"), function() { Journal.clearAll() })
            }
            MenuItem {
                text: qsTr("Share CSV…")
                enabled: list.count > 0
                onClicked: {
                    var path = Journal.exportCsv()
                    if (path !== "") {
                        root.exportInfo = ""
                        shareAction.mimeType = "text/csv"
                        shareAction.resources = [{ "type": "file", "filePath": path,
                                                   "name": "fogelit-journal.csv",
                                                   "mimeType": "text/csv" }]
                        shareAction.trigger()
                    } else {
                        root.exportInfo = qsTr("Share failed — could not write CSV.")
                    }
                }
            }
            MenuItem {
                text: qsTr("Export CSV")
                enabled: list.count > 0
                onClicked: {
                    var path = Journal.exportCsv()
                    root.exportInfo = path !== ""
                        ? qsTr("Saved to %1").arg(path)
                        : qsTr("Export failed.")
                }
            }
            MenuItem {
                text: qsTr("Backup database")
                enabled: list.count > 0
                onClicked: {
                    var path = Journal.backupDatabase()
                    root.exportInfo = path !== ""
                        ? qsTr("Saved to %1").arg(path)
                        : qsTr("Backup failed.")
                }
            }
        }

        Label {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Theme.paddingLarge
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * Theme.horizontalPageMargin
            visible: root.exportInfo !== ""
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeExtraSmall
            color: Theme.secondaryColor
            text: root.exportInfo
        }

        ViewPlaceholder {
            enabled: list.count === 0
            text: qsTr("No birds yet")
            hintText: qsTr("Every confident detection is logged here automatically. Go back and listen!")
        }
        VerticalScrollDecorator {}
    }
}
