#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QTimer>
#include <array>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "agent/context.hpp"

namespace hello {
class Settings;
}

namespace hello::agent {

// Fournisseurs d'IA (engines.py) : Hermes, Claude Code ou Codex, des outils en ligne de commande déjà
// connectés à leur compte. Chaque niveau (1 Fast, 2 Recherche & Action, 3 Code) a son fournisseur, son modèle
// et son raisonnement (et, pour Hermes, son compte).
inline const QStringList ENGINES{QStringLiteral("hermes"), QStringLiteral("claude"), QStringLiteral("codex")};
// Outils de Hermes au niveau 2. Pas de computer_use : lancé depuis Hello, personne n'est là pour approuver.
inline constexpr auto HERMES_WORK_TOOLS = "web,file,terminal,vision,browser,memory";

QString engineTitle(const QString& engine);
QString installCommand(const QString& engine);

struct ModelChoice {
    QString id;
    QString name;
};

// Réglages d'un niveau : (fournisseur, compte, modèle, raisonnement).
struct LevelKeys {
    QString engine, provider, model, reasoning;
};
LevelKeys levelKeys(int level);

// Comptes Hermes connectés et modèles connus (compte, modèle).
struct HermesAccounts {
    QStringList providers;
    std::vector<std::pair<QString, QString>> models;
};

// Emplacements des fournisseurs, comptes et modèles connus (agent.py:Hermes et engines.py:EngineStatus).
class EngineCatalog : public QObject {
    Q_OBJECT

signals:
    void changed();

public:
    explicit EngineCatalog(QObject* parent = nullptr);
    ~EngineCatalog() override;

    // Cherche les binaires dans le PATH du shell de connexion et relit les comptes, sans bloquer.
    void locate();

    std::optional<QString> binary(const QString& engine) const;
    bool installed(const QString& engine) const { return binary(engine).has_value(); }
    void setBinary(const QString& engine, std::optional<QString> path);
    // PATH donné aux fournisseurs : celui du shell de connexion, sinon celui de Hello plus ~/.local/bin.
    QString userPath() const;

    const HermesAccounts& hermes() const { return m_hermes; }
    void setHermesAccounts(HermesAccounts accounts);
    void setCodexModels(std::vector<ModelChoice> models) { m_codexModels = std::move(models); }

    std::vector<ModelChoice> models(const QString& engine) const;
    QString modelName(const QString& engine, const QString& modelId) const;

    // Les réglages par défaut visent ChatGPT (Luna) et Anthropic (Sonnet) : si le compte n'est pas connecté,
    // bascule sur un modèle d'un compte qui l'est (agent.py:Hermes.adapt_models).
    void adaptModels(Settings& settings) const;

    static HermesAccounts loadHermesAccounts(const QString& hermesHome);
    static std::optional<QString> configuredProvider(const QString& configPath);
    static std::vector<ModelChoice> codexModelList(const QString& home);
    static QString hermesProviderName(const QString& provider);
    static QString hermesLabel(const QString& provider, const QString& model);
    static QStringList hermesModelArgs(const QString& provider, const QString& model);

private:
    void located(const QString& shellPath);

    std::map<QString, std::optional<QString>> m_binaries;
    QStringList m_path;
    HermesAccounts m_hermes;
    std::vector<ModelChoice> m_codexModels;
    QProcess m_shell;
    QTimer m_shellTimeout;
};

// Réglage d'un niveau : fournisseur, compte (Hermes seulement), modèle, raisonnement.
struct LevelConfig {
    LevelConfig(const QString& engineId, QString providerId, QString modelId, QString effort);
    static LevelConfig of(int level, const Settings& settings);

    QString engine, provider, model, reasoning;

    QString title() const { return engineTitle(engine); }
    QString label(const EngineCatalog& catalog) const;
    QStringList modelArgs() const;
    // Niveau 1 : classement sans aucun outil. Codex répond en JSON (streamsRouter), les autres en texte.
    QStringList routerArgs(const QString& prompt) const;
    bool streamsRouter() const { return engine == QLatin1String("codex"); }
    // Niveau 2 : web et actions sur l'ordinateur, en flux d'événements.
    QStringList workArgs(const QString& prompt, const Context& context, const QString& workdir) const;
    // Hermes borne lui-même sa durée ; pour les autres, Hello arrête le processus.
    bool needsTimeout() const { return engine != QLatin1String("hermes"); }
    // Niveau 3 : session interactive dans le terminal, amorcée avec le prompt.
    QString terminalCommand(const QString& prompt) const;
    QString resumeCommand(const QString& sessionId) const;
};

// Change le fournisseur du niveau et reprend le réglage proposé pour lui.
void setEngine(Settings& settings, int level, const QString& engine);
// Nom de l'assistant : celui du fournisseur s'il est le même partout, sinon « l'IA » / « L'IA » / « IA ».
std::array<QString, 3> assistant(const Settings& settings);

// shlex.quote.
QString shellQuote(QStringView s);
// `./code`, `code`, `~/code` → /home/…/code (shell.py:expand).
QString expandPath(const QString& raw);

} // namespace hello::agent
