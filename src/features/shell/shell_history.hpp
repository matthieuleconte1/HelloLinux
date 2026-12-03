#pragma once

#include <QString>
#include <QStringList>
#include <utility>
#include <vector>

namespace hello {

class Settings;

// Historique des commandes shell : shell_history.json + ~/.zsh_history / ~/.bash_history.
class ShellHistory {
public:
    ShellHistory(QString path, Settings& settings, QString homeDir = {});

    void record(const QString& command);
    void clear();
    QStringList search(const QString& query, int limit) const;
    const QStringList& own() const { return m_own; }

private:
    const std::vector<std::pair<QString, QString>>& shellHistory() const;

    QString m_path;
    Settings& m_settings;
    QString m_homeDir;
    QStringList m_own;
    mutable bool m_shellLoaded = false;
    mutable std::vector<std::pair<QString, QString>> m_shell;
};

} // namespace hello
