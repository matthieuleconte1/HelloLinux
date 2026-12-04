#include "system/single_instance.hpp"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>
#include <QDeadlineTimer>
#include <QLoggingCategory>
#include <QThread>
#include <algorithm>
#include <array>
#include <csignal>
#include <sys/types.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcCli, "hello.cli", QtInfoMsg)

namespace hello {

namespace {

constexpr int STALE_POLL_MS = 50;

// Réponses d'un programme qui tient le nom sans connaître l'interface Cli (la 2.1 : GApplication).
constexpr auto WITHOUT_CLI = std::to_array<QDBusError::ErrorType>(
    {QDBusError::UnknownObject, QDBusError::UnknownInterface, QDBusError::UnknownMethod});

const QString TOGGLE = QStringLiteral("toggle");
const QString SHOW = QStringLiteral("show");
const QString QUERY = QStringLiteral("query");
const QString BACKGROUND = QStringLiteral("background");
const QString QUIT = QStringLiteral("quit");

} // namespace

void CliRequest::addOptions(QCommandLineParser& parser) {
    parser.addOption({{QStringLiteral("t"), TOGGLE}, QStringLiteral("Ouvre ou ferme le panneau")});
    parser.addOption(
        {{QStringLiteral("s"), SHOW},
         QStringLiteral("Ouvre le panneau dans un mode (apps, emoji, clipboard, colors, chats…)"),
         QStringLiteral("MODE")});
    parser.addOption(
        {QUERY, QStringLiteral("Ouvre le panneau avec ce texte déjà tapé"), QStringLiteral("TEXTE")});
    parser.addOption({{QStringLiteral("b"), BACKGROUND},
                      QStringLiteral("Démarre sans ouvrir le panneau (ouverture de session)")});
    parser.addOption({{QStringLiteral("q"), QUIT}, QStringLiteral("Quitte Hello")});
}

// Même priorité que app.py:do_command_line : quitter, basculer, mode, texte, arrière-plan, sinon ouvrir.
CliRequest CliRequest::fromParser(const QCommandLineParser& parser) {
    CliRequest request;
    if (parser.isSet(QUIT))
        request.action = Action::Quit;
    else if (parser.isSet(TOGGLE))
        request.action = Action::Toggle;
    else if (parser.isSet(SHOW))
        request.mode = parser.value(SHOW);
    else if (parser.isSet(QUERY))
        request.query = parser.value(QUERY);
    else if (parser.isSet(BACKGROUND))
        request.action = Action::Background;
    return request;
}

CliRequest CliRequest::parse(const QStringList& arguments) {
    QCommandLineParser parser;
    addOptions(parser);
    parser.parse(QStringList{QStringLiteral("hello")} + arguments);
    return fromParser(parser);
}

QStringList CliRequest::toArguments() const {
    switch (action) {
    case Action::Quit:
        return {QStringLiteral("--quit")};
    case Action::Toggle:
        return {QStringLiteral("--toggle")};
    case Action::Background:
        return {QStringLiteral("--background")};
    case Action::Show:
        break;
    }
    if (!mode.isEmpty()) return {QStringLiteral("--show"), mode};
    if (query) return {QStringLiteral("--query"), *query};
    return {};
}

SingleInstance::SingleInstance(QObject* parent) : QObject(parent) {}

SingleInstance::~SingleInstance() {
    if (!m_bus) return;
    m_bus->unregisterObject(QString::fromLatin1(PATH));
    m_bus->unregisterService(QString::fromLatin1(SERVICE));
}

bool SingleInstance::takeName(QDBusConnection& bus) {
    const QDBusReply<QDBusConnectionInterface::RegisterServiceReply> reply = bus.interface()->registerService(
        QString::fromLatin1(SERVICE), QDBusConnectionInterface::DontQueueService,
        QDBusConnectionInterface::DontAllowReplacement);
    return reply.isValid() && reply.value() == QDBusConnectionInterface::ServiceRegistered;
}

// Le nom est tenu par un programme qui ne répond pas à Cli (Hello 2.1, ou instance figée) : on l'arrête et on
// attend que le nom se libère.
bool SingleInstance::replaceStaleOwner(QDBusConnection& bus) {
    const QDBusReply<uint> pid = bus.interface()->servicePid(QString::fromLatin1(SERVICE));
    if (pid.isValid() && pid.value() > 0 && static_cast<pid_t>(pid.value()) != getpid()) {
        qCWarning(lcCli, "Hello : l'instance %u ne répond pas, elle est remplacée", pid.value());
        ::kill(static_cast<pid_t>(pid.value()), SIGTERM);
    }
    const QDeadlineTimer deadline(STALE_WAIT);
    while (!deadline.hasExpired()) {
        if (takeName(bus)) return true;
        QThread::msleep(STALE_POLL_MS);
    }
    return takeName(bus);
}

SingleInstance::Claim SingleInstance::claim(QDBusConnection bus, const QStringList& arguments) {
    if (!bus.isConnected()) return {Outcome::Primary};
    if (!bus.registerObject(QString::fromLatin1(PATH), this, QDBusConnection::ExportScriptableSlots))
        return {Outcome::Failed, 1};
    if (takeName(bus)) {
        m_bus = bus;
        return {Outcome::Primary};
    }

    QDBusMessage call =
        QDBusMessage::createMethodCall(QString::fromLatin1(SERVICE), QString::fromLatin1(PATH),
                                       QString::fromLatin1(INTERFACE), QStringLiteral("Command"));
    call << arguments;
    const QDBusMessage reply = bus.call(call, QDBus::Block, FORWARD_TIMEOUT_MS);
    if (reply.type() == QDBusMessage::ReplyMessage) {
        bus.unregisterObject(QString::fromLatin1(PATH));
        return {Outcome::Forwarded, reply.arguments().value(0).toInt()};
    }

    // Le propriétaire est parti entre-temps : le nom est libre.
    const QDBusError::ErrorType error = QDBusError(reply).type();
    if (error == QDBusError::ServiceUnknown && takeName(bus)) {
        m_bus = bus;
        return {Outcome::Primary};
    }
    // Une instance figée (pas de réponse) est laissée en paix ; seule celle qui répond sans Cli est
    // remplacée.
    const bool withoutCli = std::ranges::contains(WITHOUT_CLI, error);
    if (withoutCli && replaceStaleOwner(bus)) {
        m_bus = bus;
        return {Outcome::Primary};
    }
    bus.unregisterObject(QString::fromLatin1(PATH));
    qCWarning(lcCli, "Hello est déjà lancé mais ne répond pas (%s)", qPrintable(reply.errorMessage()));
    return {Outcome::Failed, 1};
}

void SingleInstance::dispatch(const QStringList& arguments) {
    qCDebug(lcCli, "commande : %s", qPrintable(arguments.join(u' ')));
    emit commandReceived(arguments);
}

int SingleInstance::Command(const QStringList& arguments) {
    dispatch(arguments);
    return 0;
}

} // namespace hello
