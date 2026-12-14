#pragma once

#include "DockerCommands.h"

#include <Kode/Sdk/Process.h>

#include <QAbstractListModel>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::docker
{

// The containers made for the project at `folder` (here or on its host), the
// running ones first: started, stopped, removed, and a terminal in one
// (Konsoll's tab, else Terminal). The Containers page's model, and the
// service's for Open Terminal in Container.
class Containers : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl folder READ folder WRITE setFolder NOTIFY folderChanged)
    // Docker's command (the setting "command").
    Q_PROPERTY(QString docker READ docker WRITE setDocker NOTIFY dockerChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // Why the list could not be read; empty: it was.
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
public:
    enum Role : quint16 {
        NameRole = Qt::UserRole + 1,
        ImageRole,
        StateRole,
        StatusRole,
        RunningRole,
    };
    Q_ENUM(Role)

    explicit Containers(QObject *parent = nullptr);

    [[nodiscard]] qint32 rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, qint32 role) const override;
    [[nodiscard]] QHash<qint32, QByteArray> roleNames() const override;

    [[nodiscard]] QUrl folder() const { return m_folder; }
    void setFolder(const QUrl &folder);
    [[nodiscard]] QString docker() const { return m_docker; }
    void setDocker(const QString &docker);
    [[nodiscard]] bool busy() const { return m_lister.isRunning() || m_action.isRunning(); }
    [[nodiscard]] QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void start(const QString &name);
    Q_INVOKABLE void stop(const QString &name);
    Q_INVOKABLE void remove(const QString &name);
    Q_INVOKABLE void removeAll();
    // A terminal in `name`; empty: the running one, else the newest, listed first.
    Q_INVOKABLE void openTerminal(const QString &name);

signals:
    void folderChanged();
    void dockerChanged();
    void busyChanged();
    void errorChanged();
    // Something to tell (a notification): an action that failed, no container for a terminal.
    void told(const QString &message);

private:
    void act(const QStringList &command);
    void listed();
    void terminalIn(const QString &name);

    sdk::Process m_lister;
    sdk::Process m_action;
    QList<ContainerRow> m_rows;
    QUrl m_folder;
    QString m_docker{QStringLiteral("docker")};
    QString m_error;
    // openTerminal() without a name, waiting for the list.
    bool m_terminalWanted{false};
};

} // namespace kode::docker
