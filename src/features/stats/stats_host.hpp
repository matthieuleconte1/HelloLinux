#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <optional>
#include <vector>

#include "core/registries.hpp"

namespace hello {

class AppIndex;
class FilesService;
class LauncherModel;
class Settings;
class Usage;

// Format relatif en français (« à l'instant », « il y a 5 min », « hier »…), identique à model.py:relative.
QString formatRelativeTime(double timestamp, double now = 0.0);

// View host des statistiques d'utilisation (exposé à StatsView.qml).
class StatsHost : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QVariantList daily READ daily NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(int week READ week NOTIFY changed)
    Q_PROPERTY(int month READ month NOTIFY changed)
    Q_PROPERTY(QString shortcutsText READ shortcutsText NOTIFY changed)

public:
    StatsHost(LauncherModel& launcher, Usage& usage, QObject* parent = nullptr);

    bool hasSelection() const { return !m_selectedId.isEmpty(); }
    QString title() const { return m_title; }
    QVariantList daily() const { return m_daily; }
    int total() const { return m_total; }
    int week() const { return m_week; }
    int month() const { return m_month; }
    QString shortcutsText() const { return m_shortcutsText; }

    void syncFromSelection();

signals:
    void changed();

private:
    LauncherModel& m_launcher;
    Usage& m_usage;
    QString m_selectedId;
    QString m_title;
    QVariantList m_daily;
    int m_total = 0;
    int m_week = 0;
    int m_month = 0;
    QString m_shortcutsText;
};

class StatsMode : public Mode {
    Q_OBJECT

public:
    StatsMode(LauncherModel& launcher, Registries& registries, AppIndex& apps, Usage& usage,
              Settings& settings, FilesService& files, QObject* parent = nullptr);

    QString id() const override { return QStringLiteral("stats"); }
    QString title() const override { return QStringLiteral("Statistiques"); }
    QString icon() const override { return QStringLiteral("hello-stats-symbolic"); }
    QString placeholder() const override { return QStringLiteral("Rechercher une app…"); }
    QString emptyText() const override { return QStringLiteral("Aucune statistique d'utilisation"); }
    std::vector<Item> items(const QString& query) override;
    QUrl view() const override;

private:
    struct ResolvedInfo {
        QString name;
        Icon icon;
        ItemKind kind;
    };

    std::optional<ResolvedInfo> statsName(const QString& itemId) const;

    LauncherModel& m_launcher;
    Registries& m_registries;
    AppIndex& m_apps;
    Usage& m_usage;
    Settings& m_settings;
    FilesService& m_files;
};

} // namespace hello
