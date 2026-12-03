#pragma once

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <map>
#include <vector>

namespace hello {

class Settings;

// Mémoire d'utilisation « frécence » + apprentissage des préfixes (usage.json, format Hello 2.1).
class Usage : public QObject {
    Q_OBJECT

public:
    Usage(QString path, Settings& settings, std::function<double()> now = {}, QObject* parent = nullptr);
    ~Usage() override;

    void record(const QString& id, const QString& query = {});
    double frecency(const QString& id) const;
    int boost(const QString& id, const QString& folded) const;
    QStringList top(int n) const;
    int launches(const QString& id, int days) const;
    QList<int> daily(const QString& id, int days) const;
    QStringList shortcuts(const QString& id, int limit = 3) const;
    int count(const QString& id) const;
    double last(const QString& id) const;
    QStringList ids() const;
    void forget(const QString& id);
    void reset();
    void flush();

private:
    struct Entry {
        int count = 0;
        double first = 0.0;
        double last = 0.0;
        std::vector<double> recent;
        std::map<QString, int> queries;
        QJsonObject extra;
    };

    double currentTime() const;
    double frecencyAt(const Entry& entry, double now) const;
    void scheduleSave();
    void load();

    QString m_path;
    Settings& m_settings;
    std::function<double()> m_now;
    std::map<QString, Entry> m_entries;
    QJsonObject m_extraRoot;
    QTimer m_saveTimer;
};

} // namespace hello
