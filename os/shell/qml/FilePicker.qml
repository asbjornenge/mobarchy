pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import Qt.labs.folderlistmodel
import org.kde.layershell as LayerShell
import Mobarchy.Shell

// Choosing files, for every app (ADR 0057): what an app's "attach" or "open" brings up. Two
// ways in: the pictures, as the Photos app has them (newest first, the albums), and the
// folders. A tap chooses; where the app takes several, taps mark them and "Velg" hands them
// over. Asked for a place to save, it is the folders, with the name.
LayerWindow {
    id: picker

    required property FileChooser chooser

    shown: chooser.active
    color: "transparent"
    LayerShell.Window.scope: "mobarchy-files"
    LayerShell.Window.layer: LayerShell.Window.LayerOverlay
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorBottom
                               | LayerShell.Window.AnchorLeft | LayerShell.Window.AnchorRight
    LayerShell.Window.exclusionZone: -1
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone

    // "pictures" or "files"
    property string tab: "pictures"
    property var chosen: []         // the paths marked (several may be chosen)
    readonly property string home: StandardPaths.writableLocation(StandardPaths.HomeLocation).toString().replace("file://", "")
    property string folder: home

    onShownChanged: {
        if (!shown)
            return
        chosen = []
        // (the pictures first: what is attached is mostly one; the folders when a place, or
        // a kind of file that is no picture, is asked for)
        tab = chooser.saving || chooser.directory || (chooser.patterns.length > 0 && !chooser.pictures) ? "files" : "pictures"
        folder = chooser.folder !== "" ? chooser.folder : folder
    }

    function tapped(path) {
        if (!chooser.multiple) {
            chooser.choose([path])
            return
        }
        const at = chosen.indexOf(path)
        chosen = at >= 0 ? chosen.filter(p => p !== path) : chosen.concat([path])
    }
    function done() {
        if (chooser.saving)
            chooser.saveIn(folder)
        else if (chooser.directory)
            chooser.choose([folder])
        else
            chooser.choose(chosen)
    }
    readonly property bool canFinish: chooser.saving || chooser.directory || chosen.length > 0

    component Chip: Rectangle {
        id: chip
        property string label
        property bool on: false
        signal chosen()
        width: chipLabel.implicitWidth + 28
        height: 36
        radius: 18
        color: on ? Theme.accent : Theme.panel
        border.color: on ? Theme.accent : Theme.line
        Text {
            id: chipLabel
            anchors.centerIn: parent
            text: chip.label
            color: chip.on ? Theme.bg : Theme.fg
            font { family: Theme.font; pixelSize: 14 }
        }
        TapHandler { onTapped: chip.chosen() }
    }
    // the mark on what is chosen
    component Mark: Rectangle {
        property bool on: false
        width: 26
        height: 26
        radius: 13
        color: on ? Theme.accent : Qt.rgba(0, 0, 0, 0.35)
        border.color: on ? Theme.accent : "#ffffff"
        border.width: 2
        Text {
            anchors.centerIn: parent
            visible: parent.on
            text: "✓"
            color: Theme.bg
            font { pixelSize: 15; bold: true }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.bg
        MouseArea { anchors.fill: parent }

        // --- the top: cancel, what is asked for, done -------------------------------------
        Item {
            id: head
            anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 44 }
            height: 56
            Text {
                anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter }
                text: qsTr("Avbryt")
                color: Theme.muted
                font { family: Theme.font; pixelSize: 16 }
                TapHandler { margin: 14; onTapped: picker.chooser.cancel() }
            }
            Text {
                anchors.centerIn: parent
                width: parent.width - 240
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: picker.chooser.title !== "" ? picker.chooser.title
                    : picker.chooser.saving ? qsTr("Lagre") : qsTr("Velg")
                color: Theme.fg
                font { family: Theme.font; pixelSize: 17; bold: true }
            }
            Rectangle {
                anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                visible: picker.chooser.multiple || picker.chooser.saving || picker.chooser.directory
                width: doneLabel.implicitWidth + 30
                height: 38
                radius: 19
                color: picker.canFinish ? Theme.accent : Theme.panel
                Text {
                    id: doneLabel
                    anchors.centerIn: parent
                    text: picker.chooser.saving ? qsTr("Lagre her")
                        : picker.chooser.directory ? qsTr("Velg mappen")
                        : picker.chosen.length > 0 ? qsTr("Velg (%1)").arg(picker.chosen.length) : qsTr("Velg")
                    color: picker.canFinish ? Theme.bg : Theme.muted
                    font { family: Theme.font; pixelSize: 15; bold: true }
                }
                TapHandler { enabled: picker.canFinish; onTapped: picker.done() }
            }
        }

        // --- pictures or files ---------------------------------------------------------------
        Row {
            id: tabs
            anchors { left: parent.left; leftMargin: 16; top: head.bottom; topMargin: 6 }
            spacing: 8
            visible: !picker.chooser.saving && !picker.chooser.directory
            height: visible ? 36 : 0
            Chip { label: "\u{F02E9}  " + qsTr("Bilder"); on: picker.tab === "pictures"; onChosen: picker.tab = "pictures" }
            Chip { label: "\u{F024B}  " + qsTr("Filer"); on: picker.tab === "files"; onChosen: picker.tab = "files" }
        }

        // --- the pictures --------------------------------------------------------------------
        Item {
            anchors { left: parent.left; right: parent.right; top: tabs.bottom; bottom: parent.bottom; topMargin: 10 }
            visible: picker.tab === "pictures" && tabs.visible

            PhotoLibrary { id: library }
            readonly property var albumNames: ({ Camera: qsTr("Kamera"), Screenshots: qsTr("Skjermbilder") })

            ListView {
                id: albums
                anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 16; rightMargin: 16 }
                height: 36
                orientation: ListView.Horizontal
                spacing: 8
                clip: true
                model: [{ name: "", count: 0 }].concat(library.albums)
                delegate: Chip {
                    required property var modelData
                    label: modelData.name === "" ? qsTr("Alle") : (albums.parent.albumNames[modelData.name] ?? modelData.name)
                    on: library.album === modelData.name
                    onChosen: library.album = modelData.name
                }
            }
            GridView {
                id: grid
                anchors { left: parent.left; right: parent.right; top: albums.bottom; bottom: parent.bottom
                          topMargin: 10; leftMargin: 2; rightMargin: 2 }
                clip: true
                readonly property int columns: Math.max(3, Math.floor(width / 130))
                cellWidth: width / columns
                cellHeight: cellWidth
                model: library
                boundsBehavior: Theme.boundsBehavior
                maximumFlickVelocity: Theme.flickVelocity
                flickDeceleration: Theme.flickDeceleration
                delegate: Item {
                    id: cell
                    required property string filePath
                    readonly property bool video: /\.(mp4|webm|mkv|mov)$/i.test(filePath)
                    readonly property bool marked: picker.chosen.indexOf(filePath) >= 0
                    width: grid.cellWidth
                    height: grid.cellHeight
                    Rectangle {
                        anchors { fill: parent; margins: 1 }
                        color: Theme.panel
                    }
                    Image {
                        anchors { fill: parent; margins: 1 }
                        // (a video's thumbnail is the camera's: the freedesktop thumbnail spec)
                        source: cell.video ? "file://" + StandardPaths.writableLocation(StandardPaths.GenericCacheLocation).toString().replace("file://", "")
                                             + "/thumbnails/large/" + Qt.md5("file://" + cell.filePath) + ".png"
                                           : "file://" + cell.filePath
                        sourceSize: Qt.size(grid.cellWidth * 2, grid.cellHeight * 2)
                        fillMode: Image.PreserveAspectCrop
                        autoTransform: true
                        asynchronous: true
                        clip: true
                        opacity: cell.marked ? 0.7 : 1
                    }
                    Text {
                        anchors { left: parent.left; bottom: parent.bottom; margins: 8 }
                        visible: cell.video
                        text: "\u{F040A}"
                        color: "#ffffff"
                        font { family: Theme.font; pixelSize: 20 }
                    }
                    Mark {
                        anchors { right: parent.right; top: parent.top; margins: 8 }
                        visible: picker.chooser.multiple
                        on: cell.marked
                    }
                    TapHandler { onTapped: picker.tapped(cell.filePath) }
                }
                Text {
                    anchors.centerIn: parent
                    visible: grid.count === 0
                    text: qsTr("Ingen bilder her")
                    color: Theme.muted
                    font { family: Theme.font; pixelSize: 15 }
                }
            }
        }

        // --- the folders -----------------------------------------------------------------------
        Item {
            anchors { left: parent.left; right: parent.right; top: tabs.bottom; bottom: parent.bottom; topMargin: 10 }
            visible: picker.tab === "files" || !tabs.visible

            // where: the places, then the way here
            ListView {
                id: places
                anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 16; rightMargin: 16 }
                height: 36
                orientation: ListView.Horizontal
                spacing: 8
                clip: true
                model: [{ name: qsTr("Hjem"), path: picker.home },
                        { name: qsTr("Nedlastinger"), path: picker.home + "/Downloads" },
                        { name: qsTr("Dokumenter"), path: picker.home + "/Documents" },
                        { name: qsTr("Bilder"), path: picker.home + "/Pictures" }]
                delegate: Chip {
                    required property var modelData
                    label: modelData.name
                    on: picker.folder === modelData.path
                    onChosen: picker.folder = modelData.path
                }
            }
            Item {
                id: way
                anchors { left: parent.left; right: parent.right; top: places.bottom; topMargin: 10 }
                height: 40
                Text {
                    id: up
                    anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter }
                    visible: picker.folder !== "/"
                    text: "\u{F0141}"
                    color: Theme.accent
                    font { family: Theme.font; pixelSize: 24 }
                    TapHandler {
                        margin: 14
                        onTapped: picker.folder = picker.folder.replace(/\/[^\/]+\/?$/, "") || "/"
                    }
                }
                Text {
                    anchors { left: up.right; leftMargin: 12; right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
                    elide: Text.ElideLeft
                    text: picker.folder.startsWith(picker.home) ? "~" + picker.folder.slice(picker.home.length) : picker.folder
                    color: Theme.muted
                    font { family: Theme.font; pixelSize: 14 }
                }
            }
            // (saving: what it is saved as)
            Rectangle {
                id: saveAs
                anchors { left: parent.left; right: parent.right; top: way.bottom; leftMargin: 16; rightMargin: 16; topMargin: 6 }
                visible: picker.chooser.saving
                height: visible ? 48 : 0
                radius: 14
                color: Theme.panel
                border.color: Theme.line
                Text {
                    anchors { fill: parent; leftMargin: 14; rightMargin: 14 }
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideMiddle
                    text: "\u{F0193}  " + picker.chooser.names.join(", ")
                    color: Theme.fg
                    font { family: Theme.font; pixelSize: 15 }
                }
            }
            FolderListModel {
                id: files
                folder: "file://" + picker.folder
                showDirsFirst: true
                showHidden: false
                showFiles: !picker.chooser.directory
                nameFilters: picker.chooser.patterns.length > 0 && !picker.chooser.saving ? picker.chooser.patterns : ["*"]
                sortField: FolderListModel.Name
            }
            ListView {
                id: list
                anchors { left: parent.left; right: parent.right; top: saveAs.bottom; bottom: parent.bottom; topMargin: 8 }
                clip: true
                model: files
                boundsBehavior: Theme.boundsBehavior
                maximumFlickVelocity: Theme.flickVelocity
                flickDeceleration: Theme.flickDeceleration
                delegate: Rectangle {
                    id: row
                    required property string fileName
                    required property string filePath
                    required property bool fileIsDir
                    required property var fileModified
                    readonly property bool marked: picker.chosen.indexOf(filePath) >= 0
                    readonly property bool picture: /\.(jpe?g|png|gif|webp|avif|bmp)$/i.test(fileName)
                    width: list.width
                    height: 60
                    color: rowTap.pressed ? Theme.panel : "transparent"
                    // a picture shown as itself; anything else by its kind
                    Item {
                        id: icon
                        anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                        width: 44
                        height: 44
                        Image {
                            anchors.fill: parent
                            visible: row.picture
                            source: row.picture ? "file://" + row.filePath : ""
                            sourceSize: Qt.size(88, 88)
                            fillMode: Image.PreserveAspectCrop
                            autoTransform: true
                            asynchronous: true
                            clip: true
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: !row.picture
                            text: row.fileIsDir ? "\u{F024B}" : "\u{F0214}"
                            color: row.fileIsDir ? Theme.accent : Theme.muted
                            font { family: Theme.font; pixelSize: 28 }
                        }
                    }
                    Column {
                        anchors { left: icon.right; leftMargin: 14; right: mark.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        Text {
                            width: parent.width
                            elide: Text.ElideMiddle
                            text: row.fileName
                            color: Theme.fg
                            font { family: Theme.font; pixelSize: 15 }
                        }
                        Text {
                            width: parent.width
                            visible: !row.fileIsDir
                            text: Qt.formatDateTime(row.fileModified, "d. MMM yyyy  HH:mm")
                            color: Theme.muted
                            font { family: Theme.font; pixelSize: 12 }
                        }
                    }
                    Mark {
                        id: mark
                        anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
                        visible: picker.chooser.multiple && !row.fileIsDir && !picker.chooser.saving
                        on: row.marked
                    }
                    TapHandler {
                        id: rowTap
                        onTapped: {
                            if (row.fileIsDir)
                                picker.folder = row.filePath
                            else if (!picker.chooser.saving && !picker.chooser.directory)
                                picker.tapped(row.filePath)
                        }
                    }
                }
                Text {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    text: qsTr("Tom mappe")
                    color: Theme.muted
                    font { family: Theme.font; pixelSize: 15 }
                }
            }
        }
    }
}
