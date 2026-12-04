#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QStringList>
#include <chrono>
#include <optional>

class QCommandLineParser;

namespace hello {

// Ce que demande la ligne de commande (`hello --toggle`, `--show emoji`…), transmis tel quel à l'instance
// déjà lancée.
struct CliRequest {
    enum class Action { Show, Toggle, Quit, Background };
    Action action = Action::Show;
    QString mode;
    std::optional<QString> query;

    static void addOptions(QCommandLineParser& parser);
    static CliRequest fromParser(const QCommandLineParser& parser);
    // Arguments transmis par D-Bus (sans le nom du programme), relus par parse().
    static CliRequest parse(const QStringList& arguments);
    QStringList toArguments() const;
};

// Une seule instance par session : nom D-Bus APP_ID, objet /io/github/matthieuleconte1/Hello, interface
// io.github.matthieuleconte1.Hello.Cli, méthode Command(as) → i. La deuxième instance transmet sa ligne de
// commande à la première puis sort.
//
// Passage de la 2.1 : la Hello Python (GApplication) possède déjà ce nom mais ne connaît pas l'interface Cli.
// Une instance qui tient le nom et répond « objet, interface ou méthode inconnus » à Command est arrêtée
// (SIGTERM), puis le nom est repris. Une instance qui ne répond pas du tout (figée) est laissée en paix : la
// nouvelle sort avec le code 1 et un message.
class SingleInstance : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.matthieuleconte1.Hello.Cli")

public:
    static constexpr auto SERVICE = APP_ID;
    static constexpr auto PATH = "/io/github/matthieuleconte1/Hello";
    static constexpr auto INTERFACE = "io.github.matthieuleconte1.Hello.Cli";
    static constexpr int FORWARD_TIMEOUT_MS = 2000;
    static constexpr std::chrono::milliseconds STALE_WAIT{3000};

    enum class Outcome { Primary, Forwarded, Failed };
    struct Claim {
        Outcome outcome;
        int code = 0;
    };

    explicit SingleInstance(QObject* parent = nullptr);
    ~SingleInstance() override;

    // Prend le nom sur `bus`, ou transmet `arguments` à l'instance qui le tient.
    Claim claim(QDBusConnection bus, const QStringList& arguments);
    // Vrai quand cette instance tient le nom (faux en --selftest ou sans bus de session).
    bool claimed() const { return m_bus.has_value(); }
    // Traite une commande locale (première instance) comme si elle arrivait par D-Bus.
    void dispatch(const QStringList& arguments);

public slots:
    // Appelée par la deuxième instance (D-Bus) ; 0 = commande acceptée.
    Q_SCRIPTABLE int Command(const QStringList& arguments);

signals:
    void commandReceived(const QStringList& arguments);

private:
    bool takeName(QDBusConnection& bus);
    bool replaceStaleOwner(QDBusConnection& bus);

    std::optional<QDBusConnection> m_bus;
};

} // namespace hello
