#include "agent/agent_desktop.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QUrl>

#include "core/desktop_actions.hpp"
#include "core/launcher_model.hpp"
#include "system/notifications.hpp"

namespace hello::agent {

namespace {

constexpr auto PORTAL = "org.freedesktop.portal.Desktop";
constexpr auto PORTAL_PATH = "/org/freedesktop/portal/desktop";

QString pathFromUri(const QString& uri) {
    const QUrl url(uri);
    return url.isLocalFile() ? url.toLocalFile() : QString();
}

} // namespace

// MARK: - Bureau et notifications

void AgentDesktop::pickFiles(const QString& title, std::function<void(std::vector<Attachment>)> done) {
    agent::pickFiles(title, std::move(done));
}

void AgentDesktop::captureScreen(std::function<void(std::vector<Attachment>)> done) {
    agent::captureScreen(std::move(done));
}

CoreDesktop::CoreDesktop(DesktopActions& desktop, LauncherModel& launcher)
    : m_desktop(desktop), m_launcher(launcher) {}

void CoreDesktop::runInTerminal(const QString& command, const QString& directory) {
    m_desktop.runInTerminal(command.isEmpty() ? std::nullopt : std::optional<QString>(command), directory);
}

QString CoreDesktop::terminalName() const {
    return m_desktop.terminalName();
}

void CoreDesktop::openPath(const QString& path) {
    m_desktop.openPath(path);
}

void CoreDesktop::copy(const QString& text) {
    emit m_launcher.copyRequested(text);
}

SystemNotifier::SystemNotifier(Notifications& notifications) : m_notifications(notifications) {}

void SystemNotifier::notify(const QString& title, const QString& body, std::function<void()> activated) {
    m_notifications.notify(title, body, std::move(activated));
}

// MARK: - Portails

PortalRequest::PortalRequest(Done done) : QObject(QCoreApplication::instance()), m_done(std::move(done)) {}

void PortalRequest::call(const QString& interface, const QString& method, const QVariantList& arguments,
                         QVariantMap options, Done done) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString token = QStringLiteral("hello%1").arg(QRandomGenerator::global()->generate());
    QString sender = bus.baseService().mid(1);
    sender.replace(u'.', u'_');
    const QString path = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    auto* request = new PortalRequest(std::move(done));
    // Abonné avant l'appel : la réponse ne peut pas arriver avant.
    bus.connect(QString::fromLatin1(PORTAL), path, QStringLiteral("org.freedesktop.portal.Request"),
                QStringLiteral("Response"), request, SLOT(response(uint, QVariantMap)));
    options.insert(QStringLiteral("handle_token"), token);
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(PORTAL), QString::fromLatin1(PORTAL_PATH), interface, method);
    message.setArguments(arguments + QVariantList{options});
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), request);
    connect(watcher, &QDBusPendingCallWatcher::finished, request, [request](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (call->isError()) request->response(2, {});
    });
}

void PortalRequest::response(uint code, const QVariantMap& results) {
    if (!m_done) return;
    const Done done = std::move(m_done);
    m_done = nullptr;
    done(code, results);
    deleteLater();
}

void captureScreen(std::function<void(std::vector<Attachment>)> done) {
    PortalRequest::call(QStringLiteral("org.freedesktop.portal.Screenshot"), QStringLiteral("Screenshot"),
                        {QString()}, {{QStringLiteral("interactive"), true}, {QStringLiteral("modal"), true}},
                        [done = std::move(done)](uint code, const QVariantMap& results) {
                            const QString source =
                                code == 0 ? pathFromUri(results.value(QStringLiteral("uri")).toString())
                                          : QString();
                            if (source.isEmpty() || !QFileInfo::exists(source)) {
                                done({});
                                return;
                            }
                            QString suffix = QFileInfo(source).suffix();
                            if (suffix.isEmpty()) suffix = QStringLiteral("png");
                            QString target = newAttachmentFile(QStringLiteral("Capture"), suffix);
                            if (!QFile::rename(source, target)) target = source;
                            done({Attachment{target, true}});
                        });
}

void pickFiles(const QString& title, std::function<void(std::vector<Attachment>)> done) {
    PortalRequest::call(
        QStringLiteral("org.freedesktop.portal.FileChooser"), QStringLiteral("OpenFile"), {QString(), title},
        {{QStringLiteral("multiple"), true},
         {QStringLiteral("modal"), true},
         {QStringLiteral("accept_label"), QStringLiteral("Joindre")}},
        [done = std::move(done)](uint code, const QVariantMap& results) {
            std::vector<Attachment> files;
            if (code == 0)
                for (const QString& uri : results.value(QStringLiteral("uris")).toStringList())
                    if (const QString path = pathFromUri(uri); !path.isEmpty()) files.push_back({path});
            done(std::move(files));
        });
}

} // namespace hello::agent
