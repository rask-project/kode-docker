# Docker for Kode

Build a [CMake plugin](https://github.com/rask-project/kode-cmake) project
in a Docker container from [Kode](https://rask-project.github.io/kode/): an
image holding the SDK (a toolchain, a Qt, the libraries) configures, builds,
tests and runs the project, here or on an SSH folder's host. It needs the
CMake plugin (it adds to it; the CMake plugin works without it).

## Installing

A Kode with plugin SDK 1.19, the CMake plugin, and Docker where the project
is: on a Mac, [Colima](https://github.com/abiosoft/colima) (`brew install
colima docker`, then `colima start --vm-type vz --vz-rosetta`), Docker
Desktop or OrbStack; on a Linux host, Docker Engine with the user in the
`docker` group (or Podman: set the plugin's command to `podman`). Keep
projects under your home folder on a Mac: it is what the VM shares.

## What it does

- **New Docker Configuration…** (the CMake plugin's Configuration menu):
  an image (those `docker image ls` lists, or typed: pulled the first time),
  its platform (`linux/amd64` on Apple silicon runs an amd64 image through
  Rosetta), the build folder and type, and what the image builds with, found
  by running it once: the C++ compilers on its PATH, its Qts (a
  `lib/cmake/Qt6` under `/opt`, `/usr/local` or `/usr/lib`), CMake,
  Ninja, and an SDK's CMake toolchain files (`/opt/*/*toolchain*.cmake`:
  the first is chosen, and with it the toolchain's compilers and Qt). It adds a configure
  preset to CMakeUserPresets.json, its `container` in Kode's vendor map,
  and chooses it.
- **The container**: one per project and settings (`kode-<hash>`), made by
  the first command and kept, idle, for the next ones; each command is a
  `docker exec`. The project is mounted at its own path (a build folder
  outside it, and each of `mounts`, too), so errors, `compile_commands.json`
  and CMake's File API name files as Kode sees them. Commands run as your
  user (`--user` your ids, `HOME=/tmp`; with a rootless Docker or Podman,
  the container's root, which is you there) unless the preset names a `user`;
  the preset's environment goes in with them. **Tools > Remove Docker
  Containers** removes the project's (the next command makes one again,
  from the image as it is then).
- **On a host**: an SSH folder's commands run there, so its Docker builds
  them; the image is pulled there.
- **From a Dockerfile**: `dockerfile` (relative to the project) in place of
  `image`, and `context` (its folder unless given): the image is built the
  first time and again when the Dockerfile changes (tagged
  `kode-image-<hash>:<its checksum>`; a change to the files it copies alone
  does not rebuild it: `docker image rm` the tag), the container made from
  the old one replaced. The build's output shows in the Build Output.
- **Containers** (a bottom panel page): the project's containers, the
  running ones first, each with its image and status: a terminal in it,
  Start or Stop, Remove; Remove All. Says so when Docker does not answer
  (Colima stopped).
- **Tools > Open Terminal in Container**: a shell (bash, else sh) in the
  project's running container (else its newest, started), in the project's
  folder: a tab of the [Konsoll plugin](https://github.com/rask-project/kode-konsoll)'s
  terminal where it is on, else Terminal; on a host, through ssh.
- **Dockerfiles linted** with [hadolint](https://github.com/hadolint/hadolint)
  (`brew install hadolint`) when it is on the PATH: its findings in the
  editor, as a file opens and is saved, and in Analyze Project.
- **The editor's language servers** in the container: clangd (and qmlls)
  when the image has it on its PATH, through the CMake plugin's
  configuration (Kode's `docs/DOCKER.md`, K3); else they run on this Mac.
  A file only the container has (the SDK's headers) does not open yet.
- **Run** runs the program in the container (a Linux program: a console
  one, or a Qt one with `QT_QPA_PLATFORM=offscreen` in Run Settings); deploy
  to an SSH device as the CMake plugin does.

In a preset, by hand (CMakePresets.json shares the image with the project):

```json
"vendor": {
  "rask-project.github.io/Kode/1.0": {
    "container": {
      "type": "docker",
      "image": "registry.example.com/sdk:1.0",
      "dockerfile": "or docker/Dockerfile, in place of image",
      "platform": "linux/amd64",
      "mounts": ["/Users/me/.ccache", "/data/cache:/cache:ro"],
      "options": ["--network=host"],
      "user": "root"
    }
  }
}
```

Not yet: the linters and formatters in the container, an SSH folder's
servers in its host's container, `.devcontainer/devcontainer.json` (K4).

## How it joins the CMake plugin

Through Kode's SDK only (`<Kode/Sdk/Builds.h>`, SDK 1.19): `DockerSupport`
is a `BuildExtension` (the Configuration menu's item and its sheet) whose
`DockerEnvironment` is a `BuildEnvironment`; the CMake plugin runs every
command of a configuration whose preset's `container.type` is `"docker"`
through its `wrap()`. Neither plugin sees the other's types.

## Layout

- `kode-plugin.json` — the manifest: activated with the CMake plugin (a
  folder with a CMakeLists.txt); Open Terminal in Container, Remove Docker
  Containers; the Containers page; hadolint for Dockerfiles; the `command`
  setting.
- `src/` — `DockerCommands` (the container's script, the Dockerfile's image,
  the containers' list, the terminal's script, images, the image's tools and
  the preset: what the tests reach), `DockerSupport` (the extension and the
  environment), `Containers` (the project's containers: the page's model and
  the terminal).
- `qml/` — `Service` (registers the extension, the commands),
  `DockerConfigurationSheet`, `ContainersPage`.
- `tests/` — `tst_docker`: the commands against a stand-in `docker`, and a
  real container when Docker runs (`KODE_TEST_DOCKER_IMAGE`, else
  `alpine:3`).

## Build and test

```sh
cmake -B build -G Ninja -DCMAKE_PREFIX_PATH=/opt/Qt/6.12.0/macos \
  -DKodeSdk_DIR=../kode/build/Qt_6_12_0_for_macOS_Debug/sdk
cmake --build build
ctest --test-dir build --output-on-failure
cmake --build build --target all_qmllint
kode --plugin-folder ../kode-cmake/build/plugin --plugin-folder build/plugin
```

`tools/fetch-sdk.sh` fetches a released SDK instead of a Kode build's.

## Releasing

Set `version` in `kode-plugin.json`, then tag it (`git tag v0.1.0 && git
push origin v0.1.0`): `.github/workflows/release.yml` builds, tests and
publishes the zip and its SHA-256 on a GitHub Release.
