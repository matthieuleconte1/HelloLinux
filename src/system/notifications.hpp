#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <functional>
#include <map>

class QDBusMessage;

namespace hello {

// Notifications du bureau (org.freedesktop.Notifications), au nom de Hello et avec son icône.
class Notifications : public QObject {
    Q_OBJECT

public:
    explicit Notifications(QDBusConnection bus, QObject* parent = nullptr);

    // `onClick` : appelé si on clique la notification (action « default »).
    void notify(const QString& title, const QString& body = {}, std::function<void()> onClick = {});

private slots:
    void onActionInvoked(uint id, const QString& action);
    void onClosed(uint id, uint reason);

private:
    QDBusConnection m_bus;
    std::map<uint, std::function<void()>> m_clicks;
};

} // namespace hello
