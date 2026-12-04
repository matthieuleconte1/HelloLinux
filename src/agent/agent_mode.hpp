#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <functional>
#include <memory>
#include <vector>

#include "agent/agent_run.hpp"
#include "agent/chat_store.hpp"
#include "agent/confirm.hpp"
#include "agent/context.hpp"
#include "agent/engines.hpp"
#include "core/registries.hpp"

namespace hello {
class ApplicationContext;
class LauncherModel;
class Settings;
} // namespace hello

namespace hello::agent {

// Notification de fin quand Hello est masqué. Remplaçable (tests, service de notifications de la tâche 2).
class Notifier {
public:
    virtual ~Notifier() = default;
    // `activated` : clic sur la notification.
    virtual void notify(const QString& title, const QString& body, std::function<void()> activated) = 0;
};

class AgentService;
class ChatsMode;

// Mode « agent » : la réponse de l'IA, et « / » pour ses commandes dans le champ de question de suite.
class AgentMode : public Mode {
    Q_OBJECT

public:
    explicit AgentMode(AgentService& service, QObject* parent = nullptr);

    QString id() const override { return QStringLiteral("agent"); }
    QString title() const override;
    QString icon() const override { return QStringLiteral("hello-sparkle-symbolic"); }
    QString placeholder() const override { return QStringLiteral("Poser une autre question…"); }
    std::vector<Item> items(const QString& query) override;
    QUrl view() const override;
    bool handleActivate(const QString& kind) override;
    void onLeave() override;
    std::optional<QVariantList> actions() const override;

private:
    AgentService& m_service;
};

// L'agent : demandes en cours, pièces jointes, conversations, commandes « / » (model.py,
// agent_items…drop_files). Publié pour QML sous le nom « Agent » (vue de la réponse, pièces jointes de la
// racine).
class AgentService : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(QVariantList attachments READ attachmentList NOTIFY attachmentsChanged)
    Q_PROPERTY(bool thinking READ thinking NOTIFY runChanged)
    Q_PROPERTY(QString phase READ phase NOTIFY runChanged)
    Q_PROPERTY(QString request READ request NOTIFY runChanged)
    Q_PROPERTY(bool showRequest READ showRequest NOTIFY runChanged)
    Q_PROPERTY(QString levelText READ levelText NOTIFY runChanged)
    Q_PROPERTY(QString levelIcon READ levelIcon NOTIFY runChanged)
    Q_PROPERTY(QString levelTint READ levelTint NOTIFY runChanged)
    Q_PROPERTY(QString statusIcon READ statusIcon NOTIFY runChanged)
    Q_PROPERTY(QString statusTint READ statusTint NOTIFY runChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY runChanged)
    Q_PROPERTY(QStringList steps READ steps NOTIFY runChanged)
    Q_PROPERTY(QString hiddenSteps READ hiddenSteps NOTIFY runChanged)
    Q_PROPERTY(QString text READ text NOTIFY runChanged)
    Q_PROPERTY(bool plainText READ plainText NOTIFY runChanged)
    Q_PROPERTY(bool monospaceText READ monospaceText NOTIFY runChanged)
    Q_PROPERTY(QString details READ details NOTIFY runChanged)
    Q_PROPERTY(QString elapsed READ elapsed NOTIFY elapsedChanged)
    Q_PROPERTY(QVariantList earlier READ earlier NOTIFY runChanged)
    Q_PROPERTY(QVariantList runAttachments READ runAttachments NOTIFY runChanged)

public:
    Q_INVOKABLE void detach(int index);
    Q_INVOKABLE void pickFiles();
    Q_INVOKABLE void capture();
    // Fichiers glissés sur le panneau (URL file://).
    Q_INVOKABLE bool dropUrls(const QList<QUrl>& urls);
    Q_INVOKABLE void copyText(const QString& text);
    Q_INVOKABLE void openLink(const QString& url);
    // assistant() : 0 « l'IA », 1 « L'IA », 2 « IA » (ou le nom du fournisseur s'il est le même partout).
    Q_INVOKABLE QString assistantName(int form = 0) const;

signals:
    void availableChanged();
    void attachmentsChanged();
    void runChanged();
    void elapsedChanged();

public:
    AgentService(Settings& settings, LauncherModel& launcher, std::unique_ptr<AgentDesktop> desktop,
                 std::unique_ptr<Notifier> notifier, QString chatsPath, QObject* parent = nullptr);
    ~AgentService() override;

    // L'agent est utilisable dès qu'un des fournisseurs est installé (et l'agent activé).
    bool available() const;

    EngineCatalog& catalog() { return m_catalog; }
    ChatStore& chats() { return m_chats; }
    AgentRun* run() const { return m_run; }
    AgentDeps& deps() { return m_deps; }
    const std::vector<Attachment>& attachments() const { return m_attachments; }
    void registerModes(Registries& registries);

    // Racine : « ? » Auto, « ?? » Recherche & Action, « ??? » Code ; avec des pièces jointes, l'analyse.
    std::vector<Item> agentItems(const QString& q, bool explicitMarks);
    std::vector<Item> slashItems(const QString& text);
    std::vector<Item> chatItems(const QString& query);
    Item chatItem(const std::shared_ptr<Conversation>& conversation,
                  std::optional<QString> section = std::nullopt);

    void startAgent(const QString& request, int level);
    void openConversation(const std::shared_ptr<Conversation>& conversation);
    void followUp(const QString& text, int level);
    void ask(const QString& request, int level);
    void newConversation(const QString& request);
    void retryLast();
    void continueLastInTerminal();
    void copyLastAnswer();
    void deleteCurrentConversation();
    void openHermesMemory();

    void attach(std::vector<Attachment> fresh);
    bool dropFiles(const QStringList& paths);

    // Touches du panneau : Échap en deux temps, Retour arrière, Ctrl O / Ctrl ⇧ S / Ctrl V à la racine.
    bool filterKey(int key, Qt::KeyboardModifiers modifiers, bool repeat);
    // ↵ / Ctrl ↵ / Alt ↵ dans la vue de la réponse.
    bool activate(const QString& kind);
    std::optional<QVariantList> actions() const;
    // Quitte la vue de la réponse (arrête l'IA en cours).
    void leave();
    // Appelé par AgentMode::onLeave() lorsque LauncherModel quitte le mode « agent ».
    void onModeLeave();
    // Visibilité du panneau (pilotée par WindowController ou par requestHide/requestShow).
    void setPresented(bool presented);
    // Ouvre les réglages directement sur une section (ex. « agent » pour /model).
    void setSettingsOpener(std::function<void(const QString& section)> opener);
    bool unseenResult() const { return m_unseenResult; }
    // L'IA travaille ou a fini sans qu'on ait revu sa réponse : rouvrir Hello y revient.
    bool inBackground() const;

    // Propriétés de la vue.
    QVariantList attachmentList() const;
    bool thinking() const { return m_run && m_run->isThinking(); }
    QString phase() const { return m_run ? m_run->phaseName() : QString(); }
    QString request() const { return m_run ? m_run->request() : QString(); }
    bool showRequest() const { return m_run && (!m_run->isThinking() || !m_run->earlier().empty()); }
    QString levelText() const;
    QString levelIcon() const;
    QString levelTint() const;
    QString statusIcon() const;
    QString statusTint() const;
    QString statusText() const;
    QStringList steps() const;
    QString hiddenSteps() const;
    QString text() const { return m_run ? m_run->text() : QString(); }
    bool plainText() const;
    bool monospaceText() const;
    QString details() const;
    QString elapsed() const;
    QVariantList earlier() const;
    QVariantList runAttachments() const;

private:
    void attachRun(AgentRun* run);
    void detachRun(bool cancelRunning);
    void runFinished(AgentRun* run);
    void escape();
    void runSlash(const QString& name, const QString& args);
    void enterAgentMode();
    void stepAside(std::function<void(std::function<void(std::vector<Attachment>)>)> work);
    std::shared_ptr<Conversation> currentConversation() const;
    bool inAgentMode() const;
    void refreshItems();

    Settings& m_settings;
    LauncherModel& m_launcher;
    std::unique_ptr<AgentDesktop> m_desktop;
    std::unique_ptr<Notifier> m_notifier;
    EngineCatalog m_catalog;
    ChatStore m_chats;
    AgentDeps m_deps;
    QPointer<AgentRun> m_run;
    std::vector<Attachment> m_attachments;
    EscapeConfirmation m_escape;
    QTimer m_elapsedTimer;
    QTimer m_hideTimer;
    // Hello est affiché (une fin pendant qu'il est masqué déclenche une notification).
    bool m_presented = true;
    // L'IA a fini pendant que Hello était masqué : la prochaine ouverture montre sa réponse.
    bool m_unseenResult = false;
    QPointer<AgentMode> m_mode;
    QPointer<ChatsMode> m_chatsMode;
    AgentRun::Phase m_shownPhase = AgentRun::Phase::Thinking;
    // Parent des demandes : détruites avant les dépendances qu'elles utilisent.
    QObject m_runOwner;
    std::function<void(const QString& section)> m_settingsOpener;
};

struct AgentSetup {
    std::unique_ptr<AgentDesktop> desktop;
    std::unique_ptr<Notifier> notifier;
    // Localiser Hermes, Claude Code et Codex (shell de connexion) ; faux dans les tests.
    bool locateEngines = true;
};

// Enregistre le service, les modes « agent » et « chats » et les sources de la racine.
AgentService& registerAgentWith(ApplicationContext& ctx, AgentSetup setup);

} // namespace hello::agent

namespace hello {
void registerAgent(ApplicationContext& ctx);
}
