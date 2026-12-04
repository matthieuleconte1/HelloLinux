#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <vector>

#include "agent/event_parser.hpp"

using namespace hello::agent;

namespace {

using K = Event::Kind;

std::vector<Event> feed(const QString& engine, const std::vector<QByteArray>& lines) {
    EventParser parser(engine);
    std::vector<Event> out;
    for (const QByteArray& line : lines) {
        auto events = parser.feed(QString::fromUtf8(line));
        out.insert(out.end(), events.begin(), events.end());
    }
    return out;
}

} // namespace

// Cas de tests/test_agent.py:EventParserTests, valeurs identiques.
class EventParserTest : public QObject {
    Q_OBJECT

private slots:
    void hermes() {
        const auto out = feed(
            QStringLiteral("hermes"),
            {"{\"type\": \"tool_use\", \"name\": \"terminal\", \"input\": {\"command\": \"ls\\npwd\"},\n"
             "                                   \"session_id\": \"s1\"}",
             "{\"type\": \"text\", \"text\": \"Bon\"}", "{\"type\": \"result\", \"text\": \" Bonjour \"}"});
        const std::vector<Event> expected{{K::Session, QStringLiteral("s1")},
                                          {K::Step, QStringLiteral("$ ls ⏎ pwd")},
                                          {K::Text, QStringLiteral("Bon")},
                                          {K::Final, QStringLiteral("Bonjour")}};
        QCOMPARE(out, expected);
        const auto failed =
            feed(QStringLiteral("hermes"), {"{\"type\": \"result\", \"text\": \"\", \"error\": \"quota\"}"});
        QCOMPARE(failed, (std::vector<Event>{{K::Failure, QStringLiteral("quota")}}));
    }

    void claude() {
        const auto out = feed(QStringLiteral("claude"),
                              {"{\"type\": \"system\", \"subtype\": \"init\", \"session_id\": \"c1\"}",
                               "{\"type\": \"stream_event\", \"event\": {\"type\": \"content_block_delta\",\n"
                               "                 \"delta\": {\"type\": \"text_delta\", \"text\": \"Sa\"}}}",
                               "{\"type\": \"assistant\", \"message\": {\"content\": [\n"
                               "                 {\"type\": \"tool_use\", \"name\": \"Read\", \"input\": "
                               "{\"file_path\": \"/etc/hostname\"}},\n"
                               "                 {\"type\": \"text\", \"text\": \"x\"}]}}",
                               "{\"type\": \"result\", \"result\": \"Salut\"}"});
        const std::vector<Event> expected{{K::Session, QStringLiteral("c1")},
                                          {K::Text, QStringLiteral("Sa")},
                                          {K::Step, QStringLiteral("Lit hostname")},
                                          {K::Final, QStringLiteral("Salut")}};
        QCOMPARE(out, expected);
        const auto failed =
            feed(QStringLiteral("claude"), {"{\"type\": \"result\", \"result\": \"\", \"is_error\": true}"});
        QCOMPARE(failed, (std::vector<Event>{{K::Failure, QStringLiteral("Aucune réponse.")}}));
    }

    void codex() {
        const auto out = feed(
            QStringLiteral("codex"),
            {"{\"type\": \"thread.started\", \"thread_id\": \"t1\"}",
             "{\"type\": \"item.started\", \"item\": {\"type\": \"command_execution\", \"command\": "
             "\"/usr/bin/bash -lc \\\"ls -a\\\"\"}}",
             "{\"type\": \"item.started\", \"item\": {\"type\": \"web_search\", \"query\": \"météo\"}}",
             "{\"type\": \"item.completed\", \"item\": {\"type\": \"agent_message\", \"text\": \"Fini\"}}",
             "{\"type\": \"turn.completed\"}"});
        const std::vector<Event> expected{{K::Session, QStringLiteral("t1")},
                                          {K::Step, QStringLiteral("$ ls -a")},
                                          {K::Step, QStringLiteral("Cherche « météo »")},
                                          {K::Text, QStringLiteral("Fini\n\n")},
                                          {K::Final, QStringLiteral("Fini")}};
        QCOMPARE(out, expected);
        const auto failed = feed(QStringLiteral("codex"), {"{\"type\": \"error\", \"message\": \"réseau\"}",
                                                           "{\"type\": \"turn.completed\"}"});
        QCOMPARE(failed, (std::vector<Event>{{K::Failure, QStringLiteral("réseau")}}));

        const auto extra =
            feed(QStringLiteral("codex"),
                 {"{\"type\": \"item.started\", \"item\": {\"type\": \"file_change\"}}",
                  "{\"type\": \"item.started\", \"item\": {\"type\": \"mcp_tool_call\", \"tool\": \"docs\"}}",
                  "{\"type\": \"item.started\", \"item\": {\"type\": \"mcp_tool_call\", \"tool\": \"\"}}",
                  "{\"type\": \"turn.failed\", \"error\": {\"message\": \"quota dépassé\"}}"});
        QCOMPARE(extra, (std::vector<Event>{{K::Step, QStringLiteral("Modifie des fichiers")},
                                            {K::Step, QStringLiteral("docs")},
                                            {K::Step, QStringLiteral("Utilise un outil")},
                                            {K::Failure, QStringLiteral("quota dépassé")}}));

        const auto turnFailedFallback = feed(QStringLiteral("codex"), {"{\"type\": \"turn.failed\"}"});
        QCOMPARE(turnFailedFallback, (std::vector<Event>{{K::Failure, QStringLiteral("Codex a échoué.")}}));
    }

    void garbageIsIgnored() {
        EventParser parser(QStringLiteral("claude"));
        QVERIFY(parser.feed(QStringLiteral("pas du json")).empty());
        QVERIFY(parser.feed(QStringLiteral("[1, 2]")).empty());
    }

    void unwrapShellCommand() {
        QCOMPARE(unwrapShell(QStringLiteral("bash -lc date")), QStringLiteral("date"));
        QCOMPARE(unwrapShell(QStringLiteral("/bin/zsh -c 'echo \\\"a\\\"'")), QStringLiteral("echo \"a\""));
        QCOMPARE(unwrapShell(QStringLiteral("ls -la")), QStringLiteral("ls -la"));
    }

    void stepsAreReadable() {
        const auto obj = [](const char* json) { return QJsonDocument::fromJson(json).object(); };
        QCOMPARE(hermesStep(QStringLiteral("web_search"), obj("{\"query\": \" chats \"}")),
                 QStringLiteral("Cherche « chats »"));
        QCOMPARE(hermesStep(QStringLiteral("write_file"), obj("{}")), QStringLiteral("Écrit un fichier"));
        QCOMPARE(hermesStep(QStringLiteral("browser_click"), obj("{}")),
                 QStringLiteral("Navigue dans le navigateur"));
        QCOMPARE(hermesStep(QStringLiteral("terminal"), obj("{}")), QStringLiteral("Lance une commande"));
        QCOMPARE(claudeStep(QStringLiteral("Edit"), obj("{\"file_path\": \"/a/b.txt\"}")),
                 QStringLiteral("Écrit b.txt"));
        QCOMPARE(claudeStep(QStringLiteral("Agent"), obj("{}")), QStringLiteral("Délègue une sous-tâche"));
        QCOMPARE(claudeStep(QStringLiteral("Inconnu"), obj("{}")), QStringLiteral("Inconnu"));
    }
};

QTEST_GUILESS_MAIN(EventParserTest)
#include "EventParserTest.moc"
