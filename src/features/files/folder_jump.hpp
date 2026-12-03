#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <utility>
#include <vector>

class QProcess;

namespace hello {

class Settings;
class Usage;

// Dossiers fréquents (Usage path:* + zoxide si useZoxide est activé).
class FolderJump : public QObject {
    Q_OBJECT

public:
    FolderJump(Usage& usage, Settings& settings, QObject* parent = nullptr);
    ~FolderJump() override;

    QStringList candidates(const QString& query, int limit);

    static std::vector<std::pair<QString, double>> parseZoxideOutput(QStringView output);
    void setZoxideEntries(std::vector<std::pair<QString, double>> entries);

signals:
    void loaded();

private:
    const std::vector<std::pair<QString, double>>& zoxideEntries();

    Usage& m_usage;
    Settings& m_settings;
    bool m_zoxideLoaded = false;
    bool m_loading = false;
    std::vector<std::pair<QString, double>> m_zoxide;
    QPointer<QProcess> m_proc;
};

} // namespace hello
