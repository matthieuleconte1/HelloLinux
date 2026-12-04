#include "style/desktop_motion.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QFileInfo>
#include <cmath>
#include <optional>
#include <utility>

namespace hello {

namespace {

constexpr auto PORTAL = "org.freedesktop.portal.Desktop";
constexpr auto PORTAL_PATH = "/org/freedesktop/portal/desktop";
constexpr auto PORTAL_SETTINGS = "org.freedesktop.portal.Settings";
constexpr auto GNOME_INTERFACE = "org.gnome.desktop.interface";
constexpr auto ENABLE_ANIMATIONS = "enable-animations";

// Le portail renvoie la valeur dans un ou deux variants selon la méthode (ReadOne ou l'ancien Read).
QVariant unwrap(QVariant value) {
    while (value.canConvert<QDBusVariant>() && value.userType() == qMetaTypeId<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    return value;
}

// [KDE] AnimationDurationFactor, lu à la main : QSettings garde un cache par fichier et ne relit pas toujours
// un fichier réécrit dans la même seconde.
std::optional<double> readKdeFactor(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return std::nullopt;
    bool inKde = false;
    std::optional<double> factor;
    while (!file.atEnd()) {
        const QByteArray line = file.readLine().trimmed();
        if (line.startsWith('[')) {
            inKde = line == "[KDE]";
            continue;
        }
        if (!inKde) continue;
        const qsizetype equals = line.indexOf('=');
        if (equals < 0 || line.left(equals).trimmed() != "AnimationDurationFactor") continue;
        bool ok = false;
        const double value = line.mid(equals + 1).trimmed().toDouble(&ok);
        factor = ok && std::isfinite(value) && value >= 0 ? std::optional(value) : std::nullopt;
    }
    return factor;
}

} // namespace

DesktopMotion::DesktopMotion(QString kdeglobals, QObject* parent)
    : QObject(parent), m_kdeglobals(std::move(kdeglobals)) {
    // kdeglobals est réécrit par renommage : le fichier surveillé disparaît, on surveille aussi son dossier.
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { reload(); });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { reload(); });
    reload();
}

double DesktopMotion::factor() const {
    if (!m_portalEnabled) return 0.0;
    return m_hasKdeFactor ? m_kdeFactor : 1.0;
}

void DesktopMotion::reload() {
    const double before = factor();
    m_hasKdeFactor = false;
    m_kdeFactor = 1.0;
    if (!m_kdeglobals.isEmpty() && QFileInfo::exists(m_kdeglobals)) {
        if (const auto value = readKdeFactor(m_kdeglobals)) {
            m_kdeFactor = *value;
            m_hasKdeFactor = true;
        }
    }
    watchFile();
    if (factor() != before) emit changed();
}

void DesktopMotion::watchFile() {
    if (m_kdeglobals.isEmpty()) return;
    const QString dir = QFileInfo(m_kdeglobals).absolutePath();
    if (QFileInfo::exists(dir) && !m_watcher.directories().contains(dir)) m_watcher.addPath(dir);
    if (QFileInfo::exists(m_kdeglobals) && !m_watcher.files().contains(m_kdeglobals))
        m_watcher.addPath(m_kdeglobals);
}

void DesktopMotion::watchPortal() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    bus.connect(QString::fromLatin1(PORTAL), QString::fromLatin1(PORTAL_PATH),
                QString::fromLatin1(PORTAL_SETTINGS), QStringLiteral("SettingChanged"), this,
                SLOT(portalSettingChanged(QString, QString, QDBusVariant)));
    QDBusMessage call =
        QDBusMessage::createMethodCall(QString::fromLatin1(PORTAL), QString::fromLatin1(PORTAL_PATH),
                                       QString::fromLatin1(PORTAL_SETTINGS), QStringLiteral("ReadOne"));
    // Ne pas auto-activer le portail sur un bus sans bureau (tests dbus-run-session, TTY).
    call.setAutoStartService(false);
    call << QString::fromLatin1(GNOME_INTERFACE) << QString::fromLatin1(ENABLE_ANIMATIONS);
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* reply) {
        const QDBusPendingReply<QDBusVariant> result = *reply;
        if (!result.isError()) {
            const QVariant value = unwrap(QVariant::fromValue(result.value()));
            if (value.typeId() == QMetaType::Bool) setPortalEnabled(value.toBool());
        }
        reply->deleteLater();
    });
}

void DesktopMotion::portalSettingChanged(const QString& group, const QString& key,
                                         const QDBusVariant& value) {
    if (group != QLatin1String(GNOME_INTERFACE) || key != QLatin1String(ENABLE_ANIMATIONS)) return;
    const QVariant inner = unwrap(value.variant());
    if (inner.typeId() == QMetaType::Bool) setPortalEnabled(inner.toBool());
}

void DesktopMotion::setPortalEnabled(bool enabled) {
    const double before = factor();
    m_portalEnabled = enabled;
    if (factor() != before) emit changed();
}

} // namespace hello
