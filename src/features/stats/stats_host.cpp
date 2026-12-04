#include "features/stats/stats_host.hpp"

#include <QDateTime>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>

#include "core/launcher_model.hpp"
#include "core/settings.hpp"
#include "features/custom/custom_commands_source.hpp"
#include "features/files/files_service.hpp"
#include "features/files/paths_utils.hpp"
#include "search/app_index.hpp"
#include "search/apps_source.hpp"
#include "search/fuzzy.hpp"
#include "search/usage.hpp"

namespace hello {

namespace {

double currentWallClock() {
    const auto sinceEpoch = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration<double>(sinceEpoch).count();
}

} // namespace

QString formatRelativeTime(double timestamp, double now) {
    const double ref = now > 0.0 ? now : currentWallClock();
    const double seconds = std::max(0.0, ref - timestamp);
    if (seconds < 60.0) return QStringLiteral("à l'instant");
    if (seconds < 3600.0) return QStringLiteral("il y a %1 min").arg(static_cast<int>(seconds / 60.0));
    if (seconds < 86400.0) return QStringLiteral("il y a %1 h").arg(static_cast<int>(seconds / 3600.0));
    const int days = static_cast<int>(seconds / 86400.0);
    if (days < 7) return days == 1 ? QStringLiteral("hier") : QStringLiteral("il y a %1 j").arg(days);
    if (days < 31) return QStringLiteral("il y a %1 sem.").arg(days / 7);
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(std::floor(timestamp)))
        .date()
        .toString(QStringLiteral("dd/MM/yyyy"));
}

StatsHost::StatsHost(LauncherModel& launcher, Usage& usage, QObject* parent)
    : QObject(parent), m_launcher(launcher), m_usage(usage) {
    connect(&m_launcher, &LauncherModel::selectedChanged, this, &StatsHost::syncFromSelection);
    connect(&m_launcher, &LauncherModel::modeChanged, this, &StatsHost::syncFromSelection);
    connect(m_launcher.items(), &QAbstractItemModel::modelReset, this, &StatsHost::syncFromSelection);
}

void StatsHost::syncFromSelection() {
    if (m_launcher.mode() != QLatin1String("stats")) {
        if (!m_selectedId.isEmpty()) {
            m_selectedId.clear();
            m_title.clear();
            m_daily.clear();
            m_total = 0;
            m_week = 0;
            m_month = 0;
            m_shortcutsText.clear();
            emit changed();
        }
        return;
    }

    const Item* item = m_launcher.selectedItem();
    if (!item || !item->preview.isValid()) {
        m_selectedId.clear();
        m_title.clear();
        m_daily.clear();
        m_total = 0;
        m_week = 0;
        m_month = 0;
        m_shortcutsText.clear();
        emit changed();
        return;
    }

    const QString itemId = item->preview.toString();
    m_selectedId = itemId;
    const qsizetype dotSpace = item->title.indexOf(QLatin1String(". "));
    m_title = dotSpace >= 0 ? item->title.mid(dotSpace + 2) : item->title;

    m_daily.clear();
    for (const int count : m_usage.daily(itemId, 14))
        m_daily.append(count);

    m_total = m_usage.count(itemId);
    m_week = m_usage.launches(itemId, 7);
    m_month = m_usage.launches(itemId, 30);

    const QStringList sc = m_usage.shortcuts(itemId, 5);
    if (sc.isEmpty()) {
        m_shortcutsText = QStringLiteral("—");
    } else {
        QStringList formatted;
        formatted.reserve(sc.size());
        for (const QString& s : sc)
            formatted.append(QStringLiteral("« %1 »").arg(s));
        m_shortcutsText = formatted.join(u' ');
    }
    emit changed();
}

StatsMode::StatsMode(LauncherModel& launcher, Registries& registries, AppIndex& apps, Usage& usage,
                     Settings& settings, FilesService& files, QObject* parent)
    : Mode(parent), m_launcher(launcher), m_registries(registries), m_apps(apps), m_usage(usage),
      m_settings(settings), m_files(files) {}

QUrl StatsMode::view() const {
    return QUrl(QStringLiteral("qrc:/qt/qml/Hello/features/StatsView.qml"));
}

std::optional<StatsMode::ResolvedInfo> StatsMode::statsName(const QString& itemId) const {
    if (itemId.startsWith(QLatin1String("path:"))) {
        const QString path = itemId.mid(5);
        if (!files::isFolder(path)) return std::nullopt;
        return ResolvedInfo{files::abbreviatePath(path, m_files.homeDir()), Icon{Icon::File, path, {}},
                            ItemKind::Folder};
    }
    if (itemId.startsWith(QLatin1String("custom:"))) {
        for (const CustomCommandSpec& spec : CustomCommandsSource::loadSpecs(m_settings)) {
            if (QStringLiteral("custom:") + spec.id == itemId) {
                return ResolvedInfo{
                    spec.name,
                    Icon::symbol(QStringLiteral("hello-terminal-symbolic"), QStringLiteral("#2190A4")),
                    ItemKind::Custom};
            }
        }
    }
    if (itemId == QLatin1String("cmd.focus")) {
        const bool focus = m_settings.value(QStringLiteral("focusMode")).toBool();
        return ResolvedInfo{focus ? QStringLiteral("Désactiver le mode focus")
                                  : QStringLiteral("Activer le mode focus"),
                            Icon::symbol(QStringLiteral("hello-focus-symbolic"), QStringLiteral("#2190A4")),
                            ItemKind::Setting};
    }
    for (const App& app : m_apps.apps()) {
        if (app.id == itemId) return ResolvedInfo{app.name, Icon::theme(app.icon), ItemKind::App};
    }
    for (const Command& cmd : m_registries.commands()) {
        if (cmd.id == itemId) return ResolvedInfo{cmd.title, cmd.icon, ItemKind::Command};
    }
    return std::nullopt;
}

std::vector<Item> StatsMode::items(const QString& query) {
    const QString q = fuzzy::fold(query.trimmed());
    std::map<QString, const App*> byApp;
    for (const App& app : m_apps.apps())
        byApp.emplace(app.id, &app);

    std::vector<Item> out;
    int rank = 0;

    for (const QString& itemId : m_usage.top(200)) {
        const std::optional<ResolvedInfo> info = statsName(itemId);
        const int count = m_usage.count(itemId);
        if (!info || count <= 0) continue;
        ++rank;
        if (!q.isEmpty() && !fuzzy::fold(info->name).contains(q)) continue;

        const int week = m_usage.launches(itemId, 7);
        const double last = m_usage.last(itemId);

        QStringList formattedShortcuts;
        for (const QString& s : m_usage.shortcuts(itemId))
            formattedShortcuts.append(QStringLiteral("« %1 »").arg(s));

        Item item;
        item.id = QStringLiteral("stats:") + itemId;
        item.title = QStringLiteral("%1. %2").arg(rank).arg(info->name);
        item.subtitle = QStringLiteral("%1 ouverture%2 · %3 cette semaine · %4")
                            .arg(count)
                            .arg(count > 1 ? QStringLiteral("s") : QString())
                            .arg(week)
                            .arg(formatRelativeTime(last));
        item.icon = info->icon;
        item.kind = info->kind;
        if (!formattedShortcuts.isEmpty()) item.accessory = formattedShortcuts.join(u' ');
        item.preview = itemId;

        const bool isApp = byApp.contains(itemId);
        const App appCopy = isApp ? *byApp.at(itemId) : App{};
        item.primary = Action{
            QStringLiteral("Ouvrir"), [this, itemId, isApp, appCopy] {
                if (isApp) {
                    m_usage.record(appCopy.id);
                    const bool tint = m_settings.value(QStringLiteral("animations")).toBool() &&
                                      m_settings.value(QStringLiteral("launchEffects")).toBool();
                    emit m_launcher.requestHide(tint);
                    if (!m_apps.launch(appCopy)) {
                        emit m_launcher.requestShow();
                        m_launcher.showFlash(QStringLiteral("Impossible d'ouvrir %1").arg(appCopy.name));
                    }
                    return;
                }
                if (itemId.startsWith(QLatin1String("path:"))) {
                    m_files.pathItem(itemId.mid(5), std::nullopt).primary.run();
                    return;
                }
                for (const Command& cmd : m_registries.commands()) {
                    if (cmd.id == itemId && cmd.action) {
                        cmd.action();
                        return;
                    }
                }
            }};

        item.remove = Action{QStringLiteral("Oublier"), [this, itemId] {
                                 m_usage.forget(itemId);
                                 m_launcher.refresh();
                             }};
        out.emplace_back(std::move(item));
    }
    return out;
}

} // namespace hello
