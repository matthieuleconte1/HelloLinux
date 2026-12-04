#include "features/panel/plasma_panel.hpp"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <algorithm>
#include <ranges>

#include "core/launcher_model.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace {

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

QString PlasmaPanelService::cachedTitle() const {
    if (m_cachedMode) {
        for (const PlasmaPanelModeSpec& spec : PLASMA_PANEL_MODES) {
            if (*m_cachedMode == QLatin1StringView(spec.value)) return QString::fromUtf8(spec.title);
        }
    }
    return QStringLiteral("?");
}

void PlasmaPanelService::setScriptRunner(std::function<std::optional<QString>(const QString&)> runner) {
    m_scriptRunner = std::move(runner);
}

std::optional<QString> PlasmaPanelService::evaluateScript(const QString& script) const {
    if (m_scriptRunner) return m_scriptRunner(script);
    QDBusInterface iface(QStringLiteral("org.kde.plasmashell"), QStringLiteral("/PlasmaShell"),
                         QStringLiteral("org.kde.PlasmaShell"), QDBusConnection::sessionBus());
    if (!iface.isValid()) return std::nullopt;
    iface.setTimeout(3000);
    const QDBusMessage reply = iface.call(QStringLiteral("evaluateScript"), script);
    if (reply.type() == QDBusMessage::ErrorMessage) return std::nullopt;
    if (reply.arguments().isEmpty()) return QString();
    return reply.arguments().first().toString();
}

std::optional<QString> PlasmaPanelService::queryMode() {
    const auto out = evaluateScript(QStringLiteral("print(panels().length ? panels()[0].hiding : '')"));
    if (!out) return std::nullopt;
    const QString trimmed = out->trimmed();
    if (trimmed.isEmpty()) return std::nullopt;
    m_cachedMode = trimmed;
    return m_cachedMode;
}

bool PlasmaPanelService::applyMode(const QString& value, const QString& title) {
    if (!isKnownPanelMode(value)) return false;
    const QString script = QStringLiteral("panels().forEach(function (p) { p.hiding = '%1'; })").arg(value);
    const bool ok = evaluateScript(script).has_value();
    if (ok) {
        m_cachedMode = value;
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

} // namespace hello
