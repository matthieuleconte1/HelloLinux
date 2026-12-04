#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringView>
#include <chrono>
#include <optional>
#include <vector>

#include "core/item.hpp"

class QProcess;

namespace hello {

class DesktopActions;
class LauncherModel;
class ProcessService;

struct PortEntry {
    int port = 0;
    int pid = 0;
    QString command;
    QString address;
};

// Analyse de la sortie de `ss -ltnp` ou `ss -ltnpH`.
std::vector<PortEntry> parseSsOutput(QStringView output);

// Ports TCP en écoute (ss -ltnpH en arrière-plan, cache 4 s).
class PortsService : public QObject {
    Q_OBJECT

public:
    PortsService(LauncherModel& launcher, DesktopActions& desktop, ProcessService& processes,
                 QObject* parent = nullptr);
    ~PortsService() override;

    std::optional<std::vector<PortEntry>> listening();
    void invalidate();
    std::vector<Item> portItems(const QString& filter);

    void setEntriesForTest(std::vector<PortEntry> entries);

signals:
    void loaded();

private:
    void startLoad();

    LauncherModel& m_launcher;
    DesktopActions& m_desktop;
    ProcessService& m_processes;

    bool m_loading = false;
    std::optional<std::chrono::steady_clock::time_point> m_cachedAt;
    std::optional<std::vector<PortEntry>> m_cache;
    QPointer<QProcess> m_proc;
};

} // namespace hello
