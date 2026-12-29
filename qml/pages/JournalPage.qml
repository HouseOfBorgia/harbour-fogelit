import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Share 1.0
import Nemo.Notifications 1.0
import "../components"
import "../js/fogelit.js" as F

Page {
    id: root
    allowedOrientations: Orientation.All

    function openDetails(m) {
        pageStack.push(Qt.resolvedUrl("DetailPage.qml"), {
            sciName: m.sciName, commonLocal: m.commonLocal,
            commonEn: m.commonEn, confidence: m.confidence
        })
    }

    function notify(summary, body) {
        notice.previewSummary = summary
        notice.previewBody = body || ""
        notice.publish()
    }

    function shortPath(path) {
        // Show the path from Documents on; the home folder adds nothing.
        var i = path.indexOf("/Documents/")
        return i >= 0 ? path.substring(i + 1) : path
    }

    Notification {
        id: notice
        isTransient: true
        appName: qsTr("Fogelit")
    }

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

        header: PageHeader {
            title: qsTr("Journal")
            description: Journal.count > 0
                         ? qsTr("%n species", "", Journal.speciesCount) + ", "
                           + qsTr("%n observations", "", Journal.count)
                         : ""
        }

        section.property: "sectionDate"
        section.criteria: ViewSection.FullString
        section.delegate: SectionHeader { text: F.dayLabel(section) }

        delegate: ListItem {
            id: item
            contentHeight: Theme.itemSizeLarge

            SpeciesTile {
                id: tile
                x: Theme.horizontalPageMargin
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.itemSizeMedium
                sciName: model.sciName
                imagePath: Wiki.showImages ? model.imagePath : ""
                highlighted: item.highlighted
            }

            Column {
                anchors {
                    left: tile.right; leftMargin: Theme.paddingLarge
                    right: meta.left; rightMargin: Theme.paddingMedium
                    verticalCenter: parent.verticalCenter
                }
                Label {
                    width: parent.width
                    truncationMode: TruncationMode.Fade
                    color: item.highlighted ? Theme.highlightColor : Theme.primaryColor
                    text: F.displayName(model.commonLocal, model.commonEn, model.sciName)
                }
                Label {
                    width: parent.width
                    truncationMode: TruncationMode.Fade
                    font.pixelSize: Theme.fontSizeExtraSmall
                    font.italic: true
                    color: item.highlighted ? Theme.secondaryHighlightColor : Theme.secondaryColor
                    text: model.sciName
                }
            }

            Column {
                id: meta
                anchors {
                    right: parent.right; rightMargin: Theme.horizontalPageMargin
                    verticalCenter: parent.verticalCenter
                }
                Label {
                    anchors.right: parent.right
                    font.pixelSize: Theme.fontSizeSmall
                    color: item.highlighted ? Theme.highlightColor : Theme.primaryColor
                    text: F.timeLabel(model.timestamp)
                }
                Label {
                    anchors.right: parent.right
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: F.confidenceColor(model.confidence, Theme.colorScheme === Theme.DarkOnLight)
                    text: F.percent(model.confidence)
                }
            }

            menu: ContextMenu {
                MenuItem {
                    text: qsTr("Details")
                    onClicked: root.openDetails(model)
                }
                MenuItem {
                    text: qsTr("Delete")
                    onClicked: item.remorseDelete(function() { Journal.removeAt(index) })
                }
            }
            onClicked: root.openDetails(model)
        }

        PullDownMenu {
            MenuItem {
                text: qsTr("Clear journal")
                enabled: list.count > 0
                onClicked: clearRemorse.remorseAction(qsTr("Clearing journal"), function() { Journal.clearAll() })
            }
            MenuItem {
                text: qsTr("Back up database")
                enabled: list.count > 0
                onClicked: {
                    var path = Journal.backupDatabase()
                    if (path !== "") root.notify(qsTr("Journal backed up"), root.shortPath(path))
                    else root.notify(qsTr("Backup failed"), qsTr("Could not write to Documents."))
                }
            }
            MenuItem {
                text: qsTr("Save as CSV")
                enabled: list.count > 0
                onClicked: {
                    var path = Journal.exportCsv()
                    if (path !== "") root.notify(qsTr("Journal saved as CSV"), root.shortPath(path))
                    else root.notify(qsTr("Saving failed"), qsTr("Could not write to Documents."))
                }
            }
            MenuItem {
                text: qsTr("Share as CSV")
                enabled: list.count > 0
                onClicked: {
                    var path = Journal.exportCsv()
                    if (path === "") {
                        root.notify(qsTr("Sharing failed"), qsTr("Could not write the CSV file."))
                        return
                    }
                    shareAction.mimeType = "text/csv"
                    shareAction.resources = [{ "type": "file", "filePath": path,
                                               "name": "fogelit-journal.csv",
                                               "mimeType": "text/csv" }]
                    shareAction.trigger()
                }
            }
        }

        ViewPlaceholder {
            enabled: list.count === 0
            text: qsTr("No birds yet")
            hintText: qsTr("Birds you hear are saved here automatically")
        }
        VerticalScrollDecorator {}
    }
}
