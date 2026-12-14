#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QUrl>
#include <QVariantMap>

#include <optional>

namespace kode::docker
{

// A configure preset's `container` (Kode's vendor map, `type` "docker").
struct Container {
    QString image;
    // Instead of `image`: the image this Dockerfile makes (relative to the project), built when it changes.
    QString dockerfile;
    // Its build context; empty: the Dockerfile's folder.
    QString context;
    // "linux/amd64"; empty: the image's own.
    QString platform;
    // As `docker run --user` takes it; empty: the user's ids here.
    QString user;
    // Each a path, mounted at its own path, or "source:target[:options]".
    QStringList mounts;
    // More of `docker run`'s options, as typed.
    QStringList options;
};

// The label that names a container's project.
inline constexpr QStringView folderLabel{u"io.github.rask-project.kode.folder"};

// A preset's `container`; none: no image nor Dockerfile.
[[nodiscard]] std::optional<Container> containerFrom(const QVariantMap &settings);
// `text` as one word for sh.
[[nodiscard]] QString shellQuoted(const QString &text);
// The project's container for `container` ("kode-" and a hash of what makes it).
[[nodiscard]] QString containerName(const QString &root, const QString &build, const Container &container);

// What runs `command` (a program and its arguments) in the project's container
// with `docker` (its command: "docker", "podman"), as a program and its
// arguments here: the container started first when not running (the project
// at its own path, `build` too when outside it), then `docker exec` in the
// current folder with `environment`; the output and errors both on stdout.
[[nodiscard]] QStringList wrapped(
    const QString &docker,
    const QString &root,
    const QString &build,
    const Container &container,
    const QVariantMap &environment,
    const QStringList &command
);

// The project's containers removed, every one made for it.
[[nodiscard]] QStringList removeCommand(const QString &docker, const QString &root);

// One of the project's containers, as `docker ps` lists it.
struct ContainerRow {
    QString name;
    QString image;
    // "running", "exited", "created"…
    QString state;
    // "Up 2 hours", "Exited (0) 3 minutes ago".
    QString status;
};

// The project's containers, read by containersFrom().
[[nodiscard]] QStringList listCommand(const QString &docker, const QString &root);
[[nodiscard]] QList<ContainerRow> containersFrom(QStringView output);
// Docker's error as the user acts on it: one that does not answer (Colima stopped) said so.
[[nodiscard]] QString errorFrom(const QString &output);

// What sh runs for an interactive shell in container `name` (started first), in the project's folder.
[[nodiscard]] QString terminalCommand(const QString &docker, const QString &root, const QString &name);
// A script of this Mac running `command` through the login shell (its PATH has docker) where
// `folder` is: here, or on its host through ssh. It removes itself.
[[nodiscard]] QString terminalScript(const QString &command, const QUrl &folder);

// The images there are, each "repository:tag".
[[nodiscard]] QStringList imagesCommand(const QString &docker);
[[nodiscard]] QStringList imagesFrom(QStringView output);

// A Qt in an image: its prefix and version.
struct ImageQt {
    QString prefix;
    QString version;
};

// What an image builds with.
struct ImageTools {
    QString architecture;
    QString cmake;
    QStringList cxxCompilers;
    QList<ImageQt> qts;
    // CMake toolchain files an SDK put under /opt.
    QStringList toolchains;
    // Its path; empty: none.
    QString ninja;
};

// What toolsFrom() reads: `image` run once (removed after), on `platform`.
[[nodiscard]] QStringList toolsCommand(const QString &docker, const QString &image, const QString &platform);
[[nodiscard]] ImageTools toolsFrom(QStringView output);

// The C compiler beside a C++ one (g++-12: gcc-12; clang++: clang; c++: cc).
[[nodiscard]] QString cCompilerFor(const QString &cxx);

// New Docker Configuration's choice.
struct Choice {
    // As BuildProject::buildFolder() gives them.
    QString binaryDir;
    QString folder;
    QString buildType;
    // Empty: CMake's own.
    QString cxxCompiler;
    QString qtPrefix;
    QString toolchainFile;
    Container container;
    // Ninja's path in the image (the generator, its make program: a toolchain may name make); empty: none.
    QString ninja;
};

[[nodiscard]] QJsonObject configurePreset(const Choice &choice);

} // namespace kode::docker
