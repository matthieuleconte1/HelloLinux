#include "system/hotkey.hpp"

#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QProcess>
#include <QUuid>

#include "core/settings.hpp"

namespace hello {

namespace {

const QString KGA_SERVICE = QStringLiteral("org.kde.kglobalaccel");
const QString KGA_PATH = QStringLiteral("/kglobalaccel");
const QString KGA_INTERFACE = QStringLiteral("org.kde.KGlobalAccel");
const QString KGA_COMPONENT_PATH = QStringLiteral("/component/io_github_matthieuleconte1_Hello");
const QString KGA_COMPONENT_INTERFACE = QStringLiteral("org.kde.kglobalaccel.Component");

const QString PORTAL = QStringLiteral("org.freedesktop.portal.Desktop");
const QString PORTAL_PATH = QStringLiteral("/org/freedesktop/portal/desktop");
const QString PORTAL_IFACE = QStringLiteral("org.freedesktop.portal.GlobalShortcuts");
const QString PORTAL_REQUEST = QStringLiteral("org.freedesktop.portal.Request");
const QString DESCRIPTION = QStringLiteral("Ouvrir Hello");

constexpr int KEY_SPACE = 0x20;
constexpr int KEY_MASK = 0x01FFFFFF;

struct Modifier {
    const char* portal;
    int flag;
};
constexpr auto QT_MODIFIERS = std::to_array<Modifier>({
    {"SHIFT", 0x02000000},
    {"CTRL", 0x04000000},
    {"ALT", 0x08000000},
    {"LOGO", 0x10000000},
});

struct ModifierName {
    int flag;
    const char* name;
};
// Ordre d'affichage de hotkey.py:QT_NAMES.
constexpr auto QT_NAMES = std::to_array<ModifierName>({
    {0x10000000, "Meta"},
    {0x04000000, "Ctrl"},
    {0x08000000, "Alt"},
    {0x02000000, "Maj"},
});

QStringList helloAction() {
    return {QStringLiteral(APP_ID), QString::fromLatin1(Hotkey::SHORTCUT_ID), QStringLiteral("Hello"),
            DESCRIPTION};
}

KeySequence single(int code) {
    return KeySequence{{code, 0, 0, 0}};
}

QVariantMap toMap(const QVariant& value) {
    if (value.canConvert<QDBusArgument>()) return qdbus_cast<QVariantMap>(value.value<QDBusArgument>());
    return value.toMap();
}

QString toPath(const QVariant& value) {
    if (value.canConvert<QDBusObjectPath>()) return value.value<QDBusObjectPath>().path();
    return value.toString();
}

} // namespace

QDBusArgument& operator<<(QDBusArgument& arg, const KeySequence& seq) {
    arg.beginStructure();
    arg << seq.keys;
    arg.endStructure();
    return arg;
}

const QDBusArgument& operator>>(const QDBusArgument& arg, KeySequence& seq) {
    arg.beginStructure();
    arg >> seq.keys;
    arg.endStructure();
    return arg;
}

QDBusArgument& operator<<(QDBusArgument& arg, const PortalShortcut& shortcut) {
    arg.beginStructure();
    arg << shortcut.id << shortcut.options;
    arg.endStructure();
    return arg;
}

const QDBusArgument& operator>>(const QDBusArgument& arg, PortalShortcut& shortcut) {
    arg.beginStructure();
    arg >> shortcut.id >> shortcut.options;
    arg.endStructure();
    return arg;
}

Hotkey::Hotkey(Settings& settings, QDBusConnection bus, QObject* parent)
    : QObject(parent), m_settings(settings), m_bus(std::move(bus)) {
    qDBusRegisterMetaType<KeySequence>();
    qDBusRegisterMetaType<QList<KeySequence>>();
    qDBusRegisterMetaType<PortalShortcut>();
    qDBusRegisterMetaType<QList<PortalShortcut>>();
}

Hotkey::~Hotkey() = default;

std::optional<int> Hotkey::qtKey(QStringView trigger) {
    const auto parts = trigger.split(u'+');
    if (parts.isEmpty()) return std::nullopt;
    const QStringView key = parts.last();
    int code = 0;
    if (key.compare(u"space", Qt::CaseInsensitive) == 0)
        code = KEY_SPACE;
    else if (key.size() == 1 && key.front().isLetterOrNumber() && key.front().unicode() < 0x80)
        code = key.front().toUpper().unicode();
    else
        return std::nullopt;
    for (qsizetype i = 0; i + 1 < parts.size(); ++i) {
        const auto it = std::ranges::find_if(QT_MODIFIERS, [&](const Modifier& m) {
            return parts[i].compare(QLatin1String(m.portal), Qt::CaseInsensitive) == 0;
        });
        if (it == QT_MODIFIERS.end()) return std::nullopt;
        code |= it->flag;
    }
    return code;
}

QString Hotkey::keyLabel(int code) {
    QStringList names;
    for (const ModifierName& m : QT_NAMES)
        if (code & m.flag) names.append(QString::fromLatin1(m.name));
    const int key = code & KEY_MASK;
    if (key == KEY_SPACE)
        names.append(QStringLiteral("Espace"));
    else if (key > KEY_SPACE && key < 0x7F)
        names.append(QChar(key));
    else
        names.append(QStringLiteral("0x%1").arg(key, 0, 16));
    return names.join(u' ');
}

QString Hotkey::label(QStringView trigger) {
    for (const Choice& choice : CHOICES)
        if (trigger == QLatin1String(choice.trigger)) return QString::fromUtf8(choice.title);
    return trigger.toString();
}

bool Hotkey::isKde() {
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QLatin1String("KDE"));
}

// MARK: Plasma (kglobalaccel)

std::optional<QDBusMessage> Hotkey::kga(const QString& method, const QVariantList& args) const {
    if (!m_bus.isConnected()) return std::nullopt;
    QDBusMessage call = QDBusMessage::createMethodCall(KGA_SERVICE, KGA_PATH, KGA_INTERFACE, method);
    call.setArguments(args);
    call.setAutoStartService(false);
    const QDBusMessage reply = m_bus.call(call, QDBus::Block, CALL_TIMEOUT_MS);
    if (reply.type() != QDBusMessage::ReplyMessage) return std::nullopt;
    return reply;
}

QList<int> Hotkey::kdeKeys(const QStringList& action) const {
    const auto reply = kga(QStringLiteral("shortcutKeys"), {action});
    QList<int> out;
    if (!reply || reply->arguments().isEmpty()) return out;
    const auto sequences = qdbus_cast<QList<KeySequence>>(reply->arguments().first());
    for (const KeySequence& seq : sequences)
        if (!seq.keys.isEmpty() && seq.keys.first() != 0) out.append(seq.keys.first());
    return out;
}

bool Hotkey::kdeTake(const QString& trigger) {
    const std::optional<int> code = qtKey(trigger);
    if (!code) return false;
    const QStringList hello = helloAction();
    const auto ownerReply = kga(QStringLiteral("actionList"), {QVariant::fromValue(single(*code))});
    const QStringList owner = ownerReply && !ownerReply->arguments().isEmpty()
                                  ? ownerReply->arguments().first().toStringList()
                                  : QStringList{};
    if (owner.size() >= 2 && owner.mid(0, 2) != hello.mid(0, 2)) {
        QList<KeySequence> keep;
        for (int key : kdeKeys(owner))
            if (key != *code) keep.append(single(key));
        kga(QStringLiteral("setForeignShortcutKeys"), {owner, QVariant::fromValue(keep)});
    }
    return kga(QStringLiteral("setForeignShortcutKeys"),
               {hello, QVariant::fromValue(QList<KeySequence>{single(*code)})})
        .has_value();
}

// Sans cette déclaration, KDE garde la combinaison mais la considère inactive et KWin ignore la touche.
bool Hotkey::kdeRegister(const QString& trigger) {
    const QStringList hello = helloAction();
    if (!kga(QStringLiteral("doRegister"), {hello})) return false;
    // Sans NoAutoloading, kglobalaccel garde la combinaison déjà enregistrée (choisie par l'utilisateur).
    kga(QStringLiteral("setShortcutKeys"), {hello, QVariant::fromValue(QList<KeySequence>{}), SET_PRESENT});
    if (kdeKeys(hello).isEmpty()) kdeTake(trigger);
    return !kdeKeys(hello).isEmpty();
}

bool Hotkey::startKde() {
    m_bus.connect(KGA_SERVICE, KGA_COMPONENT_PATH, KGA_COMPONENT_INTERFACE,
                  QStringLiteral("globalShortcutPressed"), this,
                  SLOT(onKdePressed(QString, QString, qlonglong)));
    m_kde = true;
    const bool ok = kdeRegister(m_settings.value(QStringLiteral("hotkey")).toString());
    setState(ok ? State::Bound : State::Refused);
    return ok;
}

void Hotkey::onKdePressed(const QString& component, const QString& shortcut, qlonglong) {
    if (component == QLatin1String(APP_ID) && shortcut == QLatin1String(SHORTCUT_ID)) fire();
}

// MARK: Portail

// Annonce l'identifiant de Hello au portail (app non sandboxée, portail ≥ 1.19) ; sans effet ailleurs.
void Hotkey::registerApp() {
    QDBusMessage call = QDBusMessage::createMethodCall(PORTAL, PORTAL_PATH,
                                                       QStringLiteral("org.freedesktop.host.portal.Registry"),
                                                       QStringLiteral("Register"));
    call << QStringLiteral(APP_ID) << QVariantMap{};
    call.setAutoStartService(false);
    m_bus.call(call, QDBus::Block, CALL_TIMEOUT_MS);
}

uint Hotkey::portalVersion() const {
    QDBusMessage call = QDBusMessage::createMethodCall(
        PORTAL, PORTAL_PATH, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    call << PORTAL_IFACE << QStringLiteral("version");
    call.setAutoStartService(false);
    const QDBusMessage reply = m_bus.call(call, QDBus::Block, VERSION_TIMEOUT_MS);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return 0;
    return reply.arguments().first().value<QDBusVariant>().variant().toUInt();
}

void Hotkey::portalRequest(const QString& method, const std::function<QVariantList(const QString&)>& args,
                           Response onResponse) {
    const QString token = QStringLiteral("hello_") + QUuid::createUuid().toString(QUuid::Id128).left(12);
    QString sender = m_bus.baseService().mid(1);
    sender.replace(u'.', u'_');
    const QString handle = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    // Abonné avant l'appel pour ne jamais rater une réponse rapide.
    m_requests[handle] = std::move(onResponse);
    m_bus.connect(PORTAL, handle, PORTAL_REQUEST, QStringLiteral("Response"), this,
                  SLOT(onPortalResponse(QDBusMessage)));

    QDBusMessage call = QDBusMessage::createMethodCall(PORTAL, PORTAL_PATH, PORTAL_IFACE, method);
    call.setArguments(args(token));
    call.setAutoStartService(false);
    auto* watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, handle] {
        watcher->deleteLater();
        if (!watcher->isError()) return;
        m_bus.disconnect(PORTAL, handle, PORTAL_REQUEST, QStringLiteral("Response"), this,
                         SLOT(onPortalResponse(QDBusMessage)));
        const auto it = m_requests.find(handle);
        if (it == m_requests.end()) return;
        const Response response = std::move(it->second);
        m_requests.erase(it);
        response(2, {});
    });
}

void Hotkey::onPortalResponse(const QDBusMessage& message) {
    const auto it = m_requests.find(message.path());
    if (it == m_requests.end()) return;
    const Response response = std::move(it->second);
    m_requests.erase(it);
    m_bus.disconnect(PORTAL, message.path(), PORTAL_REQUEST, QStringLiteral("Response"), this,
                     SLOT(onPortalResponse(QDBusMessage)));
    const QVariantList args = message.arguments();
    response(args.value(0).toUInt(), toMap(args.value(1)));
}

void Hotkey::startPortal() {
    // L'enregistrement doit précéder tout autre appel au portail sur cette connexion.
    registerApp();
    if (portalVersion() == 0) {
        setState(State::Unavailable);
        return;
    }
    m_bus.connect(PORTAL, PORTAL_PATH, PORTAL_IFACE, QStringLiteral("Activated"), this,
                  SLOT(onPortalActivated(QDBusMessage)));
    portalRequest(
        QStringLiteral("CreateSession"),
        [](const QString& token) {
            return QVariantList{
                QVariantMap{{QStringLiteral("handle_token"), token},
                            {QStringLiteral("session_handle_token"), token + QStringLiteral("_s")}}};
        },
        [this](uint code, const QVariantMap& results) {
            if (code != 0 || !results.contains(QStringLiteral("session_handle"))) {
                setState(State::Refused);
                return;
            }
            m_session = toPath(results.value(QStringLiteral("session_handle")));
            bind();
        });
}

void Hotkey::onPortalActivated(const QDBusMessage& message) {
    const QVariantList args = message.arguments();
    if (m_session && toPath(args.value(0)) == *m_session &&
        args.value(1).toString() == QLatin1String(SHORTCUT_ID))
        fire();
}

// MARK: Commun

void Hotkey::start() {
    if (isKde() && startKde()) return;
    m_kde = false;
    startPortal();
}

void Hotkey::stop() {
    // Hello quitte : la combinaison reste enregistrée mais KWin ne la capte plus.
    if (m_kde) kga(QStringLiteral("setInactive"), {helloAction()});
}

void Hotkey::bind(const QString& trigger, bool force) {
    const QString wanted =
        trigger.isEmpty() ? m_settings.value(QStringLiteral("hotkey")).toString() : trigger;
    if (m_kde) {
        if (force) kdeTake(wanted);
        setState(kdeKeys(helloAction()).isEmpty() ? State::Refused : State::Bound);
        return;
    }
    if (!m_session) return;
    const QList<PortalShortcut> shortcuts{PortalShortcut{
        QString::fromLatin1(SHORTCUT_ID),
        {{QStringLiteral("description"), DESCRIPTION}, {QStringLiteral("preferred_trigger"), wanted}}}};
    portalRequest(
        QStringLiteral("BindShortcuts"),
        [this, shortcuts](const QString& token) {
            return QVariantList{QVariant::fromValue(QDBusObjectPath(*m_session)),
                                QVariant::fromValue(shortcuts), QString(),
                                QVariantMap{{QStringLiteral("handle_token"), token}}};
        },
        [this](uint code, const QVariantMap& results) {
            if (code != 0) {
                setState(State::Refused);
                return;
            }
            const QVariant list = results.value(QStringLiteral("shortcuts"));
            const auto bound = list.canConvert<QDBusArgument>()
                                   ? qdbus_cast<QList<PortalShortcut>>(list.value<QDBusArgument>())
                                   : QList<PortalShortcut>{};
            for (const PortalShortcut& s : bound) {
                if (s.id != QLatin1String(SHORTCUT_ID)) continue;
                const QString text = s.options.value(QStringLiteral("trigger_description")).toString();
                m_triggerDescription = text.isEmpty() ? std::nullopt : std::optional<QString>(text);
            }
            setState(State::Bound);
        });
}

bool Hotkey::configure() {
    if (m_session && portalVersion() >= 2) {
        QDBusMessage call = QDBusMessage::createMethodCall(PORTAL, PORTAL_PATH, PORTAL_IFACE,
                                                           QStringLiteral("ConfigureShortcuts"));
        call << QVariant::fromValue(QDBusObjectPath(*m_session)) << QString() << QVariantMap{};
        if (m_bus.call(call, QDBus::Block, CALL_TIMEOUT_MS).type() == QDBusMessage::ReplyMessage) return true;
    }
    return QProcess::startDetached(QStringLiteral("systemsettings"), {QStringLiteral("kcm_keys")});
}

void Hotkey::fire() {
    const auto now = std::chrono::steady_clock::now();
    if (m_lastFire && now - *m_lastFire < DEBOUNCE) return;
    m_lastFire = now;
    emit activated();
}

void Hotkey::setState(State state) {
    m_state = state;
    emit stateChanged();
}

bool Hotkey::active() const {
    return m_state == State::Bound || (isKde() && !kdeKeys(helloAction()).isEmpty());
}

QString Hotkey::description() const {
    if (isKde()) {
        const QList<int> keys = kdeKeys(helloAction());
        if (!keys.isEmpty()) {
            QStringList labels;
            for (int key : keys)
                labels.append(keyLabel(key));
            return labels.join(QStringLiteral(" ou "));
        }
    }
    switch (m_state) {
    case State::Bound:
        return m_triggerDescription.value_or(label(m_settings.value(QStringLiteral("hotkey")).toString()));
    case State::Unavailable:
        return QStringLiteral("portail indisponible : associe « hello --toggle » à un raccourci");
    case State::Refused:
        return QStringLiteral("refusé : associe « hello --toggle » à un raccourci");
    case State::Pending:
        break;
    }
    return QStringLiteral("en attente du bureau…");
}

} // namespace hello
