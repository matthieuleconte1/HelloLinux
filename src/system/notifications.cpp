#include "system/notifications.hpp"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QStringList>
#include <QVariantMap>

namespace hello {

namespace {

const QString SERVICE = QStringLiteral("org.freedesktop.Notifications");
const QString PATH = QStringLiteral("/org/freedesktop/Notifications");
const QString INTERFACE = QStringLiteral("org.freedesktop.Notifications");
const QString DEFAULT_ACTION = QStringLiteral("default");
constexpr int DEFAULT_TIMEOUT = -1;

} // namespace

Notifications::Notifications(QDBusConnection bus, QObject* parent) : QObject(parent), m_bus(std::move(bus)) {
    m_bus.connect(SERVICE, PATH, INTERFACE, QStringLiteral("ActionInvoked"), this,
                  SLOT(onActionInvoked(uint, QString)));
    m_bus.connect(SERVICE, PATH, INTERFACE, QStringLiteral("NotificationClosed"), this,
                  SLOT(onClosed(uint, uint)));
}

void Notifications::notify(const QString& title, const QString& body, std::function<void()> onClick) {
    if (!m_bus.isConnected()) return;
    QDBusMessage call = QDBusMessage::createMethodCall(SERVICE, PATH, INTERFACE, QStringLiteral("Notify"));
    const QStringList actions = onClick ? QStringList{DEFAULT_ACTION, QString()} : QStringList{};
    const QVariantMap hints{{QStringLiteral("desktop-entry"), QStringLiteral(APP_ID)}};
    call << QStringLiteral("Hello") << 0U << QStringLiteral(APP_ID) << title << body << actions << hints
         << DEFAULT_TIMEOUT;
    auto* watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, click = std::move(onClick)] {
        watcher->deleteLater();
        const QDBusPendingReply<uint> reply = *watcher;
        if (reply.isValid() && click) m_clicks[reply.value()] = click;
    });
}

void Notifications::onActionInvoked(uint id, const QString& action) {
    const auto it = m_clicks.find(id);
    if (it == m_clicks.end() || action != DEFAULT_ACTION) return;
    const std::function<void()> click = it->second;
    m_clicks.erase(it);
    click();
}

void Notifications::onClosed(uint id, uint) {
    m_clicks.erase(id);
}

} // namespace hello
