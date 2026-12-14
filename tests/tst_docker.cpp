#include "DockerCommands.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using kode::docker::Container;

namespace
{

// A docker that keeps its container's state in a file and runs exec's command here.
constexpr auto fakeDocker{R"sh(#!/bin/sh
printf '%s\n' "$*" >> "$FAKE_DOCKER/log"
case $1 in
info) [ -n "$FAKE_ROOTLESS" ] && echo "[name=seccomp,profile=builtin name=rootless]" || echo "[name=seccomp,profile=builtin]" ;;
inspect)
    case "$*" in
    *Config.Image*) [ -f "$FAKE_DOCKER/image" ] && cat "$FAKE_DOCKER/image" || exit 1 ;;
    *) [ -f "$FAKE_DOCKER/state" ] && cat "$FAKE_DOCKER/state" || { echo "No such object" >&2; exit 1; } ;;
    esac ;;
image) grep -qxF "$3" "$FAKE_DOCKER/images" 2>/dev/null ;;
build) while [ $# -gt 0 ]; do [ "$1" = -t ] && echo "$2" >> "$FAKE_DOCKER/images"; shift; done ;;
rm) rm -f "$FAKE_DOCKER/state" "$FAKE_DOCKER/image" ;;
run)
    case "$*" in *missing:1*) echo "pull access denied for missing" >&2; exit 1 ;; esac
    echo "WARNING: The requested platform does not match" >&2
    previous=; for word; do [ "$previous" = /bin/sh ] && echo "$word" > "$FAKE_DOCKER/image"; previous=$word; done
    echo running > "$FAKE_DOCKER/state"; echo 0123abcd ;;
start) echo running > "$FAKE_DOCKER/state" ;;
exec)
    shift; dir=
    while [ $# -gt 0 ]; do
        case $1 in -i) shift ;; -e) export "$2"; shift 2 ;; -w) dir=$2; shift 2 ;; *) break ;; esac
    done
    shift; cd "$dir" && exec "$@" ;;
esac
)sh"};

struct Ran {
    QString output;
    qint32 exitCode{-1};
};

Ran runIn(const QString &folder, const QStringList &command, const QString &fake)
{
    QProcess process;
    process.setWorkingDirectory(folder);
    QProcessEnvironment environment{QProcessEnvironment::systemEnvironment()};
    environment.insert(u"FAKE_DOCKER"_s, fake);
    process.setProcessEnvironment(environment);
    process.start(command.first(), command.sliced(1));
    process.waitForFinished();
    return {.output = QString::fromUtf8(process.readAllStandardOutput()), .exitCode = process.exitCode()};
}

QStringList logOf(const QString &fake)
{
    QFile log{fake + u"/log"_s};
    if (!log.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(log.readAll()).split(u'\n', Qt::SkipEmptyParts);
}

qsizetype countStarting(const QStringList &log, const QString &word)
{
    return std::ranges::count_if(log, [&word](const QString &line) { return line.startsWith(word + u' '); });
}

// The fake docker in `fake`, its path.
QString makeFakeDocker(const QString &fake)
{
    QDir{}.mkpath(fake);
    QFile docker{fake + u"/docker"_s};
    if (!docker.open(QIODevice::WriteOnly)) {
        return {};
    }
    docker.write(fakeDocker);
    docker.close();
    docker.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return docker.fileName();
}

void writeText(const QString &path, const QByteArray &text)
{
    QFile file{path};
    if (file.open(QIODevice::WriteOnly)) {
        file.write(text);
    }
}

} // namespace

class TestDocker : public QObject
{
    Q_OBJECT

private slots:
    void readsAContainer();
    void quotesForSh();
    void namesTheContainer();
    void runsInTheContainer();
    void removesTheProjectsContainers();
    void readsImagesAndTools();
    void writesThePreset();
    void buildsInARealContainer();
    void buildsTheDockerfilesImage();
    void listsTheProjectsContainers();
    void opensATerminal();
    void lintsDockerfiles();
};

void TestDocker::readsAContainer()
{
    QVERIFY(!kode::docker::containerFrom({{u"type"_s, u"docker"_s}}).has_value());
    const std::optional<Container> container{kode::docker::containerFrom({
        {u"image"_s, u" sdk:1 "_s},
        {u"platform"_s, u"linux/amd64"_s},
        {u"mounts"_s, u"/opt/cache"_s},
        {u"options"_s, QVariantList{u"--network=host"_s, u""_s}},
    })};
    QVERIFY(container.has_value());
    QCOMPARE(container->image, u"sdk:1"_s);
    QCOMPARE(container->platform, u"linux/amd64"_s);
    QCOMPARE(container->mounts, QStringList{u"/opt/cache"_s});
    QCOMPARE(container->options, QStringList{u"--network=host"_s});
}

void TestDocker::quotesForSh()
{
    QCOMPARE(kode::docker::shellQuoted(u"/opt/sdk:1"_s), u"/opt/sdk:1"_s);
    QCOMPARE(kode::docker::shellQuoted(u"a b"_s), u"'a b'"_s);
    QCOMPARE(kode::docker::shellQuoted(u"it's"_s), u"'it'\\''s'"_s);
    QCOMPARE(kode::docker::shellQuoted({}), u"''"_s);
}

void TestDocker::namesTheContainer()
{
    const Container sdk{.image = u"sdk:1"_s};
    const QString name{kode::docker::containerName(u"/p"_s, u"/p/build"_s, sdk)};
    QVERIFY(name.startsWith(u"kode-"_s));
    QCOMPARE(name.size(), 17);
    QCOMPARE(kode::docker::containerName(u"/p"_s, u"/p/build/other"_s, sdk), name);
    QVERIFY(kode::docker::containerName(u"/q"_s, u"/q/build"_s, sdk) != name);
    QVERIFY(kode::docker::containerName(u"/p"_s, u"/elsewhere"_s, sdk) != name);
    QVERIFY(kode::docker::containerName(u"/p"_s, u"/p/build"_s, Container{.image = u"sdk:2"_s}) != name);
}

void TestDocker::runsInTheContainer()
{
    const QTemporaryDir temporary;
    const QString fake{temporary.path() + u"/fake"_s};
    QVERIFY(QDir{}.mkpath(fake));
    QFile docker{fake + u"/docker"_s};
    QVERIFY(docker.open(QIODevice::WriteOnly));
    docker.write(fakeDocker);
    docker.close();
    docker.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    // Its real path: sh's pwd says /private/var for /var.
    const QString root{QFileInfo{temporary.path()}.canonicalFilePath() + u"/my project"_s};
    QVERIFY(QDir{}.mkpath(root + u"/build"_s));

    const Container container{.image = u"sdk:1"_s, .platform = u"linux/amd64"_s, .mounts = {u"/opt/cache"_s}};
    const QStringList command{kode::docker::wrapped(
        docker.fileName(),
        root,
        root + u"/build"_s,
        container,
        {{u"SDK"_s, u"/opt/sdk"_s}},
        {u"sh"_s, u"-c"_s, u"pwd; echo \"$SDK\"; echo oops >&2"_s}
    )};
    // Started, then run in the folder with the preset's environment; errors on stdout.
    Ran ran{runIn(root + u"/build"_s, command, fake)};
    QCOMPARE(ran.exitCode, 0);
    QCOMPARE(ran.output, root + u"/build\n/opt/sdk\noops\n"_s);
    QStringList log{logOf(fake)};
    QCOMPARE(countStarting(log, u"run"_s), 1);
    const QString run{*std::ranges::find_if(log, [](const QString &line) { return line.startsWith(u"run "_s); })};
    QVERIFY(run.contains(u"-v "_s + root + u':' + root));
    QVERIFY(!run.contains(u"-v "_s + root + u"/build"_s));
    QVERIFY(run.contains(u"-v /opt/cache:/opt/cache"_s));
    QVERIFY(run.contains(u"--platform linux/amd64"_s));
    QVERIFY(run.contains(u"--user "_s));
    QVERIFY(run.contains(u"-e HOME=/tmp"_s));
    QVERIFY(run.contains(u"io.github.rask-project.kode.folder="_s + root));
    QVERIFY(run.contains(u"--entrypoint /bin/sh sdk:1 -c"_s));

    // Running: not started again.
    ran = runIn(root, command, fake);
    QCOMPARE(ran.output, root + u"\n/opt/sdk\noops\n"_s);
    log = logOf(fake);
    QCOMPARE(countStarting(log, u"run"_s), 1);

    // Stopped (Docker restarted): started again as it was.
    QFile state{fake + u"/state"_s};
    QVERIFY(state.open(QIODevice::WriteOnly));
    state.write("exited\n");
    state.close();
    ran = runIn(root, command, fake);
    QCOMPARE(ran.exitCode, 0);
    log = logOf(fake);
    QCOMPARE(countStarting(log, u"start"_s), 1);
    QCOMPARE(countStarting(log, u"run"_s), 1);

    // A rootless Docker: its root, the user here.
    QVERIFY(QFile::remove(fake + u"/state"_s));
    qputenv("FAKE_ROOTLESS", "1");
    ran = runIn(root, command, fake);
    qunsetenv("FAKE_ROOTLESS");
    QCOMPARE(ran.exitCode, 0);
    log = logOf(fake);
    QCOMPARE(countStarting(log, u"run"_s), 2);
    const QString rootless{*std::ranges::find_last_if(log, [](const QString &line) {
                                return line.startsWith(u"run "_s);
                            }).begin()};
    QVERIFY(rootless.contains(u"--user 0:0"_s));
    QVERIFY(rootless.contains(u"-e HOME=/tmp"_s));

    // An image that cannot run: docker's words, and nothing run.
    QVERIFY(QFile::remove(fake + u"/state"_s));
    ran = runIn(
        root,
        kode::docker::wrapped(docker.fileName(), root, {}, Container{.image = u"missing:1"_s}, {}, {u"pwd"_s}),
        fake
    );
    QCOMPARE(ran.exitCode, 125);
    QCOMPARE(ran.output, u"pull access denied for missing\n"_s);

    // A command's exit code is its own.
    ran = runIn(root, kode::docker::wrapped(docker.fileName(), root, {}, container, {}, {u"false"_s}), fake);
    QCOMPARE(ran.exitCode, 1);
}

void TestDocker::removesTheProjectsContainers()
{
    const QStringList command{kode::docker::removeCommand(u"docker"_s, u"/my project/"_s)};
    QCOMPARE(command.first(), u"sh"_s);
    QVERIFY(command.last().contains(u"'label=io.github.rask-project.kode.folder=/my project'"_s));
}

void TestDocker::readsImagesAndTools()
{
    QCOMPARE(
        kode::docker::imagesFrom(u"sdk:1\n<none>:<none>\nalpine:3.20\nsdk:1\n"_s),
        (QStringList{u"alpine:3.20"_s, u"sdk:1"_s})
    );
    const kode::docker::ImageTools tools{kode::docker::toolsFrom(
        u"arch\tx86_64\ncmake\tcmake version "
        u"3.28.3\nninja\t/usr/bin/ninja\ncxx\t/usr/bin/g++\ncxx\t/usr/bin/clang++-18\n"
        "cxx\t/usr/bin/g++\nqt\t/opt/Qt/6.8.3/gcc_64\t6.8.3\ntoolchain\t/opt/sdk/sdk-toolchain.cmake\n"_s
    )};
    QCOMPARE(tools.architecture, u"x86_64"_s);
    QCOMPARE(tools.cmake, u"cmake version 3.28.3"_s);
    QCOMPARE(tools.ninja, u"/usr/bin/ninja"_s);
    QCOMPARE(tools.cxxCompilers, (QStringList{u"/usr/bin/g++"_s, u"/usr/bin/clang++-18"_s}));
    QCOMPARE(tools.qts.size(), 1);
    QCOMPARE(tools.qts.first().prefix, u"/opt/Qt/6.8.3/gcc_64"_s);
    QCOMPARE(tools.qts.first().version, u"6.8.3"_s);
    QCOMPARE(tools.toolchains, QStringList{u"/opt/sdk/sdk-toolchain.cmake"_s});

    QCOMPARE(kode::docker::cCompilerFor(u"/usr/bin/g++-12"_s), u"/usr/bin/gcc-12"_s);
    QCOMPARE(kode::docker::cCompilerFor(u"/usr/bin/clang++"_s), u"/usr/bin/clang"_s);
    QCOMPARE(kode::docker::cCompilerFor(u"/usr/bin/x86_64-linux-gnu-g++"_s), u"/usr/bin/x86_64-linux-gnu-gcc"_s);
    QCOMPARE(kode::docker::cCompilerFor(u"/usr/bin/c++"_s), u"/usr/bin/cc"_s);
}

void TestDocker::writesThePreset()
{
    const QJsonObject preset{kode::docker::configurePreset({
        .binaryDir = u"${sourceDir}/build/docker-debug"_s,
        .folder = u"build/docker-debug"_s,
        .buildType = u"Debug"_s,
        .cxxCompiler = u"/usr/bin/g++"_s,
        .qtPrefix = u"/opt/Qt/6.8.3/gcc_64"_s,
        .toolchainFile = {},
        .container = {.image = u"sdk:1"_s, .platform = u"linux/amd64"_s},
        .ninja = u"/usr/bin/ninja"_s,
    })};
    QCOMPARE(preset[u"binaryDir"_s].toString(), u"${sourceDir}/build/docker-debug"_s);
    QCOMPARE(preset[u"generator"_s].toString(), u"Ninja"_s);
    QVERIFY(!preset.contains(u"toolchainFile"_s));
    const QJsonObject cache{preset[u"cacheVariables"_s].toObject()};
    QCOMPARE(cache[u"CMAKE_C_COMPILER"_s].toString(), u"/usr/bin/gcc"_s);
    QCOMPARE(cache[u"CMAKE_MAKE_PROGRAM"_s].toString(), u"/usr/bin/ninja"_s);
    QCOMPARE(cache[u"CMAKE_PREFIX_PATH"_s].toString(), u"/opt/Qt/6.8.3/gcc_64"_s);
    const QJsonObject container{preset[u"vendor"_s][u"rask-project.github.io/Kode/1.0"_s][u"container"_s].toObject()};
    QCOMPARE(container[u"type"_s].toString(), u"docker"_s);
    QCOMPARE(container[u"image"_s].toString(), u"sdk:1"_s);
    QCOMPARE(container[u"platform"_s].toString(), u"linux/amd64"_s);
    QVERIFY(!container.contains(u"mounts"_s));
}

void TestDocker::buildsInARealContainer()
{
    const QString docker{QStandardPaths::findExecutable(u"docker"_s)};
    if (docker.isEmpty() || QProcess::execute(docker, {u"info"_s}) != 0) {
        QSKIP("No docker running.");
    }
    const QString image{qEnvironmentVariable("KODE_TEST_DOCKER_IMAGE", u"alpine:3"_s)};
    // Under the home folder: what Colima and Docker Desktop share with their VM.
    QTemporaryDir temporary{QDir::homePath() + u"/.kode-docker-test-XXXXXX"_s};
    const QString root{QFileInfo{temporary.path()}.canonicalFilePath()};
    const Container container{.image = image};
    const QStringList command{kode::docker::wrapped(
        docker,
        root,
        root + u"/build"_s,
        container,
        {},
        {u"sh"_s, u"-c"_s, u"pwd; touch made; id -u"_s}
    )};
    const Ran ran{runIn(root, command, {})};
    // Listed as the project's.
    QProcess lister;
    const QStringList list{kode::docker::listCommand(docker, root)};
    lister.start(list.first(), list.sliced(1));
    QVERIFY(lister.waitForFinished());
    const QList<kode::docker::ContainerRow> rows{
        kode::docker::containersFrom(QString::fromUtf8(lister.readAllStandardOutput()))
    };
    QProcess::execute(u"sh"_s, kode::docker::removeCommand(docker, root).sliced(1));
    QVERIFY2(ran.exitCode == 0, qPrintable(ran.output));
    QVERIFY(ran.output.startsWith(root + u'\n'));
    // Written as the user here.
    QVERIFY(QFileInfo{root + u"/made"_s}.isWritable());
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.first().state, u"running"_s);

    // From a Dockerfile: its image built, then used.
    writeText(root + u"/Dockerfile"_s, "FROM " + image.toUtf8() + "\nRUN touch /from-dockerfile\n");
    const QStringList fromFile{kode::docker::wrapped(
        docker,
        root,
        root + u"/build"_s,
        Container{.dockerfile = u"Dockerfile"_s},
        {},
        {u"sh"_s, u"-c"_s, u"test -f /from-dockerfile && echo built"_s}
    )};
    const Ran built{runIn(root, fromFile, {})};
    QProcess::execute(u"sh"_s, kode::docker::removeCommand(docker, root).sliced(1));
    const QByteArray hash{
        QCryptographicHash::hash((root + u"/Dockerfile"_s).toUtf8(), QCryptographicHash::Sha1).toHex().left(12)
    };
    QProcess::execute(
        u"sh"_s,
        {u"-c"_s,
         u"\"$0\" image rm $(\"$0\" image ls -q kode-image-"_s + QString::fromLatin1(hash) + u") >/dev/null"_s,
         docker}
    );
    QVERIFY2(built.exitCode == 0, qPrintable(built.output));
    QCOMPARE(built.output, u"built\n"_s);
}

void TestDocker::buildsTheDockerfilesImage()
{
    const QTemporaryDir temporary;
    const QString fake{temporary.path() + u"/fake"_s};
    const QString docker{makeFakeDocker(fake)};
    QVERIFY(!docker.isEmpty());
    const QString root{QFileInfo{temporary.path()}.canonicalFilePath() + u"/project"_s};
    QVERIFY(QDir{}.mkpath(root + u"/docker"_s));
    writeText(root + u"/docker/Dockerfile"_s, "FROM sdk:1\n");
    const std::optional<Container> container{kode::docker::containerFrom({{u"dockerfile"_s, u"docker/Dockerfile"_s}})};
    QVERIFY(container.has_value());
    const QStringList command{
        kode::docker::wrapped(docker, root, root + u"/build"_s, *container, {}, {u"echo"_s, u"inside"_s})
    };

    // Built once, from its folder, then the container made from it.
    Ran ran{runIn(root, command, fake)};
    QCOMPARE(ran.exitCode, 0);
    QCOMPARE(ran.output, u"inside\n"_s);
    QStringList log{logOf(fake)};
    QCOMPARE(countStarting(log, u"build"_s), 1);
    const QString build{*std::ranges::find_if(log, [](const QString &line) { return line.startsWith(u"build "_s); })};
    QVERIFY2(build.contains(u"-f "_s + root + u"/docker/Dockerfile "_s + root + u"/docker"_s), qPrintable(build));
    QVERIFY(build.contains(u"-t kode-image-"_s));
    const QString run{*std::ranges::find_if(log, [](const QString &line) { return line.startsWith(u"run "_s); })};
    QVERIFY(run.contains(u"--entrypoint /bin/sh kode-image-"_s));

    // The same Dockerfile: neither built nor made again.
    ran = runIn(root, command, fake);
    log = logOf(fake);
    QCOMPARE(countStarting(log, u"build"_s), 1);
    QCOMPARE(countStarting(log, u"run"_s), 1);

    // Changed: built again, the old image's container replaced.
    writeText(root + u"/docker/Dockerfile"_s, "FROM sdk:2\n");
    ran = runIn(root, command, fake);
    QCOMPARE(ran.exitCode, 0);
    log = logOf(fake);
    QCOMPARE(countStarting(log, u"build"_s), 2);
    QCOMPARE(countStarting(log, u"rm"_s), 1);
    QCOMPARE(countStarting(log, u"run"_s), 2);

    // None: said, nothing run.
    QVERIFY(QFile::remove(root + u"/docker/Dockerfile"_s));
    ran = runIn(root, command, fake);
    QCOMPARE(ran.exitCode, 125);
    QVERIFY(ran.output.contains(u"No Dockerfile at"_s));
}

void TestDocker::listsTheProjectsContainers()
{
    const QStringList command{kode::docker::listCommand(u"docker"_s, u"/p/"_s)};
    QVERIFY(command.contains(u"label=io.github.rask-project.kode.folder=/p"_s));
    const QList<kode::docker::ContainerRow> rows{
        kode::docker::containersFrom(u"kode-a\tsdk:1\texited\tExited (0) 3 minutes ago\n"
                                     "kode-b\tsdk:2\trunning\tUp 2 hours\n"
                                     "broken line\n"_s)
    };
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows.first().name, u"kode-b"_s);
    QCOMPARE(rows.first().status, u"Up 2 hours"_s);
    QCOMPARE(rows.last().state, u"exited"_s);
    QVERIFY(kode::docker::errorFrom(u"Cannot connect to the Docker daemon at unix:///x/docker.sock."_s)
                .contains(u"colima start"_s));
    QCOMPARE(kode::docker::errorFrom(u" no such container \n"_s), u"no such container"_s);
}

void TestDocker::opensATerminal()
{
    const QString command{kode::docker::terminalCommand(u"docker"_s, u"/my project"_s, u"kode-a"_s)};
    QVERIFY(command.startsWith(u"docker start kode-a >/dev/null && exec docker exec -it -w '/my project' kode-a sh"_s));

    // Here: through the login shell.
    const QString here{kode::docker::terminalScript(command, QUrl::fromLocalFile(u"/my project"_s))};
    QVERIFY(here.startsWith(u"#!/bin/sh\nrm -f \"$0\"\n"_s));
    QVERIFY(here.contains(u"-lc "_s + kode::docker::shellQuoted(command)));

    // On a host: ssh to it, the login shell there; sh parses it.
    const QString there{kode::docker::terminalScript(command, QUrl{u"ssh://me@box:2222/home/me/p"_s})};
    QVERIFY2(there.contains(u"exec /usr/bin/ssh -t -p 2222 me@box "_s), qPrintable(there));
    const QTemporaryDir temporary;
    writeText(temporary.path() + u"/t.sh"_s, there.toUtf8());
    QProcess check;
    check.start(u"/bin/sh"_s, {u"-n"_s, temporary.path() + u"/t.sh"_s});
    QVERIFY(check.waitForFinished());
    QCOMPARE(check.exitCode(), 0);
}

void TestDocker::lintsDockerfiles()
{
    QFile manifest{QStringLiteral(KODE_DOCKER_MANIFEST)};
    QVERIFY(manifest.open(QIODevice::ReadOnly));
    // Not braces: they would pick the initializer-list constructor.
    const QJsonArray linters = QJsonDocument::fromJson(manifest.readAll())[u"contributes"_s][u"linters"_s].toArray();
    QCOMPARE(linters.size(), 1);
    // As Kode reads it, {file} given; a stand-in hadolint on the PATH.
    const QTemporaryDir temporary;
    QStringList line{QProcess::splitCommand(linters.first().toObject().value(u"command"_s).toString())};
    QCOMPARE(line.value(0), u"sh"_s);
    QCOMPARE(line.last(), u"{file}"_s);
    line.last() = temporary.path() + u"/my Dockerfile"_s;
    writeText(
        temporary.path() + u"/hadolint"_s,
        "#!/bin/sh\n"
        "eval \"f=\\${$#}\"; [ -f \"$f\" ] || exit 9\n"
        "printf 'hadolint:%s:3: DL3006 warning: Always tag the version of an image explicitly\\n' \"$f\"\n"
        "printf 'hadolint:%s:7: SC2086 info: Double quote to prevent globbing\\n' \"$f\"\n"
    );
    QFile::setPermissions(temporary.path() + u"/hadolint"_s, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    writeText(line.last(), "FROM sdk\n");
    QProcess lint;
    QProcessEnvironment environment{QProcessEnvironment::systemEnvironment()};
    environment.insert(u"PATH"_s, temporary.path() + u":/usr/bin:/bin"_s);
    lint.setProcessEnvironment(environment);
    lint.start(line.first(), line.sliced(1));
    QVERIFY(lint.waitForFinished());
    QCOMPARE(
        QString::fromUtf8(lint.readAllStandardOutput()),
        line.last() + u":3: warning: Always tag the version of an image explicitly [DL3006]\n"_s + line.last() +
            u":7: info: Double quote to prevent globbing [SC2086]\n"_s
    );

    // Without hadolint: nothing, no error.
    environment.insert(u"PATH"_s, u"/usr/bin:/bin"_s);
    lint.setProcessEnvironment(environment);
    lint.start(line.first(), line.sliced(1));
    QVERIFY(lint.waitForFinished());
    QCOMPARE(lint.exitCode(), 0);
    QVERIFY(lint.readAll().isEmpty());
}

QTEST_GUILESS_MAIN(TestDocker)
#include "tst_docker.moc"
