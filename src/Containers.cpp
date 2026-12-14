#include "Containers.h"

#include <Kode/Sdk/Workspace.h>

#include <QDir>
#include <QProcess>
#include <QTemporaryFile>

using namespace Qt::StringLiterals;

namespace kode::docker
{

Containers::Containers(QObject *parent) : QAbstractListModel{parent}
{
    connect(&m_lister, &sdk::Process::finished, this, &Containers::listed);
    connect(&m_action, &sdk::Process::finished, this, [this] {
        if (m_action.exitCode() != 0 || !m_action.error().isEmpty()) {
            const QString output{m_action.text() + m_action.errorText()};
            emit told(errorFrom(output.trimmed().isEmpty() ? m_action.error() : output));
        }
        refresh();
    });
    connect(&m_lister, &sdk::Process::runningChanged, this, &Containers::busyChanged);
    connect(&m_action, &sdk::Process::runningChanged, this, &Containers::busyChanged);
}

qint32 Containers::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<qint32>(m_rows.size());
}

QVariant Containers::data(const QModelIndex &index, qint32 role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) {
        return {};
    }
    const ContainerRow &row{m_rows.at(index.row())};
    switch (role) {
    case NameRole:
        return row.name;
    case ImageRole:
        return row.image;
    case StateRole:
        return row.state;
    case StatusRole:
        return row.status;
    case RunningRole:
        return row.state == u"running"_s;
    default:
        return {};
    }
}

QHash<qint32, QByteArray> Containers::roleNames() const
{
    return {
        {NameRole, "name"},
        {ImageRole, "image"},
        {StateRole, "state"},
        {StatusRole, "status"},
        {RunningRole, "running"},
    };
}

void Containers::setFolder(const QUrl &folder)
{
    const QUrl clean{folder.adjusted(QUrl::StripTrailingSlash)};
    if (clean == m_folder) {
        return;
    }
    m_folder = clean;
    emit folderChanged();
    refresh();
}

void Containers::setDocker(const QString &docker)
{
    const QString command{docker.trimmed().isEmpty() ? u"docker"_s : docker.trimmed()};
    if (command == m_docker) {
        return;
    }
    m_docker = command;
    emit dockerChanged();
    refresh();
}

void Containers::refresh()
{
    if (m_folder.isEmpty() || m_lister.isRunning()) {
        return;
    }
    const QStringList command{listCommand(m_docker, m_folder.path(QUrl::FullyDecoded))};
    m_lister.setFolder(m_folder);
    m_lister.setProgram(command.first());
    m_lister.setArguments(command.sliced(1));
    m_lister.start();
}

void Containers::listed()
{
    const bool failed{m_lister.exitCode() != 0 || !m_lister.error().isEmpty()};
    const QString error{
        failed ? errorFrom(m_lister.errorText().trimmed().isEmpty() ? m_lister.error() : m_lister.errorText())
               : QString{}
    };
    beginResetModel();
    m_rows = failed ? QList<ContainerRow>{} : containersFrom(m_lister.text());
    endResetModel();
    if (error != m_error) {
        m_error = error;
        emit errorChanged();
    }
    if (!m_terminalWanted) {
        return;
    }
    m_terminalWanted = false;
    if (failed) {
        emit told(error);
    } else if (m_rows.isEmpty()) {
        emit told(tr("This project has no container yet: configure or build a Docker configuration first."));
    } else {
        terminalIn(m_rows.first().name);
    }
}

void Containers::act(const QStringList &command)
{
    if (m_folder.isEmpty() || m_action.isRunning()) {
        return;
    }
    m_action.setFolder(m_folder);
    m_action.setProgram(command.first());
    m_action.setArguments(command.sliced(1));
    m_action.start();
}

void Containers::start(const QString &name)
{
    act({m_docker, u"start"_s, name});
}

void Containers::stop(const QString &name)
{
    act({m_docker, u"stop"_s, u"-t"_s, u"2"_s, name});
}

void Containers::remove(const QString &name)
{
    act({m_docker, u"rm"_s, u"-f"_s, name});
}

void Containers::removeAll()
{
    act(removeCommand(m_docker, m_folder.path(QUrl::FullyDecoded)));
}

void Containers::openTerminal(const QString &name)
{
    if (!name.isEmpty()) {
        terminalIn(name);
        return;
    }
    m_terminalWanted = true;
    refresh();
}

void Containers::terminalIn(const QString &name)
{
    const QString command{terminalCommand(m_docker, m_folder.path(QUrl::FullyDecoded), name)};
    QTemporaryFile script{QDir::tempPath() + u"/kode-docker-XXXXXX.command"_s};
    script.setAutoRemove(false);
    if (!script.open() || script.write(terminalScript(command, m_folder).toUtf8()) < 0 ||
        !script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
        emit told(script.errorString());
        return;
    }
    script.close();
    // In a tab of Konsoll's terminal where that plugin is on, else in Terminal.
    if (sdk::Workspace *const workspace{sdk::Workspace::shared()};
        workspace != nullptr && workspace->runCommand(u"konsoll.run"_s, QUrl::fromLocalFile(script.fileName()))) {
        return;
    }
    if (!QProcess::startDetached(u"/usr/bin/open"_s, {u"-a"_s, u"Terminal"_s, script.fileName()})) {
        QFile::remove(script.fileName());
        emit told(tr("Terminal did not open."));
    }
}

} // namespace kode::docker
