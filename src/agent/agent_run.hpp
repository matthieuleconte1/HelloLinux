#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "agent/chat_store.hpp"
#include "agent/context.hpp"
#include "agent/event_parser.hpp"

namespace hello {
class Settings;
}

namespace hello::agent {

class EngineCatalog;
struct LevelConfig;

// Ce que l'agent demande au bureau : terminal, ouverture de fichiers, presse-papiers. Remplaçable (tests,
// service du bureau de la tâche 2).
class AgentDesktop {
public:
    virtual ~AgentDesktop() = default;
    // La commande dans le terminal choisi, dans `directory`, puis un shell reste ouvert.
    virtual void runInTerminal(const QString& command, const QString& directory) = 0;
    virtual QString terminalName() const = 0;
    virtual void openPath(const QString& path) = 0;
    virtual void copy(const QString& text) = 0;
    // Portails XDG (sélecteur de fichiers, capture) ; remplaçables dans les tests.
    virtual void pickFiles(const QString& title, std::function<void(std::vector<Attachment>)> done);
    virtual void captureScreen(std::function<void(std::vector<Attachment>)> done);
};

// Dépendances d'une demande, possédées par le service de l'agent.
struct AgentDeps {
    Settings& settings;
    EngineCatalog& catalog;
    ChatStore& chats;
    AgentDesktop& desktop;
};

// Choix du routeur (niveau 1) : il répond, passe au niveau 2 ou au niveau 3.
struct Route {
    enum Target { Answer, Work, Code } target;
    QString content;
};
Route parseRoute(const QString& text);

QString routerPrompt(const QString& request, const Context& context, const QString& strategy);
QString workPrompt(const QString& instruction, const Context& context);

// Niveaux : (titre, icône, teinte).
struct LevelInfo {
    QString title, icon, tint;
};
LevelInfo levelInfo(int level);
QString levelDetail(int level, const QString& terminalName);

// Une demande à l'IA (agent.py:AgentRun). Fermer Hello ne l'arrête pas.
class AgentRun : public QObject {
    Q_OBJECT

signals:
    void changed();
    // Une seule fois, quand la demande se termine (réponse, action faite, terminal ou échec).
    void finished();

public:
    enum class Phase { Thinking, Streaming, Done, Answer, Delegated, Failed };

    AgentRun(AgentDeps& deps, QString request, int level, std::vector<Attachment> attachments = {},
             std::shared_ptr<Conversation> conversation = nullptr, QObject* parent = nullptr);
    ~AgentRun() override;

    // Conversation rouverte depuis l'historique : son dernier échange, déjà terminé.
    static AgentRun* restoring(AgentDeps& deps, std::shared_ptr<Conversation> conversation, QObject* parent);

    void start();
    void cancel();
    // Reprend la session du niveau 2 dans le terminal, avec le fournisseur qui l'a menée.
    void continueInTerminal();
    // Réduit les délais de budget et d'escalade SIGKILL pour les tests unitaires.
    void setTimeoutsForTest(int budgetMs, int killAfterMs);

    const QString& request() const { return m_request; }
    int level() const { return m_level; }
    const QString& engine() const { return m_engine; }
    Phase phase() const { return m_phase; }
    QString phaseName() const;
    const QString& text() const { return m_text; }
    const QString& stage() const { return m_stage; }
    const QString& details() const { return m_details; }
    const QStringList& steps() const { return m_steps; }
    const std::optional<QString>& sessionId() const { return m_sessionId; }
    const std::shared_ptr<Conversation>& conversation() const { return m_conversation; }
    const std::vector<QJsonObject>& earlier() const { return m_earlier; }
    const std::vector<Attachment>& attachments() const { return m_context.attachments(); }
    bool isThinking() const { return m_phase == Phase::Thinking || m_phase == Phase::Streaming; }
    // Secondes écoulées depuis le début de la demande.
    double elapsed() const;
    QString modelLabel() const;

private:
    using Finish = std::function<void(const QString&)>;

    AgentRun(AgentDeps& deps, QObject* parent);
    void set(Phase phase, const QString& text = {});
    void record();
    std::optional<LevelConfig> config(int level);
    void classify();
    void route(const QString& text);
    void work(const QString& prompt);
    void send(const QString& prompt);
    void stream(const QStringList& args, bool showText, std::optional<int> budget, Finish finish);
    void launch(const QStringList& args, std::optional<int> budget, Finish then);
    void readLines();
    void processFinished(QProcess* process, int code, QProcess::ExitStatus status);

    AgentDeps& m_deps;
    QString m_request;
    int m_level = 1;
    QString m_engine;
    std::shared_ptr<Conversation> m_conversation;
    std::vector<QJsonObject> m_earlier;
    Context m_context;
    Phase m_phase = Phase::Thinking;
    QString m_text;
    QString m_stage = QStringLiteral("analyse ta demande");
    QString m_details;
    QStringList m_steps;
    std::optional<QString> m_sessionId;
    QElapsedTimer m_clock;
    bool m_finished = false;
    bool m_recorded = false;

    // Processus en cours.
    QPointer<QProcess> m_process;
    QTimer m_budget;
    bool m_cancelled = false;
    bool m_timedOut = false;
    std::optional<int> m_budgetOverrideMs;
    int m_killAfterMs = 3000;
    QByteArray m_pending;
    QByteArray m_collected;
    QByteArray m_errors;
    std::function<void(const QString&)> m_onLine;
    std::unique_ptr<EventParser> m_parser;
    QString m_streamed;
    bool m_showText = false;
    Finish m_finish;
    Finish m_then;
};

} // namespace hello::agent
