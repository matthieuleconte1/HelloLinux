#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

#include "agent/agent_run.hpp"
#include "agent/chat_store.hpp"
#include "agent/engines.hpp"
#include "core/settings.hpp"

using namespace hello;
using namespace hello::agent;

namespace {

// Bureau factice : retient ce qui part dans le terminal.
class FakeDesktop : public AgentDesktop {
public:
    void runInTerminal(const QString& command, const QString& directory) override {
        terminal.append(command);
        directories.append(directory);
    }
    QString terminalName() const override { return QStringLiteral("Konsole"); }
    void openPath(const QString& path) override { opened.append(path); }
    void copy(const QString& text) override { copied.append(text); }

    QStringList terminal, directories, opened, copied;
};

} // namespace

// Faux moteurs : des scripts shell qui écrivent des lignes JSON, comme Hermes, Claude Code ou Codex.
class AgentRunTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<EngineCatalog> m_catalog;
    std::unique_ptr<ChatStore> m_chats;
    std::unique_ptr<FakeDesktop> m_desktop;
    std::unique_ptr<AgentDeps> m_deps;
    int m_scripts = 0;

    QString script(const QByteArray& body) {
        const QString path = m_dir.filePath(QStringLiteral("engine-%1.sh").arg(++m_scripts));
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) return {};
        f.write("#!/bin/sh\n" + body);
        f.close();
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        return path;
    }

    // Toutes les étapes de niveau confiées à `engine`, dont le binaire est `path`.
    void useEngine(const QString& engine, const QString& path) {
        for (int level : {1, 2, 3})
            setEngine(*m_settings, level, engine);
        m_catalog->setBinary(engine, path);
    }

    static bool waitFinished(AgentRun& run) {
        QSignalSpy spy(&run, &AgentRun::finished);
        return !run.isThinking() || spy.wait(10000);
    }

    QString argsFile() const { return m_dir.filePath(QStringLiteral("args.txt")); }

    QString readArgs() const {
        QFile f(argsFile());
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }

private slots:
    void init() {
        m_settings =
            std::make_unique<Settings>(m_dir.filePath(QStringLiteral("settings-%1.json").arg(m_scripts)));
        m_settings->setValue(QStringLiteral("agentWorkdir"), m_dir.path());
        m_catalog = std::make_unique<EngineCatalog>();
        QFile::remove(m_dir.filePath(QStringLiteral("chats.json")));
        m_chats = std::make_unique<ChatStore>(m_dir.filePath(QStringLiteral("chats.json")));
        m_desktop = std::make_unique<FakeDesktop>();
        m_deps = std::make_unique<AgentDeps>(AgentDeps{*m_settings, *m_catalog, *m_chats, *m_desktop});
        QFile::remove(argsFile());
    }

    void streamsClaudeWork() {
        useEngine(QStringLiteral("claude"),
                  script("\n"
                         "printf '%s\\n' '{\"type\":\"system\",\"subtype\":\"init\",\"session_id\":\"c1\"}'\n"
                         "printf '%s\\n' "
                         "'{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"delta\":{"
                         "\"type\":\"text_delta\",\"text\":\"Bon\"}}}'\n"
                         "printf '%s\\n' "
                         "'{\"type\":\"assistant\",\"message\":{\"content\":[{\"type\":\"tool_use\",\"name\":"
                         "\"Bash\",\"input\":{\"command\":\"ls\"}}]}}'\n"
                         "printf '%s\\n' "
                         "'{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"delta\":{"
                         "\"type\":\"text_delta\",\"text\":\"jour\"}}}'\n"
                         "printf '%s\\n' '{\"type\":\"result\",\"result\":\"Bonjour\"}'\n"));
        QObject owner;
        auto* run = new AgentRun(*m_deps, QStringLiteral("salut"), 2, {}, nullptr, &owner);
        QStringList seen;
        connect(run, &AgentRun::changed, this, [run, &seen] {
            if (run->phase() == AgentRun::Phase::Streaming) seen.append(run->text());
        });
        run->start();
        QVERIFY(waitFinished(*run));
        QCOMPARE(run->phase(), AgentRun::Phase::Answer);
        QCOMPARE(run->text(), QStringLiteral("Bonjour"));
        QCOMPARE(run->steps(), QStringList{QStringLiteral("$ ls")});
        QCOMPARE(run->sessionId(), std::optional<QString>(QStringLiteral("c1")));
        QVERIFY(seen.contains(QStringLiteral("Bon")));
        QVERIFY(seen.contains(QStringLiteral("Bonjour")));
        const auto& turns = run->conversation()->turns;
        QCOMPARE(turns.size(), std::size_t{1});
        QCOMPARE(turns[0][QStringLiteral("kind")].toString(), QStringLiteral("answer"));
        QCOMPARE(turns[0][QStringLiteral("engine")].toString(), QStringLiteral("claude"));
        QCOMPARE(turns[0][QStringLiteral("level")].toInt(), 2);
        QCOMPARE(turns[0][QStringLiteral("sessionID")].toString(), QStringLiteral("c1"));
        QCOMPARE(m_chats->conversations().size(), std::size_t{1});
    }

    void actionEndsWithDone() {
        useEngine(QStringLiteral("hermes"),
                  script("\n"
                         "printf '%s\\n' "
                         "'{\"type\":\"tool_use\",\"name\":\"terminal\",\"input\":{\"command\":\"dolphin\"},"
                         "\"session_id\":\"h1\"}'\n"
                         "printf '%s\\n' '{\"type\":\"result\",\"text\":\"J'\"'\"'ai ouvert le "
                         "dossier.\\nDONE: Dolphin ouvert\"}'\n"));
        QObject owner;
        auto* run = new AgentRun(*m_deps, QStringLiteral("ouvre Dolphin"), 2, {}, nullptr, &owner);
        run->start();
        QVERIFY(waitFinished(*run));
        QCOMPARE(run->phase(), AgentRun::Phase::Done);
        QCOMPARE(run->text(), QStringLiteral("Dolphin ouvert"));
        QCOMPARE(run->details(), QStringLiteral("J'ai ouvert le dossier."));
        QCOMPARE(run->conversation()->turns[0][QStringLiteral("kind")].toString(), QStringLiteral("done"));
    }

    void cancelStopsTheEngine() {
        useEngine(QStringLiteral("claude"),
                  script("\n"
                         "printf '%s\\n' "
                         "'{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"delta\":{"
                         "\"type\":\"text_delta\",\"text\":\"Je\"}}}'\n"
                         "exec sleep 30\n"));
        QObject owner;
        auto* run = new AgentRun(*m_deps, QStringLiteral("long"), 2, {}, nullptr, &owner);
        QSignalSpy changed(run, &AgentRun::changed);
        run->start();
        QTRY_COMPARE_WITH_TIMEOUT(run->phase(), AgentRun::Phase::Streaming, 5000);
        QElapsedTimer timer;
        timer.start();
        run->cancel();
        QVERIFY(waitFinished(*run));
        QVERIFY(timer.elapsed() < 5000);
        QCOMPARE(run->phase(), AgentRun::Phase::Failed);
        QCOMPARE(run->text(), QStringLiteral("Annulé."));
        // Les échecs ne sont pas gardés.
        QVERIFY(run->conversation()->turns.empty());
        QVERIFY(m_chats->conversations().empty());
    }

    void failureShowsStderrTail() {
        useEngine(QStringLiteral("claude"),
                  script("echo un >&2\necho deux >&2\necho trois >&2\necho quatre >&2\n"
                         "echo cinq >&2\nexit 3\n"));
        QObject owner;
        auto* run = new AgentRun(*m_deps, QStringLiteral("q"), 2, {}, nullptr, &owner);
        run->start();
        QVERIFY(waitFinished(*run));
        QCOMPARE(run->phase(), AgentRun::Phase::Failed);
        QCOMPARE(run->text(), QStringLiteral("deux\ntrois\nquatre\ncinq"));

        useEngine(QStringLiteral("claude"), script("exit 3\n"));
        auto* silent = new AgentRun(*m_deps, QStringLiteral("q"), 2, {}, nullptr, &owner);
        silent->start();
        QVERIFY(waitFinished(*silent));
        QCOMPARE(silent->text(), QStringLiteral("Claude Code a quitté avec le code 3."));
    }

    void missingEngineFailsClearly() {
        for (int level : {1, 2, 3})
            setEngine(*m_settings, level, QStringLiteral("codex"));
        QObject owner;
        auto* run = new AgentRun(*m_deps, QStringLiteral("q"), 2, {}, nullptr, &owner);
        run->start();
        QCOMPARE(run->phase(), AgentRun::Phase::Failed);
        QCOMPARE(run->text(),
                 QStringLiteral("Codex n'est pas installé. Choisis un autre fournisseur dans Réglages › "
                                "Agent, ou installe-le : npm install -g @openai/codex"));
    }

    void routerAnswersItself() {
        useEngine(QStringLiteral("claude"), script("printf 'ANSWER: 42 — level 1, fast\\n'\n"));
        QObject owner;
        auto* run = new AgentRun(*m_deps, QStringLiteral("6 × 7"), 1, {}, nullptr, &owner);
        run->start();
        QCOMPARE(run->stage(), QStringLiteral("choisit le niveau"));
        QVERIFY(waitFinished(*run));
        QCOMPARE(run->phase(), AgentRun::Phase::Answer);
        QCOMPARE(run->text(), QStringLiteral("42"));
        QCOMPARE(run->level(), 1);
        QCOMPARE(run->conversation()->turns[0][QStringLiteral("level")].toInt(), 1);
    }

    void routerHandsOverToWork() {
        // Le routeur (sortie texte) choisit WORK ; le niveau 2 répond en flux.
        useEngine(QStringLiteral("claude"),
                  script("\n"
                         "case \"$*\" in\n"
                         "  *\"--output-format text\"*) printf 'WORK: cherche la météo\\n' ;;\n"
                         "  *) printf '%s\\n' \"$2\" > \"" +
                         argsFile().toUtf8() +
                         "\"\n"
                         "     printf '%s\\n' '{\"type\":\"result\",\"result\":\"Il fait beau\"}' ;;\n"
                         "esac\n"));
        QObject owner;
        auto* run = new AgentRun(*m_deps, QStringLiteral("météo ?"), 1, {}, nullptr, &owner);
        run->start();
        QVERIFY(waitFinished(*run));
        QCOMPARE(run->phase(), AgentRun::Phase::Answer);
        QCOMPARE(run->text(), QStringLiteral("Il fait beau"));
        QCOMPARE(run->level(), 2);
        QVERIFY(readArgs().startsWith(QStringLiteral("cherche la météo\n\nContext from Hello:")));
    }

    void routerSendsCodeToTheTerminal() {
        useEngine(QStringLiteral("claude"), script("printf 'CODE: un script\\n'\n"));
        QObject owner;
        auto* run = new AgentRun(*m_deps, QStringLiteral("fais un script"), 1, {}, nullptr, &owner);
        run->start();
        QVERIFY(waitFinished(*run));
        QCOMPARE(run->phase(), AgentRun::Phase::Delegated);
        QCOMPARE(run->level(), 3);
        QCOMPARE(run->text(), QStringLiteral("un script"));
        QCOMPARE(m_desktop->terminal.size(), 1);
        QVERIFY(
            m_desktop->terminal[0].startsWith(QStringLiteral("claude 'un script\n\nContext from Hello:")));
        QCOMPARE(m_desktop->directories[0], m_dir.path());
        QCOMPARE(run->conversation()->turns[0][QStringLiteral("kind")].toString(), QStringLiteral("code"));
    }

    void codexStreamsTheRouter() {
        useEngine(QStringLiteral("codex"),
                  script("\n"
                         "printf '%s\\n' '{\"type\":\"thread.started\",\"thread_id\":\"t1\"}'\n"
                         "printf '%s\\n' "
                         "'{\"type\":\"item.completed\",\"item\":{\"type\":\"agent_message\",\"text\":"
                         "\"ANSWER: 4\"}}'\n"
                         "printf '%s\\n' '{\"type\":\"turn.completed\"}'\n"));
        QObject owner;
        auto* run = new AgentRun(*m_deps, QStringLiteral("2+2"), 1, {}, nullptr, &owner);
        run->start();
        QVERIFY(waitFinished(*run));
        QCOMPARE(run->phase(), AgentRun::Phase::Answer);
        QCOMPARE(run->text(), QStringLiteral("4"));
    }

    // Reprise : la question de suite part avec les échanges précédents.
    void followUpCarriesTheConversation() {
        useEngine(QStringLiteral("claude"),
                  script("\n"
                         "printf '%s\\n' \"$2\" > \"" +
                         argsFile().toUtf8() +
                         "\"\n"
                         "printf '%s\\n' '{\"type\":\"result\",\"result\":\"Réponse\"}'\n"));
        QObject owner;
        auto* first = new AgentRun(*m_deps, QStringLiteral("première"), 2, {}, nullptr, &owner);
        first->start();
        QVERIFY(waitFinished(*first));
        auto* next =
            new AgentRun(*m_deps, QStringLiteral("et ensuite ?"), 2, {}, first->conversation(), &owner);
        QCOMPARE(next->earlier().size(), std::size_t{1});
        next->start();
        QVERIFY(waitFinished(*next));
        QVERIFY(readArgs().contains(QStringLiteral(
            "This is a follow-up. Earlier in this conversation (oldest first):\nUser: première\n"
            "Assistant (answered): Réponse")));
        QCOMPARE(first->conversation()->turns.size(), std::size_t{2});
        QCOMPARE(m_chats->conversations().size(), std::size_t{1});
        QCOMPARE(m_chats->conversations()[0]->turns.size(), std::size_t{2});
    }

    void historyCanBeDisabled() {
        m_settings->setValue(QStringLiteral("agentHistory"), false);
        useEngine(QStringLiteral("claude"),
                  script("printf '%s\\n' '{\"type\":\"result\",\"result\":\"ok\"}'\n"));
        QObject owner;
        auto* run = new AgentRun(*m_deps, QStringLiteral("q"), 2, {}, nullptr, &owner);
        run->start();
        QVERIFY(waitFinished(*run));
        QCOMPARE(run->conversation()->turns.size(), std::size_t{1});
        QVERIFY(m_chats->conversations().empty());
    }

    void restoringReopensTheLastTurn() {
        auto conversation = std::make_shared<Conversation>();
        conversation->turns.emplace_back(newTurn(1, QStringLiteral("q1"), QStringLiteral("r1"),
                                                 QStringLiteral("answer"), {}, {}, std::nullopt,
                                                 QStringLiteral("hermes")));
        conversation->turns.emplace_back(newTurn(
            2, QStringLiteral("q2"), QStringLiteral("fait"), QStringLiteral("done"), {QStringLiteral("$ ls")},
            {QStringLiteral("/nexistepas.png")}, QStringLiteral("s2"), QStringLiteral("claude")));
        QObject owner;
        AgentRun* run = AgentRun::restoring(*m_deps, conversation, &owner);
        QCOMPARE(run->phase(), AgentRun::Phase::Done);
        QCOMPARE(run->request(), QStringLiteral("q2"));
        QCOMPARE(run->text(), QStringLiteral("fait"));
        QCOMPARE(run->level(), 2);
        QCOMPARE(run->engine(), QStringLiteral("claude"));
        QCOMPARE(run->steps(), QStringList{QStringLiteral("$ ls")});
        QCOMPARE(run->earlier().size(), std::size_t{1});
        QVERIFY(run->attachments().empty());
        QVERIFY(!run->isThinking());

        // Continuer dans le terminal : la session reprend avec le fournisseur qui l'a menée.
        m_catalog->setBinary(QStringLiteral("claude"), QStringLiteral("/bin/true"));
        run->continueInTerminal();
        QCOMPARE(m_desktop->terminal, QStringList{QStringLiteral("claude --resume s2")});
    }
};

QTEST_GUILESS_MAIN(AgentRunTest)
#include "AgentRunTest.moc"
