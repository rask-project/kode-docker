pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

import Rask.Controls
import Rask.Dialogs
import Rask.Platform

import Kode.Sdk
import KodePlugins.Docker

// Containers, a panel page: the containers made for the window's project, the
// running ones first; a terminal in one, started, stopped, removed.
Item {
    id: page

    // The window's, from Kode.
    property url folder
    // The last action's failure, until Refresh.
    property string message

    Containers {
        id: containers

        folder: page.folder
        docker: page.Plugin.setting("command") ?? "docker"
        onTold: message => page.message = message
    }

    // One container (`name`), else all of the project's.
    Alert {
        id: removeQuestion

        property string name

        function ask(name: string) {
            removeQuestion.name = name;
            removeQuestion.open();
        }

        window: page.Window.window
        style: Alert.Warning
        text: removeQuestion.name !== "" ? qsTr("Remove the container %1?").arg(removeQuestion.name) : qsTr("Remove this project's %n container(s)?", "", list.count)
        informativeText: qsTr("What was made in it outside the project's folders is lost; the next command makes a new one from the image.")
        buttons: [qsTr("Remove"), qsTr("Cancel")]
        onFinished: button => {
            if (button !== 0)
                return;
            if (removeQuestion.name !== "")
                containers.remove(removeQuestion.name);
            else
                containers.removeAll();
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 6
        spacing: 4

        RowLayout {
            Layout.fillWidth: true
            spacing: 4

            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.pixelSize: 11
                color: page.message !== "" || containers.error !== "" ? "#ff3b30" : SystemColors.secondaryLabel
                text: page.message !== "" ? page.message : containers.error !== "" ? containers.error : qsTr("%n container(s)", "", list.count)
            }
            BarButton {
                implicitWidth: 24
                implicitHeight: 24
                available: !containers.busy
                icon.name: "arrow.clockwise"
                icon.width: 14
                icon.height: 14
                toolTip: qsTr("Refresh")
                onClicked: {
                    if (!available)
                        return;
                    page.message = "";
                    containers.refresh();
                }
            }
            BarButton {
                implicitWidth: 24
                implicitHeight: 24
                available: !containers.busy && list.count > 0
                icon.name: "trash"
                icon.width: 14
                icon.height: 14
                toolTip: qsTr("Remove All")
                onClicked: {
                    if (available)
                        removeQuestion.ask("");
                }
            }
        }

        ListView {
            id: list

            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: containers
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: OverlayScrollBar {}

            delegate: Item {
                id: row

                required property string name
                required property string image
                required property string status
                required property bool running

                width: ListView.view.width
                height: 34

                Rectangle {
                    id: dot

                    anchors.left: parent.left
                    anchors.leftMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8
                    height: 8
                    radius: 4
                    color: row.running ? "#34c759" : SystemColors.tertiaryLabel
                }
                ColumnLayout {
                    anchors.left: dot.right
                    anchors.leftMargin: 8
                    anchors.right: actions.left
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 0

                    Label {
                        Layout.fillWidth: true
                        text: row.image
                        elide: Text.ElideMiddle
                        font.pixelSize: 12
                        color: SystemColors.label
                    }
                    Label {
                        Layout.fillWidth: true
                        text: row.name + " · " + row.status
                        elide: Text.ElideRight
                        font.pixelSize: 11
                        color: SystemColors.secondaryLabel
                    }
                }
                Row {
                    id: actions

                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    BarButton {
                        implicitWidth: 22
                        implicitHeight: 22
                        icon.name: "apple.terminal"
                        icon.width: 12
                        icon.height: 12
                        toolTip: qsTr("Open Terminal")
                        onClicked: containers.openTerminal(row.name)
                    }
                    BarButton {
                        implicitWidth: 22
                        implicitHeight: 22
                        available: !containers.busy
                        icon.name: row.running ? "stop.fill" : "play.fill"
                        icon.width: 12
                        icon.height: 12
                        toolTip: row.running ? qsTr("Stop") : qsTr("Start")
                        onClicked: {
                            if (!available)
                                return;
                            if (row.running)
                                containers.stop(row.name);
                            else
                                containers.start(row.name);
                        }
                    }
                    BarButton {
                        implicitWidth: 22
                        implicitHeight: 22
                        available: !containers.busy
                        icon.name: "trash"
                        icon.width: 12
                        icon.height: 12
                        toolTip: qsTr("Remove")
                        onClicked: {
                            if (available)
                                removeQuestion.ask(row.name);
                        }
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                width: parent.width - 24
                visible: list.count === 0 && containers.error === "" && !containers.busy
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font.pixelSize: 12
                color: SystemColors.secondaryLabel
                text: qsTr("No container yet: a Docker configuration makes one when it configures or builds.")
            }
        }
    }
}
