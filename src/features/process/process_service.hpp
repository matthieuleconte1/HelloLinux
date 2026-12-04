#pragma once

#include <QObject>
#include <QString>
#include <chrono>
#include <functional>
#include <optional>
#include <vector>

#include "core/item.hpp"

namespace hello {

class LauncherModel;

struct ProcessEntry {
    int pid = 0;
    QString name;
    QString path;
};

// Liste, recherche et arrêt des processus de l'utilisateur (/proc).
class ProcessService : public QObject {
    Q_OBJECT

public:
    explicit ProcessService(LauncherModel& launcher, QObject* parent = nullptr);

    std::vector<ProcessEntry> list() const;
    std::vector<ProcessEntry> search(const QString& query) const;
    bool killProcess(int pid, bool force);
    std::vector<Item> processItems(const QString& query);

    void setListProvider(std::function<std::vector<ProcessEntry>()> provider);
    void setKillHandler(std::function<bool(int, bool)> handler);
    void invalidate();

private:
    LauncherModel& m_launcher;
    std::function<std::vector<ProcessEntry>()> m_listProvider;
    std::function<bool(int, bool)> m_killHandler;
    mutable std::optional<std::chrono::steady_clock::time_point> m_cachedAt;
    mutable std::vector<ProcessEntry> m_cache;
};

} // namespace hello
