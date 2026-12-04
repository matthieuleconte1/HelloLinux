#include "agent/agent_mode.hpp"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QtQml>
#include <algorithm>
#include <array>

#include "agent/agent_desktop.hpp"
#include "agent/chats_mode.hpp"
#include "core/application_context.hpp"
#include "core/desktop_actions.hpp"
#include "core/launcher_model.hpp"
#include "core/paths.hpp"
#include "core/settings.hpp"
#include "system/notifications.hpp"
#include "system/updater.hpp"
#include "system/window_controller.hpp"

namespace hello::agent {

namespace {

constexpr auto TINT = "#9141AC";
constexpr int ELAPSED_TICK_MS = 100;
constexpr int DELEGATED_HIDE_MS = 800;
constexpr int CAPTURE_DELAY_MS = 200;
constexpr int SHOWN_STEPS = 8;
constexpr int RECENT_CHATS = 4;
constexpr int LISTED_CHATS = 80;
constexpr int SNIPPET = 90;
constexpr int NOTIFICATION_BODY = 200;
constexpr int SENTENCE_WORDS = 4;

Icon tinted(const QString& name, const QString& tint = QString::fromLatin1(TINT)) {
    return Icon::symbol(name, tint);
}

Item agentItem(QString id, QString title, Icon icon, Action primary) {
    Item item;
    item.id = std::move(id);
    item.title = std::move(title);
    item.icon = std::move(icon);
    item.primary = std::move(primary);
    item.kind = ItemKind::Agent;
    return item;
}

QVariantMap action(const QString& kind, const QString& title, const QString& shortcut) {
    return {{QStringLiteral("kind"), kind},
            {QStringLiteral("title"), title},
            {QStringLiteral("shortcut"), shortcut}};
}

// « il y a 5 min », comme model.py:relative.
QString relative(double timestamp) {
    constexpr double MINUTE = 60, HOUR = 3600, DAY = 86400;
    constexpr int WEEK = 7, MONTH = 31;
    const double now = static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
    const double seconds = std::max(0.0, now - timestamp);
    if (seconds < MINUTE) return QStringLiteral("à l'instant");
    if (seconds < HOUR) return QStringLiteral("il y a %1 min").arg(static_cast<int>(seconds / MINUTE));
    if (seconds < DAY) return QStringLiteral("il y a %1 h").arg(static_cast<int>(seconds / HOUR));
    const int days = static_cast<int>(seconds / DAY);
    if (days < WEEK) return days == 1 ? QStringLiteral("hier") : QStringLiteral("il y a %1 j").arg(days);
    if (days < MONTH) return QStringLiteral("il y a %1 sem.").arg(days / WEEK);
    return QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(timestamp * 1000.0))
        .date()
        .toString(QStringLiteral("dd/MM/yyyy"));
}

int turnLevel(const QJsonObject& turn) {
    const int level = turn.value(QStringLiteral("level")).toInt();
    return level >= 1 && level <= 3 ? level : 1;
}

// shell.py:split_first.
std::pair<QString, QString> splitFirst(const QString& s) {
    const qsizetype space = s.indexOf(u' ');
    if (space < 0) return {s, {}};
    return {s.left(space), s.mid(space + 1).trimmed()};
}

struct Slash {
    const char* name;
    std::array<const char*, 2> aliases;
    const char* argument;
    bool required;
    const char* title;
    const char* summary;
    const char* icon;
};

// Commandes « / » de model.py:SLASH (le niveau donne l'icône de /fast, /work et /code).
constexpr auto SLASH = std::to_array<Slash>({
    {"resume",
     {"history", "conversations"},
     "<recherche>",
     false,
     "Reprendre",
     "Reprendre une conversation passée",
     "hello-chats-symbolic"},
    {"new",
     {"clear", nullptr},
     "<demande>",
     false,
     "Nouvelle",
     "Nouvelle conversation, sans les échanges précédents",
     "hello-new-symbolic"},
    {"fast",
     {nullptr, nullptr},
     "<demande>",
     true,
     "Demander",
     "Niveau 1 · Fast : répond tout de suite",
     "hello-fast-symbolic"},
    {"work",
     {"recherche", "search"},
     "<demande>",
     true,
     "Recherche & Action",
     "Niveau 2 · cherche sur le web et agit sur l'ordinateur",
     "hello-level-work-symbolic"},
    {"code",
     {nullptr, nullptr},
     "<demande>",
     true,
     "Code",
     "Niveau 3 · session de code dans le terminal",
     "hello-code-symbolic"},
    {"retry",
     {"again", nullptr},
     nullptr,
     false,
     "Relancer",
     "Reposer la dernière demande, au même niveau",
     "hello-refresh-symbolic"},
    {"terminal",
     {"continue", nullptr},
     nullptr,
     false,
     "Continuer dans le terminal",
     "Reprendre la conversation dans une session interactive, dans le terminal",
     "hello-terminal-symbolic"},
    {"copy",
     {nullptr, nullptr},
     nullptr,
     false,
     "Copier",
     "Copier la dernière réponse",
     "hello-copy-symbolic"},
    {"delete",
     {"forget", nullptr},
     nullptr,
     false,
     "Supprimer",
     "Supprimer la conversation de l'historique",
     "hello-trash-symbolic"},
    {"memory",
     {nullptr, nullptr},
     nullptr,
     false,
     "Mémoire",
     "Ce que Hermes a retenu de toi (~/.hermes/memories)",
     "hello-help-symbolic"},
    {"model",
     {"models", "settings"},
     nullptr,
     false,
     "Modèles",
     "Choisir les modèles de chaque niveau (Réglages › Agent)",
     "hello-models-symbolic"},
    {"help", {nullptr, nullptr}, nullptr, false, "Aide", "Toutes les commandes « / »", "hello-help-symbolic"},
});

// Intercept : pièces jointes, « ? » et « / » (règle de model.py:_root_items).
class AgentInterceptSource : public RootSource {
public:
    explicit AgentInterceptSource(AgentService& service) : m_service(service) {}

    Placement placement() const override { return Placement::Intercept; }
    // Avant les suggestions et mises à jour de la requête vide : des pièces jointes appellent l'IA.
    int priority() const override { return -2; }

    std::optional<std::vector<Item>> intercept(const RootQuery& query) override {
        const QString& q = query.trimmed;
        if (!m_service.attachments().empty() && m_service.available())
            return m_service.agentItems(q, q.startsWith(u'?'));
        if (q.isEmpty()) return std::nullopt;
        if (q.startsWith(u'?')) return m_service.agentItems(q, true);
        // « /resume », « /code … » : commandes de l'agent, avant les chemins qui commencent par « / ».
        if (q.startsWith(u'/'))
            if (auto slash = m_service.slashItems(q); !slash.empty()) return slash;
        return std::nullopt;
    }

private:
    AgentService& m_service;
};

// Trailing : l'IA en dernier recours, ou en tête si rien ne correspond ou devant une vraie phrase.
class AgentTrailingSource : public RootSource {
public:
    explicit AgentTrailingSource(AgentService& service) : m_service(service) {}

    Placement placement() const override { return Placement::Trailing; }

    std::vector<Item> items(const RootQuery& query, const std::vector<Item>&) override {
        return m_service.agentItems(query.trimmed, false);
    }

    bool leads(const RootQuery& query, const std::vector<Item>& soFar) const override {
        static const QRegularExpression SPACES(QStringLiteral("\\s+"));
        const QString& q = query.trimmed;
        const bool sentence = q.split(SPACES, Qt::SkipEmptyParts).size() >= SENTENCE_WORDS &&
                              !q.startsWith(u'>') && !q.startsWith(u'$');
        return soFar.empty() || sentence;
    }

private:
    AgentService& m_service;
};

} // namespace

// MARK: - Modes

AgentMode::AgentMode(AgentService& service, QObject* parent) : Mode(parent), m_service(service) {}

QString AgentMode::title() const {
    return m_service.assistantName(2);
}

std::vector<Item> AgentMode::items(const QString& query) {
    // Champ de question de suite : « / » liste les commandes de l'agent.
    return m_service.slashItems(query.trimmed());
}

QUrl AgentMode::view() const {
    return QUrl(QStringLiteral("qrc:/qt/qml/Hello/agent/AgentView.qml"));
}

bool AgentMode::handleActivate(const QString& kind) {
    return m_service.activate(kind);
}

void AgentMode::onLeave() {
    m_service.onModeLeave();
}

std::optional<QVariantList> AgentMode::actions() const {
    return m_service.actions();
}

// MARK: - Service

AgentService::AgentService(Settings& settings, LauncherModel& launcher, std::unique_ptr<AgentDesktop> desktop,
                           std::unique_ptr<Notifier> notifier, QString chatsPath, QObject* parent)
    : QObject(parent), m_settings(settings), m_launcher(launcher), m_desktop(std::move(desktop)),
      m_notifier(std::move(notifier)), m_chats(std::move(chatsPath)),
      m_deps{m_settings, m_catalog, m_chats, *m_desktop} {
    m_elapsedTimer.setInterval(ELAPSED_TICK_MS);
    connect(&m_elapsedTimer, &QTimer::timeout, this, [this] {
        if (!thinking()) m_elapsedTimer.stop();
        emit elapsedChanged();
    });
    m_hideTimer.setSingleShot(true);
    m_hideTimer.setInterval(DELEGATED_HIDE_MS);
    // Le terminal passe devant : on referme le panneau.
    connect(&m_hideTimer, &QTimer::timeout, this, [this] { emit m_launcher.requestHide(false); });

    connect(&m_catalog, &EngineCatalog::changed, this, [this] {
        emit availableChanged();
        if (m_launcher.mode() == u"root") m_launcher.refresh();
    });
    connect(&m_settings, &Settings::changed, this, [this](const QString& key) {
        if (key.startsWith(QLatin1String("agent"))) emit availableChanged();
    });
    connect(&m_chats, &ChatStore::changed, this, [this] {
        if (m_chatsMode) emit m_chatsMode->itemsChanged();
    });
    connect(&m_launcher, &LauncherModel::requestHide, this, [this] { setPresented(false); });
    connect(&m_launcher, &LauncherModel::requestShow, this, [this] { setPresented(true); });
    connect(&m_launcher, &LauncherModel::queryChanged, this, [this] { m_escape.reset(); });
    connect(&m_launcher, &LauncherModel::modeChanged, this, [this] { m_escape.reset(); });

    m_mode = new AgentMode(*this);
    m_chatsMode = new ChatsMode(*this);
}

AgentService::~AgentService() = default;

void AgentService::registerModes(Registries& registries) {
    registries.addMode(m_mode);
    registries.addMode(m_chatsMode);
    registries.addRootSource(std::make_unique<AgentInterceptSource>(*this));
    registries.addRootSource(std::make_unique<AgentTrailingSource>(*this));
    registries.addCommand(Command{
        .id = QStringLiteral("cmd.chats"),
        .title = QStringLiteral("Conversations avec l'IA"),
        .subtitle = QStringLiteral("Reprendre ou poser une question de suite"),
        .keywords = QStringLiteral(
            "hermes claude codex ia ai agent chat conversations historique memoire discussions"),
        .icon = tinted(QStringLiteral("hello-chats-symbolic")),
        .action = [this] { m_launcher.enter(QStringLiteral("chats")); },
        .suggested = false,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });
}

bool AgentService::available() const {
    return m_settings.value(QStringLiteral("agentEnabled")).toBool() &&
           std::ranges::any_of(ENGINES, [this](const QString& e) { return m_catalog.installed(e); });
}

QString AgentService::assistantName(int form) const {
    return assistant(m_settings).at(static_cast<std::size_t>(std::clamp(form, 0, 2)));
}

void AgentService::setPresented(bool presented) {
    m_presented = presented;
    if (presented) m_unseenResult = false;
}

void AgentService::setSettingsOpener(std::function<void(const QString& section)> opener) {
    m_settingsOpener = std::move(opener);
}

bool AgentService::inBackground() const {
    return inAgentMode() && m_run && (m_run->isThinking() || m_unseenResult);
}

bool AgentService::inAgentMode() const {
    return m_launcher.mode() == u"agent";
}

void AgentService::refreshItems() {
    if (m_mode) emit m_mode->itemsChanged();
}

// MARK: Racine

std::vector<Item> AgentService::agentItems(const QString& q, bool explicitMarks) {
    if (!available()) return {};
    const QString name = assistantName(0);
    qsizetype marks = 0;
    if (explicitMarks)
        while (marks < q.size() && q[marks] == u'?')
            ++marks;
    const QString request = explicitMarks ? q.mid(marks).trimmed() : q;
    if (request.isEmpty() && !m_attachments.empty()) {
        const auto n = m_attachments.size();
        const QString what = n > 1 ? QStringLiteral("ces %1 fichiers").arg(n)
                             : m_attachments[0].screenshot
                                 ? QStringLiteral("cette capture")
                                 : QStringLiteral("« %1 »").arg(m_attachments[0].name());
        const QString ask =
            QStringLiteral("Qu'est-ce que c'est ? Décris et analyse ") +
            (n > 1 ? QStringLiteral("les pièces jointes.") : QStringLiteral("la pièce jointe."));
        Item item = agentItem(QStringLiteral("agent.attachments"),
                              QStringLiteral("Demander à %1 d'analyser %2").arg(name, what),
                              tinted(QStringLiteral("hello-attach-symbolic")),
                              Action{QStringLiteral("Analyser"), [this, ask] { startAgent(ask, 1); }});
        item.section = QStringLiteral("Agent");
        item.subtitle = QStringLiteral("Ou écris ce qu'il doit en faire · ⌫ retire le dernier fichier");
        item.secondary = Action{QStringLiteral("Recherche & Action"), [this, ask] { startAgent(ask, 2); }};
        return {std::move(item)};
    }
    if (request.isEmpty()) {
        // « ? » seul : l'invite, puis les dernières conversations à reprendre.
        std::vector<Item> out;
        Item hint =
            agentItem(QStringLiteral("agent.hint"), QStringLiteral("Demande n'importe quoi à ") + name,
                      tinted(QStringLiteral("hello-sparkle-symbolic")), Action{QStringLiteral("OK"), [] {}});
        hint.section = QStringLiteral("Agent");
        hint.subtitle =
            QStringLiteral("Auto : le niveau 1 choisit · « ?? » Recherche & Action · « ??? » Code · "
                           "Ctrl O fichier · Ctrl ⇧ S capture");
        out.push_back(std::move(hint));
        const auto& chats = m_chats.conversations();
        const auto recent = std::min(chats.size(), static_cast<std::size_t>(RECENT_CHATS));
        for (std::size_t i = 0; i < recent; ++i)
            out.push_back(chatItem(chats[i], QStringLiteral("Conversations récentes")));
        if (chats.size() > static_cast<std::size_t>(RECENT_CHATS)) {
            Item all = agentItem(
                QStringLiteral("agent.chats"), QStringLiteral("Toutes les conversations"),
                tinted(QStringLiteral("hello-chats-symbolic")),
                Action{QStringLiteral("Ouvrir"), [this] { m_launcher.enter(QStringLiteral("chats")); }});
            all.section = QStringLiteral("Conversations récentes");
            all.subtitle = QStringLiteral("%1 conversations avec l'IA").arg(chats.size());
            out.push_back(std::move(all));
        }
        return out;
    }
    // Par défaut le niveau 1 décide ; « ?? » et « ??? » forcent un niveau.
    const int level = static_cast<int>(std::clamp<qsizetype>(marks, 1, 3));
    const LevelInfo info = levelInfo(level);
    Item item = agentItem(QStringLiteral("agent%1:%2").arg(level).arg(request),
                          level == 1 ? QStringLiteral("Demander à %1 : %2").arg(name, request)
                                     : QStringLiteral("%1 : %2").arg(info.title, request),
                          tinted(info.icon, info.tint),
                          Action{level == 1 ? QStringLiteral("Demander") : info.title,
                                 [this, request, level] { startAgent(request, level); }});
    item.section = QStringLiteral("Agent");
    item.subtitle = levelDetail(level, m_desktop->terminalName()) + QStringLiteral(" · ") +
                    LevelConfig::of(level, m_settings).label(m_catalog);
    item.accessory = QStringLiteral("Niveau %1").arg(level);
    if (level == 1) {
        item.secondary =
            Action{QStringLiteral("Recherche & Action"), [this, request] { startAgent(request, 2); }};
        item.tertiary = Action{QStringLiteral("Code"), [this, request] { startAgent(request, 3); }};
    }
    item.copyText = request;
    return {std::move(item)};
}

std::vector<Item> AgentService::slashItems(const QString& text) {
    if (!available() || !text.startsWith(u'/')) return {};
    const auto [first, args] = splitFirst(text.mid(1));
    const QString word = first.toLower();
    std::vector<Item> out;
    for (const Slash& slash : SLASH) {
        const QString name = QString::fromUtf8(slash.name);
        QStringList names{name};
        for (const char* alias : slash.aliases)
            if (alias) names.append(QString::fromUtf8(alias));
        if (!args.isEmpty() && !names.contains(word)) continue;
        if (args.isEmpty() && !word.isEmpty() &&
            std::ranges::none_of(names, [&word](const QString& n) { return n.startsWith(word); }))
            continue;
        const QString usage =
            u'/' + name + (slash.argument ? u' ' + QString::fromUtf8(slash.argument) : QString());
        const bool missing = slash.required && args.isEmpty();
        Item item = agentItem(QStringLiteral("slash:") + name,
                              args.isEmpty() ? usage : QStringLiteral("/%1 %2").arg(name, args),
                              tinted(QString::fromUtf8(slash.icon)),
                              Action{QString::fromUtf8(slash.title), [this, name, args, missing] {
                                         if (missing)
                                             m_launcher.setQuery(QStringLiteral("/%1 ").arg(name));
                                         else
                                             runSlash(name, args);
                                     }});
        item.section = QStringLiteral("Commandes IA");
        item.subtitle = QString::fromUtf8(slash.summary);
        item.completion = QStringLiteral("/%1 ").arg(name);
        out.push_back(std::move(item));
    }
    return out;
}

void AgentService::runSlash(const QString& name, const QString& args) {
    if (name == u"resume") {
        if (inAgentMode()) leave();
        m_launcher.enter(QStringLiteral("chats"));
        m_launcher.setQuery(args);
    } else if (name == u"new") {
        newConversation(args);
    } else if (name == u"fast") {
        ask(args, 1);
    } else if (name == u"work") {
        ask(args, 2);
    } else if (name == u"code") {
        ask(args, 3);
    } else if (name == u"retry") {
        retryLast();
    } else if (name == u"terminal") {
        continueLastInTerminal();
    } else if (name == u"copy") {
        copyLastAnswer();
    } else if (name == u"delete") {
        deleteCurrentConversation();
    } else if (name == u"memory") {
        openHermesMemory();
    } else if (name == u"model") {
        if (m_settingsOpener) {
            emit m_launcher.requestHide(false);
            m_settingsOpener(QStringLiteral("agent"));
        } else {
            m_launcher.showFlash(QStringLiteral("Réglages › Agent"));
        }
    } else if (name == u"help") {
        m_launcher.setQuery(QStringLiteral("/"));
    }
}

// MARK: Conversations

Item AgentService::chatItem(const std::shared_ptr<Conversation>& conversation,
                            std::optional<QString> section) {
    const QJsonObject last = conversation->turns.empty() ? QJsonObject() : conversation->turns.back();
    const LevelInfo info = levelInfo(turnLevel(last));
    const auto count = conversation->turns.size();
    const QString exchanges = count > 1 ? QStringLiteral(" · %1 échanges").arg(count) : QString();
    const QString answer = last.value(QStringLiteral("answer")).toString();
    const QString snippet = QString(answer).replace(u'\n', u' ').left(SNIPPET);
    Item item = agentItem(
        QStringLiteral("chat:") + conversation->id, conversation->title(), tinted(info.icon, info.tint),
        Action{QStringLiteral("Reprendre"), [this, conversation] { openConversation(conversation); }});
    item.section = std::move(section);
    item.subtitle = relative(conversation->updated()) + exchanges + QStringLiteral(" · ") + snippet;
    if (!last.value(QStringLiteral("sessionID")).toString().isEmpty())
        item.secondary = Action{QStringLiteral("Continuer dans le terminal"), [this, conversation] {
                                    auto* restored = AgentRun::restoring(m_deps, conversation, &m_runOwner);
                                    restored->continueInTerminal();
                                    restored->deleteLater();
                                    emit m_launcher.requestHide(false);
                                }};
    item.remove = Action{QStringLiteral("Supprimer"), [this, id = conversation->id] {
                             m_chats.remove(id);
                             m_launcher.refresh();
                         }};
    if (!answer.isEmpty()) item.copyText = answer;
    return item;
}

std::vector<Item> AgentService::chatItems(const QString& query) {
    const auto found = m_chats.search(query);
    std::vector<Item> out;
    const auto shown = std::min(found.size(), static_cast<std::size_t>(LISTED_CHATS));
    out.reserve(shown);
    for (std::size_t i = 0; i < shown; ++i)
        out.push_back(chatItem(found[i]));
    return out;
}

void AgentService::enterAgentMode() {
    if (inAgentMode())
        m_launcher.setQuery(QString());
    else
        m_launcher.enter(QStringLiteral("agent"));
}

void AgentService::startAgent(const QString& request, int level) {
    // Les pièces jointes partent avec la demande.
    auto* run = new AgentRun(m_deps, request, level, std::exchange(m_attachments, {}), nullptr, &m_runOwner);
    emit attachmentsChanged();
    enterAgentMode();
    attachRun(run);
    run->start();
}

void AgentService::openConversation(const std::shared_ptr<Conversation>& conversation) {
    if (!conversation || conversation->turns.empty()) return;
    auto* run = AgentRun::restoring(m_deps, conversation, &m_runOwner);
    enterAgentMode();
    attachRun(run);
}

void AgentService::followUp(const QString& text, int level) {
    if (!m_run) return;
    auto* run = new AgentRun(m_deps, text, level, {}, m_run->conversation(), &m_runOwner);
    attachRun(run);
    m_launcher.setQuery(QString());
    run->start();
}

void AgentService::ask(const QString& request, int level) {
    if (inAgentMode() && m_run && !m_run->isThinking())
        followUp(request, level);
    else
        startAgent(request, level);
}

void AgentService::newConversation(const QString& request) {
    if (!request.isEmpty()) {
        startAgent(request, 1);
        return;
    }
    if (inAgentMode()) leave();
    m_launcher.setQuery(QStringLiteral("? "));
}

std::shared_ptr<Conversation> AgentService::currentConversation() const {
    if (inAgentMode() && m_run && !m_run->conversation()->turns.empty()) return m_run->conversation();
    for (const auto& chat : m_chats.conversations())
        if (chat && !chat->turns.empty()) return chat;
    return nullptr;
}

void AgentService::retryLast() {
    const auto conversation = currentConversation();
    if (!conversation || conversation->turns.empty()) {
        m_launcher.showFlash(QStringLiteral("Aucune demande à relancer"));
        return;
    }
    const QJsonObject last = conversation->turns.back();
    auto trimmed = std::make_shared<Conversation>();
    trimmed->id = conversation->id;
    trimmed->extra = conversation->extra;
    trimmed->turns.assign(conversation->turns.begin(), conversation->turns.end() - 1);
    auto* run = new AgentRun(m_deps, last.value(QStringLiteral("request")).toString(), turnLevel(last), {},
                             trimmed, &m_runOwner);
    if (!inAgentMode()) m_launcher.enter(QStringLiteral("agent"));
    attachRun(run);
    m_launcher.setQuery(QString());
    run->start();
}

void AgentService::continueLastInTerminal() {
    const auto conversation = currentConversation();
    if (!conversation || conversation->turns.empty()) {
        m_launcher.showFlash(QStringLiteral("Aucune conversation à continuer"));
        return;
    }
    if (!conversation->turns.back().value(QStringLiteral("sessionID")).toString().isEmpty()) {
        auto* restored = AgentRun::restoring(m_deps, conversation, &m_runOwner);
        restored->continueInTerminal();
        restored->deleteLater();
    } else {
        // Pas de session à reprendre (réponse du niveau 1) : le terminal repart avec les échanges en
        // contexte.
        auto* run =
            new AgentRun(m_deps, QStringLiteral("Reprends cette conversation là où elle s'est arrêtée."), 3,
                         {}, conversation, &m_runOwner);
        run->start();
        run->deleteLater();
    }
    emit m_launcher.requestHide(false);
}

void AgentService::copyLastAnswer() {
    const auto conversation = currentConversation();
    if (!conversation || conversation->turns.empty()) {
        m_launcher.showFlash(QStringLiteral("Aucune réponse à copier"));
        return;
    }
    m_desktop->copy(conversation->turns.back().value(QStringLiteral("answer")).toString());
    m_launcher.showFlash(QStringLiteral("Réponse copiée"));
}

void AgentService::deleteCurrentConversation() {
    const auto conversation = currentConversation();
    if (!conversation) {
        m_launcher.showFlash(QStringLiteral("Aucune conversation à supprimer"));
        return;
    }
    m_chats.remove(conversation->id);
    if (inAgentMode()) leave();
    m_launcher.showFlash(QStringLiteral("Conversation supprimée"));
}

void AgentService::openHermesMemory() {
    const QDir folder(QDir::homePath() + QStringLiteral("/.hermes/memories"));
    if (!folder.exists() || folder.isEmpty()) {
        m_launcher.showFlash(QStringLiteral("Hermes n'a encore rien retenu"));
        return;
    }
    emit m_launcher.requestHide(false);
    m_desktop->openPath(folder.path());
}

// MARK: Demande en cours

void AgentService::detachRun(bool cancelRunning) {
    m_escape.reset();
    m_hideTimer.stop();
    m_elapsedTimer.stop();
    m_unseenResult = false;
    if (!m_run) return;
    AgentRun* previous = m_run;
    m_run = nullptr;
    previous->disconnect(this);
    if (cancelRunning && previous->isThinking()) previous->cancel();
    if (previous->isThinking())
        connect(previous, &AgentRun::finished, previous, &QObject::deleteLater);
    else
        previous->deleteLater();
    emit runChanged();
}

void AgentService::attachRun(AgentRun* run) {
    if (m_run && m_run != run) detachRun(false);
    m_hideTimer.stop();
    m_unseenResult = false;
    m_run = run;
    m_escape.reset();
    m_shownPhase = run->phase();
    connect(run, &AgentRun::changed, this, [this, run] {
        if (run != m_run) return;
        if (run->phase() == AgentRun::Phase::Delegated) m_hideTimer.start();
        emit runChanged();
        if (run->phase() != m_shownPhase) {
            m_shownPhase = run->phase();
            refreshItems();
        }
    });
    connect(run, &AgentRun::finished, this, [this, run] { runFinished(run); });
    if (run->isThinking())
        m_elapsedTimer.start();
    else
        m_elapsedTimer.stop();
    emit runChanged();
    refreshItems();
}

void AgentService::runFinished(AgentRun* run) {
    if (run != m_run) return;
    m_escape.reset();
    // Fermer Hello ne l'arrête pas : s'il finit pendant ce temps, une notification prévient.
    if (m_presented || run->phase() == AgentRun::Phase::Delegated) return;
    m_unseenResult = true;
    if (!m_notifier) return;
    const QString title = engineTitle(run->engine());
    QString heading;
    if (run->phase() == AgentRun::Phase::Answer)
        heading = title + QStringLiteral(" a répondu");
    else if (run->phase() == AgentRun::Phase::Done)
        heading = title + QStringLiteral(" a terminé");
    else if (run->phase() == AgentRun::Phase::Failed)
        heading = title + QStringLiteral(" n'a pas pu répondre");
    if (heading.isEmpty()) return;
    const QString body = (run->request() + QStringLiteral(" — ") + QString(run->text()).replace(u'\n', u' '))
                             .left(NOTIFICATION_BODY);
    QPointer<AgentService> self(this);
    m_notifier->notify(heading, body, [self] {
        if (self) emit self->m_launcher.requestShow();
    });
}

void AgentService::onModeLeave() {
    detachRun(true);
}

void AgentService::leave() {
    detachRun(true);
    if (!m_launcher.query().isEmpty()) m_launcher.setQuery(QString());
    m_launcher.back();
}

void AgentService::escape() {
    // Deux pressions distinctes : arrêter l'IA, ou quitter sa réponse. Une saisie est d'abord effacée.
    if (thinking()) {
        if (m_escape.press(QStringLiteral("cancel")))
            m_run->cancel();
        else
            m_launcher.showFlash(QStringLiteral("Encore Échap pour arrêter · Ctrl W pour masquer"));
    } else if (!m_launcher.query().isEmpty()) {
        m_launcher.setQuery(QString());
    } else if (m_escape.press(QStringLiteral("leave"))) {
        leave();
    } else {
        m_launcher.showFlash(QStringLiteral("Encore Échap pour revenir à la recherche"));
    }
}

bool AgentService::filterKey(int key, Qt::KeyboardModifiers modifiers, bool repeat) {
    const bool ctrl = modifiers & Qt::ControlModifier;
    const bool shift = modifiers & Qt::ShiftModifier;
    const bool root = m_launcher.mode() == u"root";
    if (key != Qt::Key_Escape) m_escape.reset();
    if (inAgentMode()) {
        if (key == Qt::Key_Escape) {
            if (!repeat) escape();
            return true;
        }
        if (key == Qt::Key_Backspace && thinking()) return true;
        if (key == Qt::Key_Backspace && m_launcher.query().isEmpty()) {
            leave();
            return true;
        }
        return false;
    }
    if (!root) return false;
    if (key == Qt::Key_Backspace && !ctrl && m_launcher.query().isEmpty() && !m_attachments.empty()) {
        detach(static_cast<int>(m_attachments.size()) - 1);
        return true;
    }
    if (!available() || !ctrl) return false;
    if (key == Qt::Key_O && !shift) {
        pickFiles();
        return true;
    }
    if (key == Qt::Key_S && shift) {
        capture();
        return true;
    }
    // Fichiers copiés dans le gestionnaire de fichiers ou image copiée : joints à la demande (Ctrl ⇧ V colle
    // le texte).
    if (key == Qt::Key_V && !shift) {
        const auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
        if (!app) return false;
        if (auto found = attachmentsFromClipboard(QGuiApplication::clipboard()->mimeData())) {
            attach(std::move(*found));
            return true;
        }
    }
    return false;
}

bool AgentService::activate(const QString& kind) {
    AgentRun* run = m_run;
    if (!run) return true;
    if (kind == u"hide") {
        emit m_launcher.requestHide(false);
        return true;
    }
    if (kind == u"escape") {
        if (run->isThinking())
            run->cancel();
        else
            leave();
        return true;
    }
    if (m_launcher.query().startsWith(u'/')) return kind != u"primary";
    // Question de suite tapée sous la réponse : ↵ Auto, Ctrl ↵ Recherche & Action, Alt ↵ Code.
    const QString follow = m_launcher.query().trimmed();
    if (!follow.isEmpty() && !run->isThinking()) {
        followUp(follow, kind == u"secondary" ? 2 : kind == u"tertiary" ? 3 : 1);
        return true;
    }
    const auto phase = run->phase();
    const bool answered = phase == AgentRun::Phase::Answer;
    if ((answered || phase == AgentRun::Phase::Done) && kind == u"secondary" && run->level() == 2) {
        run->continueInTerminal(); // continuer la même conversation dans le terminal
        emit m_launcher.requestHide(false);
    } else if (answered && kind == u"secondary") {
        startAgent(run->request(), 2);
    } else if (answered && kind == u"primary") {
        m_desktop->copy(run->text());
        emit m_launcher.requestHide(false);
    } else if (!run->isThinking() && !answered && kind == u"primary") {
        emit m_launcher.requestHide(false);
    }
    return true;
}

std::optional<QVariantList> AgentService::actions() const {
    if (m_launcher.query().startsWith(u'/')) return std::nullopt;
    const QString escapeKeys = QStringLiteral("Échap Échap");
    if (thinking())
        return QVariantList{
            action(QStringLiteral("hide"), QStringLiteral("Arrière-plan"), QStringLiteral("Ctrl W")),
            action(QStringLiteral("escape"), QStringLiteral("Annuler"), escapeKeys)};
    if (!m_launcher.query().trimmed().isEmpty())
        return QVariantList{
            action(QStringLiteral("primary"), QStringLiteral("Demander"), QStringLiteral("↵")),
            action(QStringLiteral("secondary"), QStringLiteral("Recherche & Action"),
                   QStringLiteral("Ctrl ↵")),
            action(QStringLiteral("tertiary"), QStringLiteral("Code"), QStringLiteral("Alt ↵"))};
    if (m_run && m_run->phase() == AgentRun::Phase::Answer)
        return QVariantList{action(QStringLiteral("primary"), QStringLiteral("Copier"), QStringLiteral("↵")),
                            action(QStringLiteral("secondary"),
                                   m_run->level() == 2 ? QStringLiteral("Continuer dans le terminal")
                                                       : QStringLiteral("Recherche & Action"),
                                   QStringLiteral("Ctrl ↵")),
                            action(QStringLiteral("escape"), QStringLiteral("Retour"), escapeKeys)};
    return QVariantList{action(QStringLiteral("primary"), QStringLiteral("Fermer"), QStringLiteral("↵")),
                        action(QStringLiteral("escape"), QStringLiteral("Retour"), escapeKeys)};
}

// MARK: Pièces jointes

void AgentService::attach(std::vector<Attachment> fresh) {
    std::erase_if(fresh, [this](const Attachment& a) { return std::ranges::contains(m_attachments, a); });
    if (fresh.empty()) return;
    std::ranges::move(fresh, std::back_inserter(m_attachments));
    emit attachmentsChanged();
    m_launcher.refresh();
    m_launcher.select(0);
}

void AgentService::detach(int index) {
    if (index < 0 || index >= static_cast<int>(m_attachments.size())) return;
    m_attachments.erase(m_attachments.begin() + index);
    emit attachmentsChanged();
    m_launcher.refresh();
}

bool AgentService::dropFiles(const QStringList& paths) {
    if (!available() || m_launcher.mode() != u"root") return false;
    std::vector<Attachment> files;
    for (const QString& p : paths)
        if (QFileInfo::exists(p)) files.push_back({p});
    attach(std::move(files));
    return true;
}

bool AgentService::dropUrls(const QList<QUrl>& urls) {
    QStringList paths;
    for (const QUrl& url : urls)
        if (url.isLocalFile()) paths.append(url.toLocalFile());
    return dropFiles(paths);
}

void AgentService::stepAside(std::function<void(std::function<void(std::vector<Attachment>)>)> work) {
    // Hello s'efface le temps de choisir, puis revient avec le texte et les pièces jointes d'avant.
    const QString text = m_launcher.query();
    std::vector<Attachment> kept = m_attachments;
    emit m_launcher.requestHide(false);
    QPointer<AgentService> self(this);
    work([self, text, kept = std::move(kept)](std::vector<Attachment> added) {
        if (!self) return;
        emit self->m_launcher.requestShow();
        self->m_attachments = kept;
        self->attach(std::move(added));
        emit self->attachmentsChanged();
        self->m_launcher.setQuery(text);
    });
}

void AgentService::pickFiles() {
    if (!available()) return;
    const QString title = QStringLiteral("Fichiers à donner à ") + assistantName(0);
    stepAside([this, title](auto back) { m_desktop->pickFiles(title, std::move(back)); });
}

void AgentService::capture() {
    if (!available()) return;
    stepAside([this](auto back) {
        QPointer<AgentService> self(this);
        QTimer::singleShot(CAPTURE_DELAY_MS, this, [self, back = std::move(back)]() mutable {
            if (self) self->m_desktop->captureScreen(std::move(back));
        });
    });
}

void AgentService::copyText(const QString& text) {
    m_desktop->copy(text);
    m_launcher.showFlash(QStringLiteral("Copié"));
}

void AgentService::openLink(const QString& url) {
    emit m_launcher.requestHide(false);
    QDesktopServices::openUrl(QUrl(url));
}

// MARK: Vue

QVariantList AgentService::attachmentList() const {
    QVariantList out;
    for (const Attachment& a : m_attachments)
        out.append(QVariantMap{{QStringLiteral("path"), a.path},
                               {QStringLiteral("name"), a.name()},
                               {QStringLiteral("image"), a.isImage()}});
    return out;
}

QVariantList AgentService::runAttachments() const {
    QVariantList out;
    if (!m_run) return out;
    for (const Attachment& a : m_run->attachments())
        out.append(QVariantMap{{QStringLiteral("path"), a.path},
                               {QStringLiteral("name"), a.name()},
                               {QStringLiteral("image"), a.isImage()}});
    return out;
}

QString AgentService::levelText() const {
    if (!m_run) return {};
    if (m_run->isThinking() && m_run->stage() == u"choisit le niveau")
        return QStringLiteral("Auto · choix du niveau…");
    return QStringLiteral("Niveau %1 · %2").arg(m_run->level()).arg(levelInfo(m_run->level()).title);
}

QString AgentService::levelIcon() const {
    return m_run ? levelInfo(m_run->level()).icon : QString();
}

QString AgentService::levelTint() const {
    return m_run ? levelInfo(m_run->level()).tint : QString();
}

QString AgentService::statusIcon() const {
    if (!m_run) return {};
    switch (m_run->phase()) {
    case AgentRun::Phase::Thinking:
    case AgentRun::Phase::Streaming:
        return QStringLiteral("hello-loading-symbolic");
    case AgentRun::Phase::Done:
        return QStringLiteral("hello-ok-symbolic");
    case AgentRun::Phase::Answer:
        return QStringLiteral("hello-chats-symbolic");
    case AgentRun::Phase::Delegated:
        return QStringLiteral("hello-terminal-symbolic");
    case AgentRun::Phase::Failed:
        return QStringLiteral("hello-warning-symbolic");
    }
    return {};
}

QString AgentService::statusTint() const {
    if (!m_run) return {};
    switch (m_run->phase()) {
    case AgentRun::Phase::Done:
        return QStringLiteral("#26A269");
    case AgentRun::Phase::Answer:
        return QStringLiteral("#3584E4");
    case AgentRun::Phase::Failed:
        return QStringLiteral("#E66100");
    default:
        return QString::fromLatin1(TINT);
    }
}

QString AgentService::statusText() const {
    if (!m_run) return {};
    const QString model = m_run->modelLabel();
    switch (m_run->phase()) {
    case AgentRun::Phase::Thinking:
        return QStringLiteral("%1 %2…").arg(model, m_run->stage());
    case AgentRun::Phase::Streaming:
        return model + QStringLiteral(" répond…");
    case AgentRun::Phase::Done:
        return QStringLiteral("Fait");
    case AgentRun::Phase::Answer:
        return QStringLiteral("Réponse de ") + model;
    case AgentRun::Phase::Delegated:
        return QStringLiteral("Envoyé à %1 dans %2")
            .arg(LevelConfig::of(3, m_settings).label(m_catalog), m_desktop->terminalName());
    case AgentRun::Phase::Failed:
        return engineTitle(m_run->engine()) + QStringLiteral(" n'a pas pu répondre");
    }
    return {};
}

QStringList AgentService::steps() const {
    if (!m_run) return {};
    const QStringList& all = m_run->steps();
    return all.mid(std::max<qsizetype>(0, all.size() - SHOWN_STEPS));
}

QString AgentService::hiddenSteps() const {
    if (!m_run) return {};
    const qsizetype hidden = m_run->steps().size() - SHOWN_STEPS;
    if (hidden <= 0) return {};
    return QStringLiteral("+ %1 étape%2 avant").arg(hidden).arg(hidden > 1 ? QStringLiteral("s") : QString());
}

bool AgentService::plainText() const {
    return m_run &&
           (m_run->phase() == AgentRun::Phase::Failed || m_run->phase() == AgentRun::Phase::Delegated);
}

bool AgentService::monospaceText() const {
    return m_run && m_run->phase() == AgentRun::Phase::Failed;
}

QString AgentService::details() const {
    return m_run && m_run->phase() == AgentRun::Phase::Done ? m_run->details() : QString();
}

QString AgentService::elapsed() const {
    if (!thinking()) return {};
    return QString::number(m_run->elapsed(), 'f', 1).replace(u'.', u',') + QStringLiteral(" s");
}

QVariantList AgentService::earlier() const {
    QVariantList out;
    if (!m_run) return out;
    for (const QJsonObject& turn : m_run->earlier()) {
        const LevelInfo info = levelInfo(turnLevel(turn));
        out.append(
            QVariantMap{{QStringLiteral("request"), turn.value(QStringLiteral("request")).toString()},
                        {QStringLiteral("answer"), turn.value(QStringLiteral("answer")).toString()},
                        {QStringLiteral("levelTitle"), info.title},
                        {QStringLiteral("levelTint"), info.tint},
                        {QStringLiteral("code"), turn.value(QStringLiteral("kind")).toString() == u"code"}});
    }
    return out;
}

// MARK: - Enregistrement

AgentService& registerAgentWith(ApplicationContext& ctx, AgentSetup setup) {
    auto& service = ctx.addService(std::make_unique<AgentService>(
        ctx.settings(), ctx.launcher(), std::move(setup.desktop), std::move(setup.notifier),
        Paths::dataDir() + QStringLiteral("/chats.json")));
    service.registerModes(ctx.registries());
    ctx.launcher().addKeyFilter([&service](int key, Qt::KeyboardModifiers modifiers, bool repeat) {
        return service.filterKey(key, modifiers, repeat);
    });
    if (auto* window = ctx.findService<WindowController>()) {
        service.setPresented(window->visible());
        QObject::connect(window, &WindowController::visibleChanged, &service,
                         [&service, window] { service.setPresented(window->visible()); });
        QObject::connect(window, &WindowController::shown, &service,
                         [&service] { service.setPresented(true); });
        window->addResumeCheck([&service] { return service.inBackground(); });
    }
    if (auto* updater = ctx.findService<Updater>())
        updater->addBusyCheck([&service] { return service.thinking(); });
    if (setup.locateEngines) {
        QObject::connect(&service.catalog(), &EngineCatalog::changed, &service,
                         [&service, &ctx] { service.catalog().adaptModels(ctx.settings()); });
        service.catalog().locate();
    }
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "Agent", &service);
    return service;
}

} // namespace hello::agent

namespace hello {

void registerAgent(ApplicationContext& ctx) {
    // Captures et images collées d'une session précédente.
    agent::cleanUpAttachments();
    std::unique_ptr<agent::Notifier> notifier;
    if (auto* notifications = ctx.findService<Notifications>())
        notifier = std::make_unique<agent::SystemNotifier>(*notifications);
    agent::registerAgentWith(ctx, agent::AgentSetup{std::make_unique<agent::CoreDesktop>(
                                                        ctx.service<DesktopActions>(), ctx.launcher()),
                                                    std::move(notifier), true});
}

} // namespace hello
