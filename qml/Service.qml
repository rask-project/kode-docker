pragma ComponentBehavior: Bound

import QtQml

import Rask.Dialogs

import Kode.Sdk
import KodePlugins.Docker

// The plugin's service, made once when a folder with a CMakeLists.txt opens:
// the Docker support given to the build plugin's projects (BuildExtensions),
// its command from the plugin's settings; Remove Docker Containers and Open
// Terminal in Container (Tools), told in the status bar.
PluginService {
    id: service

    function load() {
        dockerSupport.docker = service.Plugin.setting("command") ?? "docker";
    }

    Component.onCompleted: {
        service.load();
        BuildExtensions.add(dockerSupport);
    }
    Component.onDestruction: BuildExtensions.remove(dockerSupport)
    Plugin.onSettingChanged: service.load()

    DockerSupport {
        id: dockerSupport

        configurationTitle: qsTr("New Docker Configuration…")
        configurationSheet: Component {
            DockerConfigurationSheet {
                support: dockerSupport
            }
        }
        onContainersRemoved: (count, error) => {
            removed.text = error !== "" ? error : count === 0 ? qsTr("No Docker container to remove.") : qsTr("%n Docker container(s) removed.", "", count);
            removedShown.restart();
        }
    }

    Command {
        name: "docker.removeContainers"
        onTriggered: removeQuestion.open()
    }
    Command {
        name: "docker.openTerminal"
        onTriggered: {
            terminals.folder = Workspace.folder;
            terminals.openTerminal("");
        }
    }

    // Open Terminal in Container's: the active folder's containers.
    Containers {
        id: terminals

        docker: dockerSupport.docker
        onTold: message => {
            removed.text = message;
            removedShown.restart();
        }
    }

    // App-modal: a command has no window of its own.
    Alert {
        id: removeQuestion

        style: Alert.Warning
        text: qsTr("Remove this project's Docker containers?")
        informativeText: qsTr("What was made in them outside the project's folders is lost; the next command makes a new one from the image.")
        buttons: [qsTr("Remove"), qsTr("Cancel")]
        onFinished: button => {
            if (button === 0)
                dockerSupport.removeContainers(Workspace.folder);
        }
    }

    Notification {
        id: removed

        active: removedShown.running
    }

    Timer {
        id: removedShown

        interval: 4000
    }
}
