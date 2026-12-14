pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Rask.Controls
import Rask.Platform

import Kode.Sdk
import KodePlugins.Docker

// New Docker Configuration (the build plugin's Configuration menu): an image
// where the project is (listed, or typed), the platform it runs on, what it
// builds with (its compilers and Qts, found by running it once); Add writes a
// preset into CMakeUserPresets.json and chooses it.
Sheet {
    id: sheet

    // Given by the build plugin.
    property BuildProject project
    property DockerSupport support
    readonly property var tools: sheet.support?.tools ?? {}
    readonly property bool searching: sheet.tools.searching ?? false
    readonly property string image: imageBox.editText.trim()
    readonly property string platform: platformBox.currentIndex > 0 ? platformBox.currentText : ""
    readonly property var compilers: [qsTr("CMake's choice")].concat(sheet.tools.compilers ?? [])
    readonly property var toolchains: sheet.tools.toolchains ?? []
    readonly property var qts: [
        {
            title: qsTr("None"),
            prefix: ""
        }
    ].concat(sheet.tools.qts ?? [])

    function probe() {
        sheet.support?.probe(sheet.project?.folder ?? "", sheet.image, sheet.platform);
    }
    function add() {
        sheet.support.addConfiguration(sheet.project, {
            image: sheet.image,
            platform: sheet.platform,
            folder: buildField.text,
            buildType: typeBox.currentText,
            compiler: compilerBox.currentIndex > 0 ? compilerBox.currentText : "",
            qt: sheet.qts[qtBox.currentIndex]?.prefix ?? "",
            toolchainFile: toolchainBox.editText
        });
        sheet.close();
    }

    maximumWidth: 600
    onOpened: sheet.support?.findImages(sheet.project?.folder ?? "")

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            text: qsTr("New Docker Configuration")
            font.bold: true
            color: SystemColors.label
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Configure, build, tests and Run go through a container of the image, the project at its own path in it. A configure preset in CMakeUserPresets.json, yours alone.")
            wrapMode: Text.Wrap
            color: SystemColors.secondaryLabel
            font.pixelSize: 11
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 8

            Label {
                text: qsTr("Image")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ComboBox {
                    id: imageBox

                    Layout.fillWidth: true
                    editable: true
                    model: sheet.support?.images ?? []
                    onActivated: sheet.probe()
                    onAccepted: sheet.probe()
                }
                Button {
                    text: qsTr("Inspect")
                    enabled: !sheet.searching && sheet.image !== ""
                    onClicked: sheet.probe()
                }
            }
            Label {
                text: qsTr("Platform")
            }
            ComboBox {
                id: platformBox

                Layout.fillWidth: true
                model: [qsTr("The image's"), "linux/amd64", "linux/arm64"]
                onActivated: sheet.probe()
            }
            Label {
                text: qsTr("Folder")
            }
            TextField {
                id: buildField

                Layout.fillWidth: true
                text: "build/docker-" + typeBox.currentText.toLowerCase()
                placeholderText: qsTr("Relative to the project's folder, or absolute")
                font.family: "Menlo"
            }
            Label {
                text: qsTr("Build Type")
            }
            ComboBox {
                id: typeBox

                Layout.fillWidth: true
                model: ["Debug", "Release", "RelWithDebInfo", "MinSizeRel"]
            }
            Label {
                text: qsTr("C++ Compiler")
            }
            ComboBox {
                id: compilerBox

                Layout.fillWidth: true
                enabled: !sheet.searching
                model: sheet.compilers
            }
            Label {
                text: qsTr("Qt")
            }
            ComboBox {
                id: qtBox

                Layout.fillWidth: true
                enabled: !sheet.searching
                model: sheet.qts
                textRole: "title"
                // The first Qt found, until another is chosen; with a toolchain file, the toolchain's.
                currentIndex: sheet.qts.length > 1 && sheet.toolchains.length === 0 ? 1 : 0
            }
            Label {
                text: qsTr("Toolchain File")
            }
            ComboBox {
                id: toolchainBox

                Layout.fillWidth: true
                enabled: !sheet.searching
                editable: true
                // The SDK's own (it names the compilers, the sysroot and its Qt), else none.
                model: sheet.toolchains
                font.family: "Menlo"
            }
        }
        Label {
            Layout.fillWidth: true
            visible: sheet.searching || (sheet.tools.architecture ?? "") !== "" || (sheet.tools.error ?? "") !== ""
            text: sheet.searching ? qsTr("Looking into %1… (the first time, docker pulls it)").arg(sheet.image) : (sheet.tools.error ?? "") !== "" ? sheet.tools.error : qsTr("%1 · %2 · %3").arg(sheet.tools.architecture).arg(sheet.tools.cmake !== "" ? sheet.tools.cmake : qsTr("no cmake in the image")).arg(sheet.tools.ninja ? qsTr("Ninja") : qsTr("no Ninja"))
            wrapMode: Text.Wrap
            maximumLineCount: 6
            elide: Text.ElideRight
            color: (sheet.tools.error ?? "") !== "" || (!sheet.searching && sheet.tools.cmake === "") ? "#e0903a" : SystemColors.secondaryLabel
            font.pixelSize: 11
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
            }
            Button {
                text: qsTr("Cancel")
                onClicked: sheet.close()
            }
            Button {
                text: qsTr("Add")
                highlighted: true
                enabled: !sheet.searching && sheet.image !== "" && buildField.text.trim() !== ""
                onClicked: sheet.add()
            }
        }
    }
}
