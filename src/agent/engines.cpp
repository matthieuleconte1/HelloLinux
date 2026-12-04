#include "agent/engines.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <algorithm>
#include <ranges>

#include "core/settings.hpp"

namespace hello::agent {

namespace {

constexpr int LOCATE_TIMEOUT_MS = 5000;

struct LevelDefaults {
    const char* provider;
    const char* model;
    const char* reasoning;
};

// Réglage proposé quand on choisit un fournisseur pour un niveau : (compte Hermes, modèle, raisonnement).
LevelDefaults levelDefaults(const QString& engine, int level) {
    if (engine == u"claude") {
        static constexpr auto CLAUDE =
            std::to_array<LevelDefaults>({{"", "haiku", "low"}, {"", "sonnet", "medium"}, {"", "opus", ""}});
        return CLAUDE.at(level - 1);
    }
    if (engine == u"codex") {
        static constexpr auto CODEX = std::to_array<LevelDefaults>(
            {{"", "gpt-6-luna", "low"}, {"", "gpt-6.1-sol", "medium"}, {"", "", ""}});
        return CODEX.at(level - 1);
    }
    static constexpr auto HERMES = std::to_array<LevelDefaults>(
        {{"openai-codex", "gpt-6-luna", "low"}, {"anthropic", "claude-sonnet-5-5", "medium"}, {"", "", ""}});
    return HERMES.at(level - 1);
}

const QStringList PROVIDER_ORDER{QStringLiteral("openai-codex"), QStringLiteral("anthropic"),
                                 QStringLiteral("copilot"), QStringLiteral("nous"),
                                 QStringLiteral("openrouter")};
const QStringList QUICK_PREFERENCES{QStringLiteral("gpt-6-luna"), QStringLiteral("claude-haiku-4-5-20251001"),
                                    QStringLiteral("gpt-5.4-mini"), QStringLiteral("claude-haiku-4.5"),
                                    QStringLiteral("gpt-5-mini")};
const QStringList RESEARCH_PREFERENCES{QStringLiteral("claude-sonnet-5-5"), QStringLiteral("gpt-6.1-sol"),
                                       QStringLiteral("claude-sonnet-5"), QStringLiteral("gpt-5.4")};

std::optional<QJsonDocument> readJson(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &error);
    if (error.error != QJsonParseError::NoError) return std::nullopt;
    return doc;
}

bool executable(const QString& path) {
    const QFileInfo info(path);
    return path.startsWith(u'/') && info.isFile() && info.isExecutable();
}

QString setting(const Settings& settings, const QString& key) {
    return settings.value(key).toString();
}

} // namespace

QString engineTitle(const QString& engine) {
    if (engine == u"claude") return QStringLiteral("Claude Code");
    if (engine == u"codex") return QStringLiteral("Codex");
    return QStringLiteral("Hermes");
}

QString installCommand(const QString& engine) {
    if (engine == u"claude") return QStringLiteral("curl -fsSL https://claude.ai/install.sh | bash");
    if (engine == u"codex") return QStringLiteral("npm install -g @openai/codex");
    return QStringLiteral("curl -fsSL https://hermes-agent.nousresearch.com/install.sh | bash");
}

LevelKeys levelKeys(int level) {
    if (level == 1)
        return {QStringLiteral("agentRouterEngine"), QStringLiteral("agentRouterProvider"),
                QStringLiteral("agentRouterModel"), QStringLiteral("agentRouterReasoning")};
    if (level == 2)
        return {QStringLiteral("agentResearchEngine"), QStringLiteral("agentResearchProvider"),
                QStringLiteral("agentResearchModel"), QStringLiteral("agentResearchReasoning")};
    return {QStringLiteral("agentDefaultEngine"), QStringLiteral("agentDefaultProvider"),
            QStringLiteral("agentDefaultModel"), QStringLiteral("agentDefaultReasoning")};
}

// MARK: - Catalogue

EngineCatalog::EngineCatalog(QObject* parent) : QObject(parent) {
    m_path = qEnvironmentVariable("PATH", QStringLiteral("/usr/bin:/bin")).split(u':', Qt::SkipEmptyParts);
    m_path.append(QDir::homePath() + QStringLiteral("/.local/bin"));
    m_shellTimeout.setSingleShot(true);
    m_shellTimeout.setInterval(LOCATE_TIMEOUT_MS);
    connect(&m_shellTimeout, &QTimer::timeout, this, [this] {
        if (m_shell.state() == QProcess::NotRunning) return;
        m_shell.kill();
        m_shell.waitForFinished(500);
        located({});
    });
    connect(&m_shell, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_shellTimeout.stop();
        const QString out = QString::fromUtf8(m_shell.readAllStandardOutput()).trimmed();
        const QString line = out.section(u'\n', -1);
        located(code == 0 && status == QProcess::NormalExit && line.contains(u'/') ? line : QString());
    });
    connect(&m_shell, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_shellTimeout.stop();
            located({});
        }
    });
}

EngineCatalog::~EngineCatalog() {
    m_shellTimeout.stop();
    m_shell.disconnect(this);
    if (m_shell.state() != QProcess::NotRunning) {
        m_shell.kill();
        m_shell.waitForFinished(1000);
    }
}

void EngineCatalog::locate() {
    if (m_shell.state() != QProcess::NotRunning) return;
    QString sh = qEnvironmentVariable("SHELL");
    if (sh.isEmpty()) sh = QStringLiteral("/bin/bash");
    m_shell.setStandardInputFile(QProcess::nullDevice());
    m_shellTimeout.start();
    m_shell.start(sh,
                  {QStringLiteral("-l"), QStringLiteral("-c"), QStringLiteral("printf \"%s\" \"$PATH\"")});
}

void EngineCatalog::located(const QString& shellPath) {
    if (!shellPath.isEmpty()) m_path = shellPath.split(u':', Qt::SkipEmptyParts);
    const QString home = QDir::homePath();
    const std::map<QString, QStringList> places{
        {QStringLiteral("hermes"),
         {home + QStringLiteral("/.local/bin/hermes"), QStringLiteral("/usr/local/bin/hermes"),
          QStringLiteral("/usr/bin/hermes")}},
        {QStringLiteral("claude"),
         {home + QStringLiteral("/.local/bin/claude"), QStringLiteral("/usr/bin/claude"),
          QStringLiteral("/usr/local/bin/claude"), home + QStringLiteral("/.claude/local/claude")}},
        {QStringLiteral("codex"),
         {home + QStringLiteral("/.local/bin/codex"), QStringLiteral("/usr/bin/codex"),
          QStringLiteral("/usr/local/bin/codex")}},
    };
    for (const auto& [engine, candidates] : places) {
        QStringList all;
        all.reserve(m_path.size() + candidates.size());
        for (const QString& dir : std::as_const(m_path))
            all.append(dir + u'/' + engine);
        all.append(candidates);
        const auto found = std::ranges::find_if(all, executable);
        m_binaries[engine] = found == all.end() ? std::nullopt : std::optional<QString>(*found);
    }
    const bool hermes = installed(QStringLiteral("hermes"));
    m_hermes = hermes ? loadHermesAccounts(home + QStringLiteral("/.hermes")) : HermesAccounts{};
    m_codexModels = codexModelList(home);
    emit changed();
}

std::optional<QString> EngineCatalog::binary(const QString& engine) const {
    const auto it = m_binaries.find(engine);
    return it == m_binaries.end() ? std::nullopt : it->second;
}

void EngineCatalog::setBinary(const QString& engine, std::optional<QString> path) {
    m_binaries[engine] = std::move(path);
    emit changed();
}

QString EngineCatalog::userPath() const {
    return m_path.join(u':');
}

void EngineCatalog::setHermesAccounts(HermesAccounts accounts) {
    m_hermes = std::move(accounts);
    emit changed();
}

std::vector<ModelChoice> EngineCatalog::models(const QString& engine) const {
    if (engine == u"hermes") {
        std::vector<ModelChoice> out;
        out.reserve(m_hermes.models.size());
        for (const auto& [provider, model] : m_hermes.models)
            out.push_back({model, model});
        return out;
    }
    if (engine == u"claude")
        return {{QStringLiteral("opus"), QStringLiteral("Opus 5.5")},
                {QStringLiteral("sonnet"), QStringLiteral("Sonnet 5.5")},
                {QStringLiteral("haiku"), QStringLiteral("Haiku 5.5")},
                {QStringLiteral("fable"), QStringLiteral("Fable 5.1")}};
    return m_codexModels;
}

QString EngineCatalog::modelName(const QString& engine, const QString& modelId) const {
    for (const ModelChoice& m : models(engine))
        if (m.id == modelId) return m.name;
    return modelId;
}

void EngineCatalog::adaptModels(Settings& settings) const {
    const QStringList& providers = m_hermes.providers;
    if (providers.isEmpty()) return;
    const auto pick = [this](const QStringList& preferences) -> std::pair<QString, QString> {
        for (const QString& name : preferences)
            for (const auto& [provider, model] : m_hermes.models)
                if (model == name) return {provider, model};
        return {};
    };
    const auto isHermes = [&settings](int level) {
        return LevelConfig::of(level, settings).engine == u"hermes";
    };
    const auto apply = [&settings](int level, const std::pair<QString, QString>& choice) {
        const LevelKeys keys = levelKeys(level);
        settings.setValue(keys.provider, choice.first);
        settings.setValue(keys.model, choice.second);
    };
    const auto stale = [&](int level, bool byModel) {
        const LevelKeys keys = levelKeys(level);
        const QString guard = setting(settings, byModel ? keys.model : keys.provider);
        return isHermes(level) && !guard.isEmpty() && !providers.contains(setting(settings, keys.provider));
    };
    if (stale(1, true)) apply(1, pick(QUICK_PREFERENCES));
    if (stale(2, true)) apply(2, pick(RESEARCH_PREFERENCES));
    if (stale(3, false)) apply(3, {});
}

HermesAccounts EngineCatalog::loadHermesAccounts(const QString& hermesHome) {
    HermesAccounts accounts;
    if (const auto auth = readJson(hermesHome + QStringLiteral("/auth.json")); auth && auth->isObject()) {
        for (const char* key : {"providers", "credential_pool"}) {
            const QJsonObject group = auth->object().value(QLatin1String(key)).toObject();
            for (const QString& name : group.keys())
                if (!accounts.providers.contains(name)) accounts.providers.append(name);
        }
    }
    if (const auto configured = configuredProvider(hermesHome + QStringLiteral("/config.yaml"));
        configured && !accounts.providers.contains(*configured))
        accounts.providers.append(*configured);
    const auto rank = [](const QString& p) {
        const qsizetype i = PROVIDER_ORDER.indexOf(p);
        return i < 0 ? qsizetype{99} : i;
    };
    std::ranges::stable_sort(accounts.providers, std::less{}, rank);
    if (const auto cache = readJson(hermesHome + QStringLiteral("/provider_models_cache.json"));
        cache && cache->isObject()) {
        for (const QString& p : std::as_const(accounts.providers)) {
            const QJsonArray models =
                cache->object().value(p).toObject().value(QStringLiteral("models")).toArray();
            for (const QJsonValue& m : models)
                if (m.isString()) accounts.models.emplace_back(p, m.toString());
        }
    }
    return accounts;
}

std::optional<QString> EngineCatalog::configuredProvider(const QString& configPath) {
    QFile f(configPath);
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    bool inModel = false;
    const QStringList lines = QString::fromUtf8(f.readAll()).split(u'\n');
    for (const QString& line : lines) {
        if (!line.startsWith(u' ') && !line.startsWith(u'\t'))
            inModel = line.startsWith(QLatin1String("model:"));
        const QString trimmed = line.trimmed();
        if (inModel && trimmed.startsWith(QLatin1String("provider:"))) {
            QString value = trimmed.mid(9);
            static const QString STRIP = QStringLiteral(" \"'");
            while (!value.isEmpty() && STRIP.contains(value.front()))
                value.remove(0, 1);
            while (!value.isEmpty() && STRIP.contains(value.back()))
                value.chop(1);
            return value.isEmpty() ? std::nullopt : std::optional<QString>(value);
        }
    }
    return std::nullopt;
}

std::vector<ModelChoice> EngineCatalog::codexModelList(const QString& home) {
    const auto cache = readJson(home + QStringLiteral("/.codex/models_cache.json"));
    if (!cache || !cache->isObject()) return {};
    std::vector<ModelChoice> out;
    for (const QJsonValue& v : cache->object().value(QStringLiteral("models")).toArray()) {
        const QJsonObject m = v.toObject();
        const QString slug = m.value(QStringLiteral("slug")).toString();
        if (!v.isObject() || slug.isEmpty() || m.value(QStringLiteral("visibility")).toString() == u"hide")
            continue;
        const QString name = m.value(QStringLiteral("display_name")).toString();
        out.push_back({slug, name.isEmpty() ? slug : name});
    }
    return out;
}

QString EngineCatalog::hermesProviderName(const QString& provider) {
    if (provider == u"openai-codex") return QStringLiteral("OpenAI (ChatGPT)");
    if (provider == u"anthropic") return QStringLiteral("Anthropic");
    if (provider == u"copilot") return QStringLiteral("GitHub Copilot");
    if (provider == u"nous") return QStringLiteral("Nous");
    if (provider == u"openrouter") return QStringLiteral("OpenRouter");
    return provider;
}

QString EngineCatalog::hermesLabel(const QString& provider, const QString& model) {
    if (model.isEmpty()) return QStringLiteral("modèle par défaut de Hermes");
    return provider.isEmpty() ? model : QStringLiteral("%1 (%2)").arg(model, hermesProviderName(provider));
}

QStringList EngineCatalog::hermesModelArgs(const QString& provider, const QString& model) {
    QStringList args;
    if (!model.isEmpty()) args << QStringLiteral("-m") << model;
    if (!provider.isEmpty()) args << QStringLiteral("--provider") << provider;
    return args;
}

// MARK: - Niveaux

LevelConfig::LevelConfig(const QString& engineId, QString providerId, QString modelId, QString effort)
    : engine(ENGINES.contains(engineId) ? engineId : QStringLiteral("hermes")),
      provider(std::move(providerId)), model(std::move(modelId)), reasoning(std::move(effort)) {}

LevelConfig LevelConfig::of(int level, const Settings& settings) {
    const LevelKeys keys = levelKeys(level);
    return {setting(settings, keys.engine), setting(settings, keys.provider), setting(settings, keys.model),
            setting(settings, keys.reasoning)};
}

QString LevelConfig::label(const EngineCatalog& catalog) const {
    if (engine == u"hermes") return EngineCatalog::hermesLabel(provider, model);
    return (model.isEmpty() ? QStringLiteral("modèle par défaut") : catalog.modelName(engine, model)) +
           QStringLiteral(" · ") + title();
}

QStringList LevelConfig::modelArgs() const {
    QStringList args;
    if (engine == u"hermes") {
        args = EngineCatalog::hermesModelArgs(provider, model);
        if (!reasoning.isEmpty()) args << QStringLiteral("--reasoning") << reasoning;
    } else if (engine == u"claude") {
        if (!model.isEmpty()) args << QStringLiteral("--model") << model;
        if (!reasoning.isEmpty()) args << QStringLiteral("--effort") << reasoning;
    } else {
        if (!model.isEmpty()) args << QStringLiteral("-m") << model;
        if (!reasoning.isEmpty())
            args << QStringLiteral("-c") << QStringLiteral("model_reasoning_effort=\"%1\"").arg(reasoning);
    }
    return args;
}

QStringList LevelConfig::routerArgs(const QString& prompt) const {
    if (engine == u"hermes") return QStringList{"-z", prompt, "-t", "todo"} + modelArgs();
    if (engine == u"claude")
        return QStringList{"-p",      prompt, "--output-format",         "text",
                           "--tools", "",     "--no-session-persistence"} +
               modelArgs();
    return QStringList{"exec", prompt, "--json", "--skip-git-repo-check", "--ephemeral", "-s", "read-only"} +
           modelArgs();
}

QStringList LevelConfig::workArgs(const QString& prompt, const Context& context,
                                  const QString& workdir) const {
    if (engine == u"hermes") {
        QStringList args{"chat",
                         "-q",
                         prompt,
                         "--format",
                         "stream-json",
                         "--max-turns",
                         "30",
                         "--run-budget",
                         "300",
                         "-t",
                         QString::fromLatin1(HERMES_WORK_TOOLS)};
        if (const auto image = context.firstImage()) args << QStringLiteral("--image") << image->path;
        return args + modelArgs();
    }
    if (engine == u"claude")
        // Outils permis d'office, rien d'autre (dontAsk refuse ce qui demanderait une confirmation).
        return QStringList{"-p",
                           prompt,
                           "--output-format",
                           "stream-json",
                           "--verbose",
                           "--include-partial-messages",
                           "--allowedTools",
                           "Bash,Read,Glob,Grep,WebSearch,WebFetch,TodoWrite",
                           "--disallowedTools",
                           "Bash(rm *),Bash(sudo *),Bash(git push *),Bash(dd *),Bash(mkfs *)",
                           "--permission-mode",
                           "dontAsk"} +
               modelArgs();
    // Bac à sable : écriture dans le dossier de travail, réseau ouvert ; recherche web native.
    QStringList args{"--search",
                     "exec",
                     prompt,
                     "--json",
                     "--skip-git-repo-check",
                     "-s",
                     "workspace-write",
                     "-c",
                     "sandbox_workspace_write.network_access=true",
                     "-C",
                     workdir};
    args += modelArgs();
    QStringList images;
    for (const Attachment& a : context.attachments())
        if (a.isImage()) images.append(a.path);
    if (!images.isEmpty()) args << QStringLiteral("-i") << images;
    return args;
}

QString LevelConfig::terminalCommand(const QString& prompt) const {
    QStringList parts;
    if (engine == u"hermes")
        parts << QStringLiteral("hermes chat -q");
    else
        parts << engine;
    parts << shellQuote(prompt);
    for (const QString& a : modelArgs())
        parts << shellQuote(a);
    return parts.join(u' ');
}

QString LevelConfig::resumeCommand(const QString& sessionId) const {
    if (engine == u"hermes") {
        QStringList parts{QStringLiteral("hermes chat --resume"), shellQuote(sessionId)};
        for (const QString& a : EngineCatalog::hermesModelArgs(provider, model))
            parts << shellQuote(a);
        return parts.join(u' ');
    }
    if (engine == u"claude") return QStringLiteral("claude --resume ") + shellQuote(sessionId);
    return QStringLiteral("codex resume ") + shellQuote(sessionId);
}

void setEngine(Settings& settings, int level, const QString& engine) {
    const LevelKeys keys = levelKeys(level);
    const LevelDefaults d = levelDefaults(engine, level);
    settings.setValue(keys.engine, engine);
    settings.setValue(keys.provider, QString::fromUtf8(d.provider));
    settings.setValue(keys.model, QString::fromUtf8(d.model));
    settings.setValue(keys.reasoning, QString::fromUtf8(d.reasoning));
}

std::array<QString, 3> assistant(const Settings& settings) {
    QSet<QString> engines;
    for (int level : {1, 2, 3})
        engines.insert(LevelConfig::of(level, settings).engine);
    if (engines.size() == 1) {
        const QString title = engineTitle(*engines.begin());
        return {title, title, title};
    }
    return {QStringLiteral("l'IA"), QStringLiteral("L'IA"), QStringLiteral("IA")};
}

QString shellQuote(QStringView s) {
    if (s.isEmpty()) return QStringLiteral("''");
    const bool safe = std::ranges::all_of(s, [](QChar c) {
        return (c.unicode() < 128 && c.isLetterOrNumber()) || QStringView(u"@%+=:,./-_").contains(c);
    });
    if (safe) return s.toString();
    QString out = s.toString();
    out.replace(u'\'', QStringLiteral("'\"'\"'"));
    return u'\'' + out + u'\'';
}

QString expandPath(const QString& raw) {
    QString s = raw.trimmed();
    if (s.size() >= 2 && (s.front() == u'"' || s.front() == u'\'') && s.back() == s.front())
        s = s.mid(1, s.size() - 2);
    s.replace(QStringLiteral("\\ "), QStringLiteral(" "));
    const QString home = QDir::homePath();
    if (s.isEmpty() || s == u"~") return home;
    if (s.startsWith(QLatin1String("~/")))
        s = home + s.mid(1);
    else if (!s.startsWith(u'/'))
        s = home + u'/' + s;
    return QDir::cleanPath(s);
}

} // namespace hello::agent
