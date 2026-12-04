#include "agent/agent_desktop.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QUrl>
#include <array>

#include "core/launcher_model.hpp"
#include "core/settings.hpp"

namespace hello::agent {

namespace {

// (commande, nom, gabarit : {dir} et {argv} remplacés), comme desktop.py:TERMINALS.
struct Terminal {
    const char* command;
    const char* name;
    std::array<const char*, 6> args;
};

constexpr auto TERMINALS = std::to_array<Terminal>({
    {"ghostty", "Ghostty", {"--working-directory={dir}", "-e", "{argv}"}},
    {"kitty", "kitty", {"--directory", "{dir}", "{argv}"}},
    {"wezterm", "WezTerm", {"start", "--cwd", "{dir}", "--", "{argv}"}},
    {"alacritty", "Alacritty", {"--working-directory", "{dir}", "-e", "{argv}"}},
    {"foot", "foot", {"-D", "{dir}", "{argv}"}},
    {"konsole", "Konsole", {"--workdir", "{dir}", "-e", "{argv}"}},
    {"gnome-terminal", "Terminal GNOME", {"--working-directory={dir}", "--", "{argv}"}},
    {"ptyxis", "Ptyxis", {"--new-window", "--working-directory={dir}", "--", "{argv}"}},
    {"xfce4-terminal", "Terminal Xfce", {"--working-directory={dir}", "-x", "{argv}"}},
    {"xterm", "XTerm", {"-e", "{argv}"}},
});

const Terminal& chosenTerminal(const Settings& settings) {
    const QString wanted = settings.value(QStringLiteral("terminal")).toString();
    const Terminal* first = nullptr;
    for (const Terminal& t : TERMINALS) {
        if (QStandardPaths::findExecutable(QString::fromLatin1(t.command)).isEmpty()) continue;
        if (wanted == QLatin1String(t.command)) return t;
        if (!first) first = &t;
    }
    return first ? *first : TERMINALS.back();
}

QString userShell() {
    QString sh = qEnvironmentVariable("SHELL");
    if (sh.isEmpty()) sh = QStandardPaths::findExecutable(QStringLiteral("zsh"));
    return sh.isEmpty() ? QStringLiteral("/bin/bash") : sh;
}

QString quote(const QString& s) {
    QString out = s;
    out.replace(u'\'', QStringLiteral("'\"'\"'"));
    return u'\'' + out + u'\'';
}

constexpr auto NOTIFICATIONS = "org.freedesktop.Notifications";
constexpr auto NOTIFICATIONS_PATH = "/org/freedesktop/Notifications";
constexpr auto PORTAL = "org.freedesktop.portal.Desktop";
constexpr auto PORTAL_PATH = "/org/freedesktop/portal/desktop";

QString pathFromUri(const QString& uri) {
    const QUrl url(uri);
    return url.isLocalFile() ? url.toLocalFile() : QString();
}

} // namespace

// MARK: - Bureau

DefaultDesktop::DefaultDesktop(Settings& settings, LauncherModel& launcher)
    : m_settings(settings), m_launcher(launcher) {}

void DefaultDesktop::runInTerminal(const QString& command, const QString& directory) {
    const QString sh = userShell();
    const QStringList argv =
        command.isEmpty()
            ? QStringList{sh, QStringLiteral("-l")}
            : QStringList{sh, QStringLiteral("-lic"),
                          command + QStringLiteral("; exec ") + quote(sh) + QStringLiteral(" -l")};
    const Terminal& terminal = chosenTerminal(m_settings);
    QStringList args;
    for (const char* part : terminal.args) {
        if (!part) break;
        if (qstrcmp(part, "{argv}") == 0)
            args += argv;
        else
            args.append(QString::fromLatin1(part).replace(QStringLiteral("{dir}"), directory));
    }
    if (QProcess::startDetached(QString::fromLatin1(terminal.command), args, directory)) return;
    // Dernier recours : xdg-terminal-exec (standard en cours d'adoption).
    QProcess::startDetached(QStringLiteral("xdg-terminal-exec"), argv, directory);
}

QString DefaultDesktop::terminalName() const {
    return QString::fromUtf8(chosenTerminal(m_settings).name);
}

void DefaultDesktop::openPath(const QString& path) {
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void DefaultDesktop::copy(const QString& text) {
    emit m_launcher.copyRequested(text);
}

// MARK: - Notifications

DBusNotifier::DBusNotifier(QObject* parent) : QObject(parent) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QString::fromLatin1(NOTIFICATIONS), QString::fromLatin1(NOTIFICATIONS_PATH),
                QString::fromLatin1(NOTIFICATIONS), QStringLiteral("ActionInvoked"), this,
                SLOT(actionInvoked(uint, QString)));
    bus.connect(QString::fromLatin1(NOTIFICATIONS), QString::fromLatin1(NOTIFICATIONS_PATH),
                QString::fromLatin1(NOTIFICATIONS), QStringLiteral("NotificationClosed"), this,
                SLOT(closed(uint, uint)));
}

void DBusNotifier::notify(const QString& title, const QString& body, std::function<void()> activated) {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(NOTIFICATIONS), QString::fromLatin1(NOTIFICATIONS_PATH),
        QString::fromLatin1(NOTIFICATIONS), QStringLiteral("Notify"));
    const QVariantMap hints{{QStringLiteral("desktop-entry"), QStringLiteral(APP_ID)}};
    message << QStringLiteral("Hello") << uint{0} << QStringLiteral(APP_ID) << title << body
            << QStringList{QStringLiteral("default"), QStringLiteral("Ouvrir")} << hints << int{-1};
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, activated = std::move(activated)](QDBusPendingCallWatcher* call) {
                const QDBusPendingReply<uint> reply = *call;
                if (reply.isValid() && activated) m_pending[reply.value()] = activated;
                call->deleteLater();
            });
}

void DBusNotifier::actionInvoked(uint id, const QString& key) {
    const auto it = m_pending.find(id);
    if (it == m_pending.end() || key != u"default") return;
    const auto activated = it->second;
    m_pending.erase(it);
    activated();
}

void DBusNotifier::closed(uint id, uint) {
    m_pending.erase(id);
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
