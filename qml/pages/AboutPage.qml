import QtQuick 2.0
import Sailfish.Silica 1.0
import "../components"

Page {
    id: root
    allowedOrientations: Orientation.All

    function engineName() {
        if (BirdNet.backend === "litert") return qsTr("On the phone (LiteRT)")
        if (BirdNet.backend === "mock") return qsTr("Test mode")
        if (BirdNet.backend === "unavailable") return qsTr("Not available")
        return BirdNet.backend
    }

    function languageName() {
        var name = Qt.locale(BirdNet.uiLocale).nativeLanguageName
        return name !== "" ? name.charAt(0).toUpperCase() + name.slice(1) : BirdNet.uiLocale
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: col.height + Theme.paddingLarge * 2

        Column {
            id: col
            width: parent.width
            spacing: Theme.paddingMedium

            PageHeader { title: qsTr("About") }

            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Theme.iconSizeExtraLarge
                height: width
                sourceSize.width: width
                source: "/usr/share/icons/hicolor/172x172/apps/harbour-fogelit.png"
                smooth: true
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                font.family: Theme.fontFamilyHeading
                font.pixelSize: Theme.fontSizeExtraLarge
                color: Theme.highlightColor
                text: qsTr("Fogelit")
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryHighlightColor
                text: qsTr("Version %1").arg(Qt.application.version)
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.highlightColor
                text: qsTr("Bird song recognition that works offline.")
            }

            SectionHeader { text: qsTr("Privacy") }
            Hint {
                font.pixelSize: Theme.fontSizeSmall
                text: qsTr("Fogelit listens and recognises on your phone. Audio is never uploaded. Your position and the date only tune the species list, and are saved with your observations. Wikipedia is contacted only if you turn on online details.")
            }

            SectionHeader { text: qsTr("How it works") }
            DetailItem { label: qsTr("Recognition"); value: root.engineName() }
            DetailItem { label: qsTr("Bird library"); value: BirdNet.modelReady ? qsTr("BirdNET+ V3.0") : qsTr("Not installed") }
            DetailItem { label: qsTr("Species with range data"); value: BirdNet.geoMappedSpecies }
            DetailItem { label: qsTr("Bird names"); value: root.languageName() }

            SectionHeader { text: qsTr("Credits") }
            Hint {
                font.pixelSize: Theme.fontSizeSmall
                text: qsTr("BirdNET is developed by the K. Lisa Yang Center for Conservation Bioacoustics at the Cornell Lab of Ornithology and Chemnitz University of Technology.")
            }
            Hint {
                text: qsTr("BirdNET+ V3.0 bird library: CC BY-NC-SA 4.0, downloaded separately. BirdNET Geomodel: Apache 2.0. LiteRT runtime: Apache 2.0. Photos and summaries: Wikipedia and Wikimedia Commons. Photo links: Macaulay Library.")
            }

            SectionHeader { text: qsTr("Licence") }
            Hint {
                font.pixelSize: Theme.fontSizeSmall
                text: qsTr("Fogelit is free software under the GNU General Public License, version 3 or later.")
            }
            LinkItem {
                icon: "image://theme/icon-m-website"
                text: qsTr("Source code")
                onClicked: Qt.openUrlExternally("https://github.com/HouseOfBorgia/harbour-fogelit")
            }
        }
        VerticalScrollDecorator {}
    }
}
