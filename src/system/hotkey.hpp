#pragma once

#include <QDBusArgument>
#include <QDBusConnection>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <array>
#include <chrono>
#include <functional>
#include <map>
#include <optional>

class QDBusMessage;

namespace hello {

class Settings;

// Une combinaison kglobalaccel, type D-Bus (ai) : quatre codes QKeySequence (le premier seul sert ici).
struct KeySequence {
    QList<int> keys;
};

// Un raccourci du portail GlobalShortcuts, type D-Bus (sa{sv}).
struct PortalShortcut {
    QString id;
    QVariantMap options;
};

QDBusArgument& operator<<(QDBusArgument& arg, const KeySequence& seq);
const QDBusArgument& operator>>(const QDBusArgument& arg, KeySequence& seq);
QDBusArgument& operator<<(QDBusArgument& arg, const PortalShortcut& shortcut);
const QDBusArgument& operator>>(const QDBusArgument& arg, PortalShortcut& shortcut);

// Raccourci global (hello/hotkey.py). Sur Plasma, Hello parle à kglobalaccel comme une app KDE native : il
// déclare son action et reprend la combinaison à son propriétaire au premier lancement (Alt Espace à KRunner,
// qui garde Alt F2). Ailleurs, portail org.freedesktop.portal.GlobalShortcuts. Sans portail,
// `hello --toggle` reste utilisable depuis n'importe quel gestionnaire de raccourcis.
class Hotkey : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString description READ description NOTIFY stateChanged)
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)

public:
    enum class State { Pending, Bound, Unavailable, Refused };

    struct Choice {
        const char* trigger;
        const char* title;
        const char* detail;
    };
    // hotkey.py:CHOICES (format du portail : MODIFICATEUR+touche).
    static constexpr auto CHOICES = std::to_array<Choice>({
        {"ALT+space", "Alt Espace", "Remplace KRunner sur Plasma (qui garde Alt F2)"},
        {"LOGO+space", "Super Espace", "L'équivalent de ⌘ Espace sur Mac"},
        {"CTRL+space", "Ctrl Espace", "Peut entrer en conflit avec certaines méthodes de saisie"},
        {"LOGO+r", "Super R", "Comme « Exécuter » sous Windows"},
        {"CTRL+ALT+space", "Ctrl Alt Espace", "Rarement utilisé ailleurs"},
    });
    static constexpr auto SHORTCUT_ID = "toggle";
    static constexpr int CALL_TIMEOUT_MS = 2000;
    static constexpr int VERSION_TIMEOUT_MS = 1000;
    // KGlobalAccel::SetPresent : l'action est tenue par un programme en cours d'exécution.
    static constexpr uint SET_PRESENT = 2;
    // Un même appui peut arriver par les deux chemins : un seul compte.
    static constexpr std::chrono::milliseconds DEBOUNCE{300};

    Hotkey(Settings& settings, QDBusConnection bus, QObject* parent = nullptr);
    ~Hotkey() override;

    // « ALT+space » → code QKeySequence (modificateurs | touche).
    static std::optional<int> qtKey(QStringView trigger);
    // Code QKeySequence → « Alt Espace ».
    static QString keyLabel(int code);
    // « LOGO+space » → « Super Espace » (le déclencheur tel quel s'il n'est pas dans CHOICES).
    static QString label(QStringView trigger);
    static bool isKde();

    void start();
    void stop();
    // Propose la combinaison au bureau. Sur Plasma, Hello la prend lui-même quand on la choisit (`force`).
    Q_INVOKABLE void bind(const QString& trigger = {}, bool force = false);
    // Fenêtre du bureau pour changer le raccourci (portail v2), sinon les réglages de KDE.
    Q_INVOKABLE bool configure();

    State state() const { return m_state; }
    bool active() const;
    QString description() const;

signals:
    void activated();
    void stateChanged();

private slots:
    void onKdePressed(const QString& component, const QString& shortcut, qlonglong timestamp);
    void onPortalActivated(const QDBusMessage& message);
    void onPortalResponse(const QDBusMessage& message);

private:
    using Response = std::function<void(uint code, const QVariantMap& results)>;

    std::optional<QDBusMessage> kga(const QString& method, const QVariantList& args) const;
    QList<int> kdeKeys(const QStringList& action) const;
    bool kdeRegister(const QString& trigger);
    bool kdeTake(const QString& trigger);
    bool startKde();
    void startPortal();
    void registerApp();
    uint portalVersion() const;
    void portalRequest(const QString& method, const std::function<QVariantList(const QString& token)>& args,
                       Response onResponse);
    void setState(State state);
    void fire();

    Settings& m_settings;
    QDBusConnection m_bus;
    State m_state = State::Pending;
    bool m_kde = false;
    std::optional<QString> m_session;
    std::optional<QString> m_triggerDescription;
    std::map<QString, Response> m_requests;
    std::optional<std::chrono::steady_clock::time_point> m_lastFire;
};

} // namespace hello

Q_DECLARE_METATYPE(hello::KeySequence)
Q_DECLARE_METATYPE(hello::PortalShortcut)
