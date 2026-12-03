#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <chrono>
#include <functional>
#include <optional>
#include <vector>

namespace hello {

struct App {
    QString id; // "app:<desktop id>"
    QString desktopId;
    QString name;
    QString detail;
    QString icon;
    QString path;
    QString exec;
    QStringList keywords;
    bool flatpak = false;

    // Champs complémentaires issus du .desktop et clés pré-normalisées pour la recherche.
    QString genericName;
    QString workingDir;
    bool terminal = false;
    QString foldedName;
    QString foldedAlt;
    QString foldedKeywords;

    std::optional<int> score(const QString& folded) const;
};

// Index des applications (.desktop XDG), surveillé par QFileSystemWatcher avec regroupement 1 s.
class AppIndex : public QObject {
    Q_OBJECT

public:
    explicit AppIndex(QObject* parent = nullptr);

    const std::vector<App>& apps() const { return m_apps; }
    void refresh();
    bool launch(const App& app);
    QHash<QString, QList<int>> running() const;
    void invalidateRunning();
    void quit(const QList<int>& pids);

    using UninstallHandler = std::function<void(const App&)>;
    void setUninstallHandler(UninstallHandler handler) { m_uninstallHandler = std::move(handler); }
    const UninstallHandler& uninstallHandler() const { return m_uninstallHandler; }

signals:
    void appsChanged();

private:
    void scan();
    void syncWatcher(const QStringList& dirs);

    std::vector<App> m_apps;
    QFileSystemWatcher m_watcher;
    QTimer m_reloadTimer;

    mutable std::chrono::steady_clock::time_point m_runningAt{};
    mutable QHash<QString, QList<int>> m_runningCache;
    UninstallHandler m_uninstallHandler;
};

} // namespace hello
