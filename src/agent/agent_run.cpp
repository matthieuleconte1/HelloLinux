#include "agent/agent_run.hpp"

#include <QFileInfo>
#include <QJsonArray>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <array>
#include <csignal>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

#include "agent/engines.hpp"
#include "core/settings.hpp"
#include "search/launch_env.hpp"

namespace hello::agent {

namespace {

constexpr int ROUTER_BUDGET_S = 90;
constexpr int WORK_BUDGET_S = 300;
constexpr int KILL_AFTER_MS = 3000;
constexpr int STDERR_TAIL = 4;

// Ce que Hello affiche des réponses : l'IA peut écrire des tableaux et des formules.
const QString FORMATTING = QStringLiteral(
    "Answers are rendered as Markdown: headings, lists, task lists, code blocks, GFM pipe tables (use them "
    "to "
    "compare things), and LaTeX math — inline with $…$, display on its own lines with $$…$$ (fractions, "
    "roots, sums, integrals, matrices, cases and aligned environments are supported).");

QString workdir(const Settings& settings) {
    return expandPath(settings.value(QStringLiteral("agentWorkdir")).toString());
}

bool kde() {
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QLatin1String("KDE"));
}

// Envoie `sig` à tout le groupe du processus enfant (tant que QProcess ne l'a pas encore récolté).
void signalProcessGroup(QProcess* process, int sig) {
    if (!process || process->state() == QProcess::NotRunning) return;
#ifdef Q_OS_UNIX
    const qint64 pid = process->processId();
    if (pid > 0 && ::kill(-static_cast<pid_t>(pid), sig) == 0) return;
#endif
    if (sig == SIGKILL)
        process->kill();
    else
        process->terminate();
}

void stopProcessGroup(QProcess* process, int killAfterMs) {
    if (!process || process->state() == QProcess::NotRunning) return;
    signalProcessGroup(process, SIGTERM);
    QPointer<QProcess> guard(process);
    QTimer::singleShot(killAfterMs, process, [guard] {
        if (guard && guard->state() != QProcess::NotRunning) signalProcessGroup(guard, SIGKILL);
    });
}

} // namespace

Route parseRoute(const QString& text) {
    static const auto TAGS = std::to_array<std::pair<const char*, Route::Target>>(
        {{"ANSWER:", Route::Answer}, {"WORK:", Route::Work}, {"CODE:", Route::Code}});
    qsizetype best = -1;
    const char* tag = nullptr;
    Route::Target target = Route::Answer;
    for (const auto& [name, t] : TAGS) {
        const qsizetype i = text.indexOf(QLatin1String(name));
        if (i >= 0 && (best < 0 || i < best)) {
            best = i;
            tag = name;
            target = t;
        }
    }
    if (!tag) return {Route::Answer, text};
    // Le modèle recopie parfois la fin de la consigne : « 51 — level 1, fast ».
    static const QRegularExpression HINT(
        QStringLiteral(R"(\s*[—–-]\s*level\s*\d(?:\s*[,:][^\n]{0,40})?\s*$)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    QString content = text.mid(best + static_cast<qsizetype>(qstrlen(tag)));
    content.remove(HINT);
    return {target, content.trimmed()};
}

QString routerPrompt(const QString& request, const Context& context, const QString& strategy) {
    QString forms;
    if (strategy == u"delegate") {
        forms = QStringLiteral("Reply exactly: CODE: <rewritten, precise, self-contained prompt for a coding "
                               "agent, in the user's "
                               "language, with useful context: paths, constraints, expected result>");
    } else {
        forms =
            QStringLiteral(
                "Decide the level of effort needed and reply with exactly one of these forms and nothing "
                "else:\nANSWER: <short answer in the user's language> — level 1, fast: a short answer you "
                "are "
                "sure of is enough (fact, definition, conversion, which command to use, a formula). ") +
            FORMATTING +
            QStringLiteral(
                "\nWORK: <the request rewritten as a precise, self-contained instruction in the user's "
                "language> — level 2, research and action: needs up-to-date information, web search, "
                "comparing "
                "sources or a thoughtful explanation, or any action on this computer (open, launch or "
                "control "
                "apps, change a setting, find, open or organize files, look at the screen or the "
                "attachments).\nCODE: <rewritten, precise, self-contained prompt for a coding agent, in the "
                "user's language, with useful context: paths, constraints, expected result> — level 3: "
                "writing "
                "or fixing code, building an app or a script, long multi-step work in a project.");
    }
    QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP");
    if (desktop.isEmpty()) desktop = QStringLiteral("Linux");
    return QStringLiteral("You are the fast router of Hello, a launcher on the user's Linux computer (%1). "
                          "Classify the user's request. You have no tools and must not try to do the task.\n")
               .arg(desktop) +
           forms + QStringLiteral("\n\n") + context.routerNote() + QStringLiteral("\n\nUser request: ") +
           request;
}

QString workPrompt(const QString& instruction, const Context& context) {
    const bool isKde = kde();
    const QString settingsTools =
        isKde ? QStringLiteral("`kwriteconfig6` / `kreadconfig6`, `plasma-apply-colorscheme`, `qdbus6` "
                               "(KWin, Plasma, Dolphin)")
              : QStringLiteral("`gsettings`, `gdbus call`");
    const QString screenshot =
        isKde
            ? QStringLiteral("`spectacle -b -n -f -o /tmp/hello-screen.png`")
            : QStringLiteral("`grim /tmp/hello-screen.png` (or `gnome-screenshot -f /tmp/hello-screen.png`)");
    return instruction + QStringLiteral("\n\n") + context.block() +
           QStringLiteral(
               "\n\nYou can both research and act.\nFor a question: research it carefully (use the web "
               "when useful) and answer in the user's language, structured and concise, with short "
               "sections or bullet points when it helps, and cite sources as markdown links. ") +
           FORMATTING +
           QStringLiteral("\nFor an action: do it now on this Linux computer, with as few tool calls as "
                          "possible. Ways to act, "
                          "in order of preference:\n1. Shell: `xdg-open` (files, folders, URLs), `gtk-launch "
                          "<app>.desktop` "
                          "to start an app, `fd` / `find` / `locate` to find files, `wl-copy` / `wl-paste`, "
                          "`notify-send`, "
                          "`playerctl` (media), `wpctl` / `pactl` (volume), `nmcli`, `brightnessctl`, "
                          "`systemctl --user`.\n"
                          "2. Desktop settings and apps over D-Bus: ") +
           settingsTools + QStringLiteral(".\n3. To see the screen: ") + screenshot +
           QStringLiteral(
               ", then vision_analyze.\nNever do anything destructive or irreversible (deleting or "
               "overwriting "
               "data, emptying the trash, sending messages or emails, payments, purchases, pushing code, "
               "changing "
               "passwords or security settings, sudo): prepare it (draft, open the right page or window) and "
               "leave "
               "the last step to the user.\nWhen you performed an action, finish with one line: DONE: <short "
               "summary in the user's language>");
}

LevelInfo levelInfo(int level) {
    if (level == 2)
        return {QStringLiteral("Recherche & Action"), QStringLiteral("hello-level-work-symbolic"),
                QStringLiteral("#33C7DE")};
    if (level == 3)
        return {QStringLiteral("Code"), QStringLiteral("hello-code-symbolic"), QStringLiteral("#C061CB")};
    return {QStringLiteral("Fast"), QStringLiteral("hello-fast-symbolic"), QStringLiteral("#F5C211")};
}

QString levelDetail(int level, const QString& terminalName) {
    if (level == 1) return QStringLiteral("Auto : répond ou choisit le niveau");
    if (level == 2) return QStringLiteral("Cherche sur le web, agit sur l'ordinateur, répond ici");
    return QStringLiteral("Session de code dans ") + terminalName;
}

// MARK: - AgentRun

AgentRun::AgentRun(AgentDeps& deps, QObject* parent) : QObject(parent), m_deps(deps) {
    m_budget.setSingleShot(true);
}

AgentRun::AgentRun(AgentDeps& deps, QString request, int level, std::vector<Attachment> attachments,
                   std::shared_ptr<Conversation> conversation, QObject* parent)
    : AgentRun(deps, parent) {
    m_request = std::move(request);
    m_level = level;
    m_engine = LevelConfig::of(level, deps.settings).engine;
    m_conversation = conversation ? std::move(conversation) : std::make_shared<Conversation>();
    m_earlier = m_conversation->turns;
    m_context = Context(std::move(attachments), m_conversation->transcript());
}

AgentRun::~AgentRun() {
    m_budget.stop();
    m_process = nullptr;
    for (QProcess* process : findChildren<QProcess*>()) {
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) {
            signalProcessGroup(process, SIGKILL);
            process->waitForFinished(1000);
        }
    }
}

void AgentRun::setTimeoutsForTest(int budgetMs, int killAfterMs) {
    m_budgetOverrideMs = budgetMs;
    m_killAfterMs = killAfterMs;
}

AgentRun* AgentRun::restoring(AgentDeps& deps, std::shared_ptr<Conversation> conversation, QObject* parent) {
    auto* run = new AgentRun(deps, parent);
    const QJsonObject last = conversation->turns.empty() ? QJsonObject() : conversation->turns.back();
    std::vector<Attachment> files;
    for (const QJsonValue& p : last.value(QStringLiteral("attachments")).toArray())
        if (QFileInfo::exists(p.toString())) files.push_back({p.toString()});
    run->m_request = last.value(QStringLiteral("request")).toString();
    const int level = last.value(QStringLiteral("level")).toInt();
    run->m_level = level >= 1 && level <= 3 ? level : 1;
    const QString engine = last.value(QStringLiteral("engine")).toString();
    run->m_engine = ENGINES.contains(engine) ? engine : QStringLiteral("hermes");
    if (!conversation->turns.empty())
        run->m_earlier.assign(conversation->turns.begin(), conversation->turns.end() - 1);
    run->m_conversation = std::move(conversation);
    run->m_context = Context(std::move(files));
    const QString kind = last.value(QStringLiteral("kind")).toString();
    run->m_phase = kind == u"done" ? Phase::Done : kind == u"code" ? Phase::Delegated : Phase::Answer;
    run->m_text = last.value(QStringLiteral("answer")).toString();
    run->m_stage.clear();
    for (const QJsonValue& s : last.value(QStringLiteral("steps")).toArray())
        run->m_steps.append(s.toString());
    if (const QString session = last.value(QStringLiteral("sessionID")).toString(); !session.isEmpty())
        run->m_sessionId = session;
    run->m_finished = run->m_recorded = true;
    return run;
}

QString AgentRun::phaseName() const {
    switch (m_phase) {
    case Phase::Thinking:
        return QStringLiteral("thinking");
    case Phase::Streaming:
        return QStringLiteral("streaming");
    case Phase::Done:
        return QStringLiteral("done");
    case Phase::Answer:
        return QStringLiteral("answer");
    case Phase::Delegated:
        return QStringLiteral("delegated");
    case Phase::Failed:
        return QStringLiteral("failed");
    }
    return {};
}

double AgentRun::elapsed() const {
    constexpr double MS = 1000.0;
    return m_clock.isValid() ? static_cast<double>(m_clock.elapsed()) / MS : 0.0;
}

QString AgentRun::modelLabel() const {
    return LevelConfig::of(m_level, m_deps.settings).label(m_deps.catalog);
}

void AgentRun::set(Phase phase, const QString& text) {
    m_phase = phase;
    m_text = text;
    if (!isThinking()) {
        m_budget.stop();
        record();
        if (!m_finished) {
            m_finished = true;
            emit finished();
        }
    }
    emit changed();
}

void AgentRun::record() {
    QString kind;
    if (m_phase == Phase::Answer)
        kind = QStringLiteral("answer");
    else if (m_phase == Phase::Done)
        kind = QStringLiteral("done");
    else if (m_phase == Phase::Delegated)
        kind = QStringLiteral("code");
    // Les échecs ne sont pas gardés.
    if (m_recorded || kind.isEmpty()) return;
    m_recorded = true;
    QStringList files;
    for (const Attachment& a : m_context.attachments())
        files.append(a.path);
    m_conversation->turns.push_back(
        newTurn(m_level, m_request, m_text, kind, m_steps, files, m_sessionId, m_engine));
    if (m_deps.settings.value(QStringLiteral("agentHistory")).toBool()) m_deps.chats.save(m_conversation);
}

std::optional<LevelConfig> AgentRun::config(int level) {
    LevelConfig config = LevelConfig::of(level, m_deps.settings);
    if (!m_deps.catalog.installed(config.engine)) {
        set(Phase::Failed,
            QStringLiteral("%1 n'est pas installé. Choisis un autre fournisseur dans Réglages › Agent, "
                           "ou installe-le : %2")
                .arg(config.title(), installCommand(config.engine)));
        return std::nullopt;
    }
    m_engine = config.engine;
    return config;
}

void AgentRun::start() {
    m_clock.start();
    if (m_level == 3) {
        send(m_request);
    } else if (m_level == 2) {
        work(m_request);
    } else {
        m_stage = QStringLiteral("choisit le niveau");
        if (m_deps.settings.value(QStringLiteral("agentStrategy")).toString() == u"act")
            work(m_request);
        else
            classify();
    }
}

// Niveau 1 — Fast / Auto

void AgentRun::classify() {
    const auto config = this->config(1);
    if (!config) return;
    const QStringList args = config->routerArgs(routerPrompt(
        m_request, m_context, m_deps.settings.value(QStringLiteral("agentStrategy")).toString()));
    const auto then = [this](const QString& text) { route(text); };
    if (config->streamsRouter())
        stream(args, false, ROUTER_BUDGET_S, then);
    else
        launch(args, config->needsTimeout() ? std::optional(ROUTER_BUDGET_S) : std::nullopt, then);
}

void AgentRun::route(const QString& text) {
    const Route r = parseRoute(text);
    switch (r.target) {
    case Route::Work:
        work(r.content);
        break;
    case Route::Code:
        m_level = 3;
        send(r.content);
        break;
    case Route::Answer:
        set(Phase::Answer, r.content);
        break;
    }
}

// Niveau 2 — Recherche & Action (réponse en direct dans Hello)

void AgentRun::work(const QString& prompt) {
    m_stage = QStringLiteral("s'en occupe");
    m_level = 2;
    m_clock.start();
    set(Phase::Thinking);
    const auto config = this->config(2);
    if (!config) return;
    const auto finish = [this](const QString& text) {
        // Une action se termine par « DONE: résumé » ; une recherche, par la réponse elle-même.
        const qsizetype idx = text.lastIndexOf(QLatin1String("DONE:"));
        if (idx >= 0) {
            m_details = text.left(idx).trimmed();
            set(Phase::Done, text.mid(idx + 5).trimmed());
        } else {
            set(Phase::Answer, text);
        }
    };
    stream(config->workArgs(workPrompt(prompt, m_context), m_context, workdir(m_deps.settings)), true,
           config->needsTimeout() ? std::optional(WORK_BUDGET_S) : std::nullopt, finish);
}

// Niveau 3 — Code (terminal)

void AgentRun::send(const QString& prompt) {
    const auto config = this->config(3);
    if (!config) return;
    m_deps.desktop.runInTerminal(config->terminalCommand(prompt + QStringLiteral("\n\n") + m_context.block()),
                                 workdir(m_deps.settings));
    set(Phase::Delegated, prompt);
}

void AgentRun::continueInTerminal() {
    if (!m_sessionId || !m_deps.catalog.installed(m_engine)) {
        send(m_request);
        return;
    }
    const LevelConfig work = LevelConfig::of(2, m_deps.settings);
    const LevelConfig config = work.engine == m_engine ? work : LevelConfig(m_engine, {}, {}, {});
    m_deps.desktop.runInTerminal(config.resumeCommand(*m_sessionId), workdir(m_deps.settings));
}

// Processus

void AgentRun::stream(const QStringList& args, bool showText, std::optional<int> budget, Finish finish) {
    m_steps.clear();
    m_streamed.clear();
    m_parser = std::make_unique<EventParser>(m_engine);
    m_showText = showText;
    m_finish = std::move(finish);
    m_onLine = [this](const QString& raw) {
        if (!isThinking()) return;
        for (const Event& event : m_parser->feed(raw)) {
            switch (event.kind) {
            case Event::Kind::Session:
                m_sessionId = event.value;
                break;
            case Event::Kind::Step:
                m_steps.append(event.value);
                if (!m_showText)
                    m_stage = event.value.startsWith(QLatin1String("$ "))
                                  ? QStringLiteral("lance une commande")
                                  : event.value.left(1).toLower() + event.value.mid(1);
                emit changed();
                break;
            case Event::Kind::Text:
                m_streamed += event.value;
                if (m_showText) set(Phase::Streaming, m_streamed);
                break;
            case Event::Kind::Final: {
                const Finish deliver = m_finish;
                deliver(event.value);
                break;
            }
            case Event::Kind::Failure:
                set(Phase::Failed, event.value);
                break;
            }
            if (!isThinking()) return;
        }
    };
    launch(args, budget, [this](const QString&) {
        if (!isThinking()) return;
        const QString text = m_streamed.trimmed();
        if (text.isEmpty()) {
            set(Phase::Failed, QStringLiteral("Aucune réponse."));
        } else {
            const Finish deliver = m_finish;
            deliver(text);
        }
    });
}

void AgentRun::launch(const QStringList& args, std::optional<int> budget, Finish then) {
    const auto path = m_deps.catalog.binary(m_engine);
    if (!path) {
        set(Phase::Failed, engineTitle(m_engine) + QStringLiteral(" introuvable dans le PATH."));
        return;
    }
    // Le processus précédent (routeur) n'a plus voix au chapitre : on le détache et on l'arrête proprement.
    if (m_process) {
        QProcess* old = m_process;
        m_process = nullptr;
        old->disconnect(this);
        if (old->state() == QProcess::NotRunning) {
            old->deleteLater();
        } else {
            connect(old, &QProcess::finished, old, &QObject::deleteLater);
            stopProcessGroup(old, m_killAfterMs);
        }
    }
    m_then = std::move(then);
    m_pending.clear();
    m_collected.clear();
    m_errors.clear();
    m_cancelled = false;
    m_timedOut = false;

    auto* process = new QProcess(this);
    m_process = process;
#ifdef Q_OS_UNIX
    process->setChildProcessModifier([] { ::setpgid(0, 0); });
#endif
    QProcessEnvironment env = launch_env::cleaned(QProcessEnvironment::systemEnvironment());
    env.insert(QStringLiteral("PATH"), m_deps.catalog.userPath());
    env.insert(QStringLiteral("NO_COLOR"), QStringLiteral("1"));
    process->setProcessEnvironment(env);
    process->setWorkingDirectory(workdir(m_deps.settings));
    process->setStandardInputFile(QProcess::nullDevice());
    connect(process, &QProcess::readyReadStandardOutput, this, &AgentRun::readLines);
    // stderr lu à part : un outil bavard ne doit pas bloquer sur un tuyau plein.
    connect(process, &QProcess::readyReadStandardError, this, [this, process] {
        if (process == m_process) m_errors += process->readAllStandardError();
    });
    connect(process, &QProcess::finished, this, [this, process](int code, QProcess::ExitStatus status) {
        processFinished(process, code, status);
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || process != m_process) return;
        m_process = nullptr;
        process->deleteLater();
        if (isThinking()) set(Phase::Failed, process->errorString());
    });
    const std::optional<int> budgetMs =
        m_budgetOverrideMs ? m_budgetOverrideMs : (budget ? std::optional(*budget * 1000) : std::nullopt);
    if (budgetMs) {
        m_budget.disconnect();
        connect(&m_budget, &QTimer::timeout, this, [this] {
            if (!isThinking()) return;
            m_timedOut = true;
            m_onLine = nullptr;
            if (!m_process || m_process->state() == QProcess::NotRunning) {
                set(Phase::Failed, QStringLiteral("Trop long : arrêté."));
                return;
            }
            stopProcessGroup(m_process, m_killAfterMs);
        });
        m_budget.start(*budgetMs);
    } else {
        m_budget.stop();
    }
    process->start(*path, args);
}

void AgentRun::readLines() {
    if (!m_process || m_cancelled || m_timedOut) return;
    const QByteArray chunk = m_process->readAllStandardOutput();
    m_collected += chunk;
    m_pending += chunk;
    qsizetype nl = 0;
    while ((nl = m_pending.indexOf('\n')) >= 0) {
        const QString line = QString::fromUtf8(m_pending.left(nl));
        m_pending.remove(0, nl + 1);
        // Copie : le traitement peut lancer un autre processus et remplacer m_onLine.
        if (const auto onLine = m_onLine) onLine(line);
        if (!m_process || m_cancelled || m_timedOut) return;
    }
}

void AgentRun::processFinished(QProcess* process, int code, QProcess::ExitStatus status) {
    if (!process || process != m_process) return;
    if (!m_cancelled && !m_timedOut) {
        readLines();
        // Un nouveau processus a pu être lancé pendant la lecture (le routeur a choisi le niveau 2).
        if (process != m_process) return;
        if (!m_pending.isEmpty()) {
            const QString line = QString::fromUtf8(m_pending);
            m_pending.clear();
            if (const auto onLine = m_onLine) onLine(line);
            if (process != m_process) return;
        }
    }
    m_errors += process->readAllStandardError();
    m_process = nullptr;
    process->deleteLater();
    m_budget.stop();
    m_onLine = nullptr;
    if (!isThinking()) return;
    if (m_cancelled) {
        set(Phase::Failed, QStringLiteral("Annulé."));
        return;
    }
    if (m_timedOut) {
        set(Phase::Failed, QStringLiteral("Trop long : arrêté."));
        return;
    }
    const QString text = QString::fromUtf8(m_collected).trimmed();
    if (status == QProcess::NormalExit && code == 0 && !text.isEmpty()) {
        const Finish then = m_then;
        then(text);
    } else if (status == QProcess::CrashExit) {
        set(Phase::Failed, QStringLiteral("Annulé."));
    } else {
        const QStringList detail = QString::fromUtf8(m_errors).trimmed().split(u'\n');
        const QString tail = detail.mid(std::max<qsizetype>(0, detail.size() - STDERR_TAIL)).join(u'\n');
        set(Phase::Failed,
            !tail.isEmpty()
                ? tail
                : QStringLiteral("%1 a quitté avec le code %2.").arg(engineTitle(m_engine)).arg(code));
    }
}

void AgentRun::cancel() {
    if (!isThinking()) return;
    m_cancelled = true;
    m_budget.stop();
    m_onLine = nullptr;
    if (!m_process || m_process->state() == QProcess::NotRunning) {
        set(Phase::Failed, QStringLiteral("Annulé."));
        return;
    }
    stopProcessGroup(m_process, m_killAfterMs);
}

} // namespace hello::agent
