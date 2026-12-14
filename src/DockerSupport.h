#pragma once

#include "DockerCommands.h"

#include <Kode/Sdk/Builds.h>
#include <Kode/Sdk/Process.h>

#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>

namespace kode::docker
{

// The build environment "docker": a configuration's commands run in its
// project's container (docs/DOCKER.md in Kode), with `docker` as its command.
class DockerEnvironment : public kode::sdk::BuildEnvironment
{
    Q_OBJECT
public:
    using BuildEnvironment::BuildEnvironment;

    [[nodiscard]] QString id() const override;
    [[nodiscard]] QStringList wrap(const sdk::EnvironmentRun &run, const QStringList &command) const override;
    [[nodiscard]] QString docker() const { return m_docker; }
    void setDocker(const QString &docker) { m_docker = docker; }

private:
    QString m_docker{QStringLiteral("docker")};
};

// The Docker support, a build extension (the CMake plugin's projects): the
// environment, New Docker Configuration's images and what each builds with,
// the projects' containers removed. Made by Service.qml and given to
// BuildExtensions; it gives its environment there itself.
class DockerSupport : public kode::sdk::BuildExtension
{
    Q_OBJECT
    QML_ELEMENT
    // Its command: "docker" (the setting "command"; "podman" works too).
    Q_PROPERTY(QString docker READ docker WRITE setDocker NOTIFY dockerChanged)
    // The images where the project is, each "repository:tag".
    Q_PROPERTY(QStringList images READ images NOTIFY imagesChanged)
    // {searching, error, architecture, cmake, ninja, compilers [path], qts [{title, prefix}],
    // toolchains [path]} of the image probed.
    Q_PROPERTY(QVariantMap tools READ tools NOTIFY toolsChanged)
public:
    explicit DockerSupport(QObject *parent = nullptr);
    ~DockerSupport() override;
    Q_DISABLE_COPY_MOVE(DockerSupport)

    [[nodiscard]] QString docker() const { return m_environment->docker(); }
    void setDocker(const QString &docker);
    [[nodiscard]] QStringList images() const { return m_images; }
    [[nodiscard]] QVariantMap tools() const;

    // Listed again where `folder` is (a host's: there).
    Q_INVOKABLE void findImages(const QUrl &folder);
    // What `image` builds with, run on `platform` where `folder` is.
    Q_INVOKABLE void probe(const QUrl &folder, const QString &image, const QString &platform);
    // A configuration of `project` building in a container, as a preset, then chosen: `choice`'s
    // image, platform, folder (as typed), buildType, compiler and qt (paths in the image; empty:
    // CMake's own, none), toolchainFile.
    Q_INVOKABLE void addConfiguration(kode::sdk::BuildProject *project, const QVariantMap &choice);
    // Every container made for the project at `folder` removed.
    Q_INVOKABLE void removeContainers(const QUrl &folder);

signals:
    void dockerChanged();
    void imagesChanged();
    void toolsChanged();
    // removeContainers()' end: how many, or why none (`error`).
    void containersRemoved(qint32 count, const QString &error);

private:
    std::unique_ptr<DockerEnvironment> m_environment;
    sdk::Process m_lister;
    sdk::Process m_prober;
    sdk::Process m_remover;
    ImageTools m_tools;
    QStringList m_images;
    QString m_probeError;
};

} // namespace kode::docker
