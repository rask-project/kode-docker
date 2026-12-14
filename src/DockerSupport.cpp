#include "DockerSupport.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::docker
{

namespace
{

// A folder's path where it is (this Mac's or its host's).
QString pathOf(const QUrl &folder)
{
    return folder.path(QUrl::FullyDecoded);
}

} // namespace

QString DockerEnvironment::id() const
{
    return u"docker"_s;
}

QStringList DockerEnvironment::wrap(const sdk::EnvironmentRun &run, const QStringList &command) const
{
    const std::optional<Container> container{containerFrom(run.settings)};
    if (!container.has_value()) {
        return {};
    }
    return wrapped(m_docker, run.root, run.build, *container, run.environment, command);
}

DockerSupport::DockerSupport(QObject *parent)
    : BuildExtension{parent}
    , m_environment{std::make_unique<DockerEnvironment>()}
{
    connect(&m_lister, &sdk::Process::finished, this, [this] {
        m_images = m_lister.exitCode() == 0 ? imagesFrom(m_lister.text()) : QStringList{};
        emit imagesChanged();
    });
    connect(&m_prober, &sdk::Process::finished, this, [this] {
        const QString output{m_prober.text()};
        m_tools = toolsFrom(output);
        m_probeError.clear();
        if (m_prober.exitCode() != 0) {
            const QString errors{m_prober.errorText().trimmed()};
            m_probeError = !errors.isEmpty()             ? errors
                           : !m_prober.error().isEmpty() ? m_prober.error()
                                                         : output.trimmed();
            // An image for other machines only (amd64 on Apple silicon): its platform must be named.
            if (m_probeError.contains(u"no matching manifest"_s)) {
                m_probeError = tr("The image is not made for this machine: choose its platform (linux/amd64 runs "
                                  "through Rosetta on Apple silicon).");
            }
        }
        emit toolsChanged();
    });
    sdk::BuildExtensions::instance().addEnvironment(m_environment.get());
    connect(&m_prober, &sdk::Process::runningChanged, this, &DockerSupport::toolsChanged);
    connect(&m_remover, &sdk::Process::finished, this, [this] {
        const QString output{m_remover.text().trimmed()};
        if (m_remover.exitCode() != 0) {
            emit containersRemoved(0, output.isEmpty() ? m_remover.error() : output);
            return;
        }
        emit containersRemoved(static_cast<qint32>(output.split(u'\n', Qt::SkipEmptyParts).size()), {});
    });
}

DockerSupport::~DockerSupport()
{
    sdk::BuildExtensions::instance().removeEnvironment(m_environment.get());
}

void DockerSupport::setDocker(const QString &docker)
{
    const QString command{docker.trimmed().isEmpty() ? u"docker"_s : docker.trimmed()};
    if (command == m_environment->docker()) {
        return;
    }
    m_environment->setDocker(command);
    emit dockerChanged();
}

QVariantMap DockerSupport::tools() const
{
    QVariantList qts;
    std::ranges::for_each(m_tools.qts, [&qts](const ImageQt &qt) {
        const QString title{qt.version.isEmpty() ? qt.prefix : u"Qt %1: %2"_s.arg(qt.version, qt.prefix)};
        qts.append(QVariantMap{{u"title"_s, title}, {u"prefix"_s, qt.prefix}});
    });
    return {
        {u"searching"_s, m_prober.isRunning()},
        {u"error"_s, m_probeError},
        {u"architecture"_s, m_tools.architecture},
        {u"cmake"_s, m_tools.cmake},
        {u"ninja"_s, !m_tools.ninja.isEmpty()},
        {u"compilers"_s, m_tools.cxxCompilers},
        {u"qts"_s, qts},
        {u"toolchains"_s, m_tools.toolchains},
    };
}

void DockerSupport::findImages(const QUrl &folder)
{
    if (m_lister.isRunning()) {
        return;
    }
    const QStringList command{imagesCommand(docker())};
    m_lister.setFolder(folder);
    m_lister.setProgram(command.first());
    m_lister.setArguments(command.sliced(1));
    m_lister.start();
}

void DockerSupport::probe(const QUrl &folder, const QString &image, const QString &platform)
{
    if (image.trimmed().isEmpty()) {
        return;
    }
    const QStringList command{toolsCommand(docker(), image.trimmed(), platform.trimmed())};
    m_tools = {};
    m_probeError.clear();
    m_prober.setFolder(folder);
    m_prober.setProgram(command.first());
    m_prober.setArguments(command.sliced(1));
    m_prober.start();
    emit toolsChanged();
}

void DockerSupport::addConfiguration(sdk::BuildProject *project, const QVariantMap &choice)
{
    if (project == nullptr) {
        return;
    }
    const std::optional<Container> container{containerFrom(choice)};
    const QVariantMap build{project->buildFolder(choice.value(u"folder"_s).toString())};
    if (!container.has_value() || build.isEmpty()) {
        return;
    }
    const Choice made{
        .binaryDir = build.value(u"binaryDir"_s).toString(),
        .folder = build.value(u"shown"_s).toString(),
        .buildType = choice.value(u"buildType"_s).toString(),
        .cxxCompiler = choice.value(u"compiler"_s).toString(),
        .qtPrefix = choice.value(u"qt"_s).toString(),
        .toolchainFile = choice.value(u"toolchainFile"_s).toString().trimmed(),
        .container = *container,
        .ninja = m_tools.ninja,
    };
    project->addConfiguration(made.folder, configurePreset(made).toVariantMap());
}

void DockerSupport::removeContainers(const QUrl &folder)
{
    if (m_remover.isRunning() || folder.isEmpty()) {
        return;
    }
    const QStringList command{removeCommand(docker(), pathOf(folder))};
    m_remover.setFolder(folder);
    m_remover.setProgram(command.first());
    m_remover.setArguments(command.sliced(1));
    m_remover.start();
}

} // namespace kode::docker
