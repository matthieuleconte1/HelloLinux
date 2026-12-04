#include "features/panel/plasma_panel.hpp"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <algorithm>
#include <ranges>

#include "core/launcher_model.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace {

const QString MODE_SCRIPT = QStringLiteral("print(panels().length ? panels()[0].hiding : '')");
constexpr int DBUS_TIMEOUT_MS = 3000;

bool isKnownPanelMode(const QString& value) {
    return std::ranges::any_of(PLASMA_PANEL_MODES, [&value](const PlasmaPanelModeSpec& spec) {
        return value == QLatin1StringView(spec.value);
    });
}

} // namespace

PlasmaPanelService::PlasmaPanelService(LauncherModel& launcher, QObject* parent)
    : QObject(parent), m_launcher(launcher) {}

bool PlasmaPanelService::available() const {
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QLatin1String("KDE"));
}

std::optional<QString> PlasmaPanelService::cachedTitle() const {
    if (m_cachedMode) {
        for (const PlasmaPanelModeSpec& spec : PLASMA_PANEL_MODES) {
            if (*m_cachedMode == QLatin1StringView(spec.value)) return QString::fromUtf8(spec.title);
        }
    }
    return std::nullopt;
}

QString PlasmaPanelService::commandSubtitle() const {
    if (const auto title = cachedTitle()) return QStringLiteral("Visibilité : %1").arg(*title);
    return QStringLiteral("Visibilité du panneau Plasma");
}

void PlasmaPanelService::setScriptRunner(std::function<std::optional<QString>(const QString&)> runner) {
    m_scriptRunner = std::move(runner);
}

std::optional<QString> PlasmaPanelService::evaluateScript(const QString& script) const {
    if (m_scriptRunner) return m_scriptRunner(script);
    QDBusInterface iface(QStringLiteral("org.kde.plasmashell"), QStringLiteral("/PlasmaShell"),
                         QStringLiteral("org.kde.PlasmaShell"), QDBusConnection::sessionBus());
    if (!iface.isValid()) return std::nullopt;
    iface.setTimeout(DBUS_TIMEOUT_MS);
    const QDBusMessage reply = iface.call(QStringLiteral("evaluateScript"), script);
    if (reply.type() == QDBusMessage::ErrorMessage) return std::nullopt;
    if (reply.arguments().isEmpty()) return QString();
    return reply.arguments().first().toString();
}

std::optional<QString> PlasmaPanelService::queryMode() {
    return storeReply(evaluateScript(MODE_SCRIPT));
}

void PlasmaPanelService::queryModeAsync() {
    const auto deliver = [this](const std::optional<QString>& reply) {
        if (!m_cachedMode) storeReply(reply);
    };
    if (m_scriptRunner) {
        QMetaObject::invokeMethod(
            this, [this, deliver] { deliver(m_scriptRunner(MODE_SCRIPT)); }, Qt::QueuedConnection);
        return;
    }
    // Appel brut : QDBusInterface introspecterait plasmashell de façon bloquante.
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.plasmashell"), QStringLiteral("/PlasmaShell"),
        QStringLiteral("org.kde.PlasmaShell"), QStringLiteral("evaluateScript"));
    call << MODE_SCRIPT;
    auto* watcher =
        new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, DBUS_TIMEOUT_MS), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, deliver] {
        watcher->deleteLater();
        const QDBusPendingReply<QString> reply = *watcher;
        if (!reply.isError()) deliver(reply.value());
    });
}

std::optional<QString> PlasmaPanelService::storeReply(const std::optional<QString>& reply) {
    if (!reply) return std::nullopt;
    const QString trimmed = reply->trimmed();
    if (trimmed.isEmpty()) return std::nullopt;
    setCachedMode(trimmed);
    return m_cachedMode;
}

void PlasmaPanelService::setCachedMode(const QString& value) {
    if (m_cachedMode == value) return;
    m_cachedMode = value;
    emit modeChanged();
}

bool PlasmaPanelService::applyMode(const QString& value, const QString& title) {
    if (!isKnownPanelMode(value)) return false;
    const QString script = QStringLiteral("panels().forEach(function (p) { p.hiding = '%1'; })").arg(value);
    const bool ok = evaluateScript(script).has_value();
    if (ok) {
        setCachedMode(value);
        m_launcher.showFlash(QStringLiteral("Panneau : %1").arg(title));
    } else {
        m_launcher.showFlash(QStringLiteral("Plasma n'a pas répondu"));
    }
    m_launcher.refresh();
    return ok;
}

PanelMode::PanelMode(PlasmaPanelService& service, QObject* parent) : Mode(parent), m_service(service) {}

std::vector<Item> PanelMode::items(const QString& query) {
    const QString q = fuzzy::fold(query.trimmed());
    const std::optional<QString> current = m_service.cachedMode();
    std::vector<Item> out;
    out.reserve(PLASMA_PANEL_MODES.size());

    for (const PlasmaPanelModeSpec& spec : PLASMA_PANEL_MODES) {
        const QString value = QString::fromLatin1(spec.value);
        const QString title = QString::fromUtf8(spec.title);
        const QString detail = QString::fromUtf8(spec.detail);
        if (!q.isEmpty() && !fuzzy::fold(title + u' ' + detail).contains(q)) continue;

        Item item;
        item.id = QStringLiteral("panel.") + value;
        item.title = title;
        item.subtitle = detail;
        item.icon = Icon::symbol(QString::fromLatin1(spec.icon), QStringLiteral("#613583"));
        item.kind = ItemKind::Setting;
        if (current && *current == value) item.accessory = QStringLiteral("✓ Actuel");
        item.primary =
            Action{QStringLiteral("Appliquer"), [this, value, title] { m_service.applyMode(value, title); }};
        out.emplace_back(std::move(item));
    }
    return out;
}

void registerPlasmaPanelCommands(Registries& registries, LauncherModel& launcher,
                                 PlasmaPanelService& service) {
    registries.addCommand(Command{
        .id = QStringLiteral("cmd.panel"),
        .title = QStringLiteral("Panneau Plasma"),
        .subtitle = service.commandSubtitle(),
        .keywords = QStringLiteral("panneau barre des taches menu bar masquer afficher autohide cacher"),
        .icon = Icon::symbol(QStringLiteral("hello-panel-symbolic"), QStringLiteral("#613583")),
        .action =
            [&launcher, &service] {
                service.queryMode();
                launcher.enter(QStringLiteral("panel"));
            },
        .suggested = true,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });
    for (const PlasmaPanelModeSpec& spec : PLASMA_PANEL_MODES) {
        const QString value = QString::fromLatin1(spec.value);
        const QString title = QString::fromUtf8(spec.title);
        registries.addCommand(Command{
            .id = QStringLiteral("cmd.panel.") + value,
            .title = QStringLiteral("Panneau : %1").arg(title),
            .subtitle = QString::fromUtf8(spec.detail),
            .keywords = QStringLiteral("panneau barre taches masquer autohide"),
            .icon = Icon::symbol(QString::fromLatin1(spec.icon), QStringLiteral("#613583")),
            .action = [&service, value, title] { service.applyMode(value, title); },
            .suggested = false,
            .actionTitle = QStringLiteral("Appliquer"),
            .secondary = std::nullopt,
        });
    }

    QObject::connect(
        &service, &PlasmaPanelService::modeChanged, &service, [&registries, &launcher, &service] {
            registries.setCommandSubtitle(QStringLiteral("cmd.panel"), service.commandSubtitle());
            launcher.refresh();
        });
    service.queryModeAsync();
}

} // namespace hello
