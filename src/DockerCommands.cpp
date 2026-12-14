#include "DockerCommands.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QObject>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::docker
{

namespace
{

QStringList stringsOf(const QVariant &value)
{
    if (value.typeId() == QMetaType::QString) {
        const QString text{value.toString().trimmed()};
        return text.isEmpty() ? QStringList{} : QStringList{text};
    }
    QStringList strings;
    std::ranges::for_each(value.toList(), [&strings](const QVariant &item) {
        if (const QString text{item.toString().trimmed()}; !text.isEmpty()) {
            strings.append(text);
        }
    });
    return strings;
}

bool isInside(const QString &path, const QString &folder)
{
    const QString cleanFolder{QDir::cleanPath(folder)};
    const QString cleanPath{QDir::cleanPath(path)};
    return cleanPath == cleanFolder || cleanPath.startsWith(cleanFolder + u'/');
}

// The folders mounted at their own paths, then the mounts as typed.
QStringList mountOptions(const QString &root, const QString &build, const Container &container)
{
    QStringList paths{QDir::cleanPath(root)};
    if (!build.isEmpty() && !isInside(build, root)) {
        paths.append(QDir::cleanPath(build));
    }
    QStringList options;
    std::ranges::for_each(container.mounts, [&](const QString &mount) {
        if (mount.contains(u':')) {
            options << u"-v"_s << mount;
        } else if (!paths.contains(QDir::cleanPath(mount))) {
            paths.append(QDir::cleanPath(mount));
        }
    });
    QStringList own;
    std::ranges::for_each(paths, [&own](const QString &path) { own << u"-v"_s << path + u':' + path; });
    return own + options;
}

QString quotedAll(const QStringList &words)
{
    QStringList quoted;
    std::ranges::transform(words, std::back_inserter(quoted), shellQuoted);
    return quoted.join(u' ');
}

// Sets `image` for the script: the preset's, else its Dockerfile's (tagged by the file's checksum),
// built when missing (its output on stderr: a task's output, not a listing's), the container made
// from an older one removed.
QString imageScript(const QString &program, const QString &root, const QString &name, const Container &container)
{
    if (container.dockerfile.isEmpty()) {
        return u"image="_s + shellQuoted(container.image) + u'\n';
    }
    const QString file{QDir::cleanPath(QDir{root}.absoluteFilePath(container.dockerfile))};
    const QString context{
        container.context.isEmpty() ? QFileInfo{file}.path()
                                    : QDir::cleanPath(QDir{root}.absoluteFilePath(container.context))
    };
    const QByteArray hash{QCryptographicHash::hash(file.toUtf8(), QCryptographicHash::Sha1).toHex()};
    const QString platform{
        container.platform.isEmpty() ? QString{} : u" --platform "_s + shellQuoted(container.platform)
    };
    return u"[ -f "_s + shellQuoted(file) + u" ] || { printf '%s\\n' "_s +
           shellQuoted(QObject::tr("No Dockerfile at %1").arg(file)) +
           u"; exit 125; }\n"
           "image=\"kode-image-"_s +
           QString::fromLatin1(hash.left(12)) + u":$(cksum < "_s + shellQuoted(file) +
           u" | cut -d ' ' -f 1)\"\n"
           "if ! "_s +
           program +
           u" image inspect \"$image\" >/dev/null 2>&1; then\n"
           "  printf '%s\\n' \"Building $image from "_s +
           file + u"\" >&2\n  "_s + program + u" build"_s + platform + u" -t \"$image\" -f "_s + shellQuoted(file) +
           u' ' + shellQuoted(context) +
           u" >&2 || exit 125\n"
           "fi\n"
           "made=$("_s +
           program + u" inspect -f '{{.Config.Image}}' "_s + name +
           u" 2>/dev/null)\n"
           "[ -z \"$made\" ] || [ \"$made\" = \"$image\" ] || "_s +
           program + u" rm -f "_s + name + u" >/dev/null 2>&1\n"_s;
}

} // namespace

std::optional<Container> containerFrom(const QVariantMap &settings)
{
    Container container{
        .image = settings.value(u"image"_s).toString().trimmed(),
        .dockerfile = settings.value(u"dockerfile"_s).toString().trimmed(),
        .context = settings.value(u"context"_s).toString().trimmed(),
        .platform = settings.value(u"platform"_s).toString().trimmed(),
        .user = settings.value(u"user"_s).toString().trimmed(),
        .mounts = stringsOf(settings.value(u"mounts"_s)),
        .options = stringsOf(settings.value(u"options"_s)),
    };
    if (container.image.isEmpty() && container.dockerfile.isEmpty()) {
        return std::nullopt;
    }
    return container;
}

QString shellQuoted(const QString &text)
{
    static const QString plain{u"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-./:=@%+,"_s};
    if (!text.isEmpty() && std::ranges::all_of(text, [](QChar c) { return plain.contains(c); })) {
        return text;
    }
    QString quoted{text};
    quoted.replace(u"'"_s, u"'\\''"_s);
    return u'\'' + quoted + u'\'';
}

QString containerName(const QString &root, const QString &build, const Container &container)
{
    const QStringList made{
        QStringList{container.image, container.dockerfile, container.context, container.platform, container.user} +
        mountOptions(root, build, container) + container.options
    };
    const QByteArray hash{QCryptographicHash::hash(made.join(u'\n').toUtf8(), QCryptographicHash::Sha1).toHex()};
    return u"kode-"_s + QString::fromLatin1(hash.left(12));
}

QStringList wrapped(
    const QString &docker,
    const QString &root,
    const QString &build,
    const Container &container,
    const QVariantMap &environment,
    const QStringList &command
)
{
    const QString name{shellQuoted(containerName(root, build, container))};
    const QString program{shellQuoted(docker)};
    QStringList run{u"-d"_s, u"--init"_s, u"--label"_s, folderLabel.toString() + u'=' + QDir::cleanPath(root)};
    if (!container.platform.isEmpty()) {
        run << u"--platform"_s << container.platform;
    }
    if (!container.user.isEmpty()) {
        run << u"--user"_s << container.user;
    }
    run << mountOptions(root, build, container) << container.options;
    run << u"--entrypoint"_s << u"/bin/sh"_s;
    // The user's ids here unless the preset names one; a rootless Docker's (and Podman's) root, which
    // is the user here (an image's USER would be someone else). HOME somewhere it may write.
    const bool podman{QFileInfo{docker}.fileName() == u"podman"_s};
    const QString user{
        !container.user.isEmpty() ? QString{}
        : podman
            ? u"as=\"--user 0:0\"\n"_s
            : u"as=\"--user $(id -u):$(id -g)\"\n"
              "case $("_s +
                  program +
                  u" info --format '{{.SecurityOptions}}' 2>/dev/null) in *rootless*) as=\"--user 0:0\" ;; esac\n"_s
    };
    const QString as{container.user.isEmpty() ? u" $as -e HOME=/tmp"_s : QString{}};

    QStringList exec{u"exec"_s, u"-i"_s};
    for (auto variable{environment.constBegin()}; variable != environment.constEnd(); ++variable) {
        exec << u"-e"_s << variable.key() + u'=' + variable.value().toString();
    }
    const QString status{program + u" inspect -f '{{.State.Status}}' "_s + name + u" 2>/dev/null"_s};
    // Making or starting the container says nothing unless it fails (a listing's stdout is data);
    // the command's errors join its output.
    const QString script{
        imageScript(program, root, name, container) + u"case $("_s + status +
        u") in\n"
        "running) ;;\n"
        "'') "_s +
        user + u"made=$("_s + program + u" run --name "_s + name + as + u' ' + quotedAll(run) +
        u" \"$image\" -c 'while sleep 3600; do :; done' 2>&1) || [ \"$("_s + status +
        u")\" = running ] || { printf '%s\\n' \"$made\"; exit 125; } ;;\n"
        "*) made=$("_s +
        program + u" start "_s + name +
        u" 2>&1) || { printf '%s\\n' \"$made\"; exit 125; } ;;\n"
        "esac\n"
        "exec "_s +
        program + u' ' + quotedAll(exec) + u" -w \"$PWD\" "_s + name + u" \"$@\" 2>&1"_s
    };
    return QStringList{u"sh"_s, u"-c"_s, script, u"sh"_s} + command;
}

QStringList removeCommand(const QString &docker, const QString &root)
{
    const QString program{shellQuoted(docker)};
    return {
        u"sh"_s,
        u"-c"_s,
        u"ids=$("_s + program + u" ps -aq --filter "_s +
            shellQuoted(u"label="_s + folderLabel.toString() + u'=' + QDir::cleanPath(root)) +
            u"); [ -z \"$ids\" ] || exec "_s + program + u" rm -f $ids 2>&1"_s,
    };
}

QStringList listCommand(const QString &docker, const QString &root)
{
    return {
        docker,
        u"ps"_s,
        u"-a"_s,
        u"--filter"_s,
        u"label="_s + folderLabel.toString() + u'=' + QDir::cleanPath(root),
        u"--format"_s,
        u"{{.Names}}\t{{.Image}}\t{{.State}}\t{{.Status}}"_s,
    };
}

QList<ContainerRow> containersFrom(QStringView output)
{
    QList<ContainerRow> rows;
    for (const QStringView line : output.split(u'\n', Qt::SkipEmptyParts)) {
        const QList<QStringView> fields{line.split(u'\t')};
        if (fields.size() < 4) {
            continue;
        }
        rows.append(ContainerRow{
            .name = fields.at(0).trimmed().toString(),
            .image = fields.at(1).toString(),
            .state = fields.at(2).toString(),
            .status = fields.at(3).trimmed().toString(),
        });
    }
    // The running ones first.
    std::ranges::stable_partition(rows, [](const ContainerRow &row) { return row.state == u"running"_s; });
    return rows;
}

QString errorFrom(const QString &output)
{
    if (output.contains(u"Cannot connect to the Docker daemon"_s) || output.contains(u"docker.sock"_s)) {
        return QObject::tr("Docker is not running (with Colima: colima start).");
    }
    return output.trimmed();
}

QString terminalCommand(const QString &docker, const QString &root, const QString &name)
{
    const QString program{shellQuoted(docker)};
    return program + u" start "_s + shellQuoted(name) + u" >/dev/null && exec "_s + program + u" exec -it -w "_s +
           shellQuoted(QDir::cleanPath(root)) + u' ' + shellQuoted(name) +
           u" sh -c 'if command -v bash >/dev/null 2>&1; then exec bash; fi; exec sh'"_s;
}

QString terminalScript(const QString &command, const QUrl &folder)
{
    const QString script{u"#!/bin/sh\nrm -f \"$0\"\n"_s};
    if (folder.scheme() != u"ssh"_s) {
        return script + u"exec \"${SHELL:-/bin/zsh}\" -lc "_s + shellQuoted(command) + u'\n';
    }
    const QString destination{folder.userName().isEmpty() ? folder.host() : folder.userName() + u'@' + folder.host()};
    const QString port{folder.port() > 0 ? u" -p "_s + QString::number(folder.port()) : QString{}};
    return script + u"exec /usr/bin/ssh -t"_s + port + u' ' + shellQuoted(destination) + u' ' +
           shellQuoted(u"exec \"${SHELL:-/bin/sh}\" -lc "_s + shellQuoted(command)) + u'\n';
}

QStringList imagesCommand(const QString &docker)
{
    return {docker, u"image"_s, u"ls"_s, u"--format"_s, u"{{.Repository}}:{{.Tag}}"_s};
}

QStringList imagesFrom(QStringView output)
{
    QStringList images;
    for (const QStringView line : output.split(u'\n', Qt::SkipEmptyParts)) {
        const QString image{line.trimmed().toString()};
        if (!image.isEmpty() && !image.contains(u"<none>"_s) && !images.contains(image)) {
            images.append(image);
        }
    }
    images.sort();
    return images;
}

QStringList toolsCommand(const QString &docker, const QString &image, const QString &platform)
{
    QStringList command{docker, u"run"_s, u"--rm"_s, u"-i"_s};
    if (!platform.isEmpty()) {
        command << u"--platform"_s << platform;
    }
    command << u"--entrypoint"_s << u"/bin/sh"_s << image << u"-c"_s << uR"sh(printf 'arch\t%s\n' "$(uname -m)"
command -v cmake >/dev/null 2>&1 && printf 'cmake\t%s\n' "$(cmake --version | head -n 1)"
p=$(command -v ninja) && printf 'ninja\t%s\n' "$p"
versioned=$(IFS=:; for d in $PATH; do ls "$d" 2>/dev/null; done | grep -E '^([A-Za-z0-9_]+-)*(g\+\+|clang\+\+)(-[0-9]+)?$' | sort -u)
for c in g++ clang++ c++ $versioned; do p=$(command -v "$c") && printf 'cxx\t%s\n' "$p"; done
for f in /opt/Qt/*/*/lib/cmake/Qt6 /opt/*/lib/cmake/Qt6 /opt/*/*/lib/cmake/Qt6 /usr/local/*/lib/cmake/Qt6 /usr/lib/cmake/Qt6 /usr/lib/*/cmake/Qt6; do
  [ -f "$f/Qt6ConfigVersion.cmake" ] || continue
  v=$(sed -n 's/^set(PACKAGE_VERSION "\(.*\)")/\1/p' "$f/Qt6ConfigVersion.cmake")
  printf 'qt\t%s\t%s\n' "$(cd "$f/../../.." && pwd)" "$v"
done
for f in /opt/*/*toolchain*.cmake /opt/*/*/*toolchain*.cmake; do [ -f "$f" ] && printf 'toolchain\t%s\n' "$f"; done
exit 0)sh"_s;
    return command;
}

ImageTools toolsFrom(QStringView output)
{
    ImageTools tools;
    for (const QStringView line : output.split(u'\n', Qt::SkipEmptyParts)) {
        const QList<QStringView> fields{line.split(u'\t')};
        if (fields.size() < 2) {
            continue;
        }
        const QStringView key{fields.first()};
        const QString value{fields.at(1).toString()};
        if (key == u"arch") {
            tools.architecture = value;
        } else if (key == u"cmake") {
            tools.cmake = value;
        } else if (key == u"ninja") {
            tools.ninja = value;
        } else if (key == u"toolchain" && !tools.toolchains.contains(value)) {
            tools.toolchains.append(value);
        } else if (key == u"cxx" && !tools.cxxCompilers.contains(value)) {
            tools.cxxCompilers.append(value);
        } else if (key == u"qt" && std::ranges::find(tools.qts, value, &ImageQt::prefix) == tools.qts.end()) {
            tools.qts.append(
                ImageQt{.prefix = value, .version = fields.size() > 2 ? fields.at(2).toString() : QString{}}
            );
        }
    }
    return tools;
}

QString cCompilerFor(const QString &cxx)
{
    const qsizetype slash{cxx.lastIndexOf(u'/')};
    QString name{cxx.sliced(slash + 1)};
    for (const auto &[from, to] : {std::pair{u"clang++"_s, u"clang"_s}, {u"g++"_s, u"gcc"_s}, {u"c++"_s, u"cc"_s}}) {
        if (const qsizetype at{name.lastIndexOf(from)}; at >= 0) {
            name.replace(at, from.size(), to);
            return cxx.first(slash + 1) + name;
        }
    }
    return {};
}

QJsonObject configurePreset(const Choice &choice)
{
    QJsonObject cache{
        {u"CMAKE_BUILD_TYPE"_s, choice.buildType},
        {u"CMAKE_EXPORT_COMPILE_COMMANDS"_s, u"ON"_s},
    };
    if (!choice.cxxCompiler.isEmpty()) {
        cache.insert(u"CMAKE_CXX_COMPILER"_s, choice.cxxCompiler);
        if (const QString c{cCompilerFor(choice.cxxCompiler)}; !c.isEmpty()) {
            cache.insert(u"CMAKE_C_COMPILER"_s, c);
        }
    }
    if (!choice.qtPrefix.isEmpty()) {
        cache.insert(u"CMAKE_PREFIX_PATH"_s, choice.qtPrefix);
    }
    if (!choice.ninja.isEmpty()) {
        cache.insert(u"CMAKE_MAKE_PROGRAM"_s, choice.ninja);
    }
    QJsonObject container{{u"type"_s, u"docker"_s}};
    if (!choice.container.image.isEmpty()) {
        container.insert(u"image"_s, choice.container.image);
    }
    if (!choice.container.dockerfile.isEmpty()) {
        container.insert(u"dockerfile"_s, choice.container.dockerfile);
    }
    if (!choice.container.context.isEmpty()) {
        container.insert(u"context"_s, choice.container.context);
    }
    if (!choice.container.platform.isEmpty()) {
        container.insert(u"platform"_s, choice.container.platform);
    }
    if (!choice.container.user.isEmpty()) {
        container.insert(u"user"_s, choice.container.user);
    }
    if (!choice.container.mounts.isEmpty()) {
        container.insert(u"mounts"_s, QJsonArray::fromStringList(choice.container.mounts));
    }
    if (!choice.container.options.isEmpty()) {
        container.insert(u"options"_s, QJsonArray::fromStringList(choice.container.options));
    }
    QJsonObject preset{
        {u"displayName"_s,
         u"%1 (%2, %3)"_s.arg(
             choice.folder,
             choice.buildType,
             choice.container.image.isEmpty() ? choice.container.dockerfile : choice.container.image
         )},
        {u"binaryDir"_s, choice.binaryDir},
        {u"cacheVariables"_s, cache},
        {u"vendor"_s, QJsonObject{{u"rask-project.github.io/Kode/1.0"_s, QJsonObject{{u"container"_s, container}}}}},
    };
    if (!choice.ninja.isEmpty()) {
        preset.insert(u"generator"_s, u"Ninja"_s);
    }
    if (!choice.toolchainFile.isEmpty()) {
        preset.insert(u"toolchainFile"_s, choice.toolchainFile);
    }
    return preset;
}

} // namespace kode::docker
