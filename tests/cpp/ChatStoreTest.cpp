#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

#include "agent/chat_store.hpp"

using namespace hello::agent;

namespace {

QByteArray read(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

std::shared_ptr<Conversation> conversation(std::vector<QJsonObject> turns) {
    auto c = std::make_shared<Conversation>();
    c->turns = std::move(turns);
    return c;
}

QJsonObject turn(int level, const QString& request, const QString& answer, const QString& kind,
                 QStringList attachments = {}) {
    return newTurn(level, request, answer, kind, {}, std::move(attachments), std::nullopt,
                   QStringLiteral("hermes"));
}

} // namespace

class ChatStoreTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;

private slots:
    // tests/test_agent.py:ChatTests.test_transcript_keeps_recent_turns_and_abridges
    void transcriptKeepsRecentTurnsAndAbridges() {
        std::vector<QJsonObject> turns;
        for (int i = 0; i < 10; ++i)
            turns.emplace_back(turn(1, QStringLiteral("q%1").arg(i),
                                    i == 9 ? QString(2000, u'r') : QStringLiteral("a%1").arg(i),
                                    QStringLiteral("answer")));
        const QString transcript = conversation(std::move(turns))->transcript();
        QVERIFY(!transcript.contains(QStringLiteral("q1\n")));
        QVERIFY(transcript.contains(QStringLiteral("User: q2\nAssistant (answered): a2")));
        QVERIFY(transcript.contains(QString(1500, u'r') + QStringLiteral("…")));
        const auto code = conversation({turn(3, QStringLiteral("app"), QStringLiteral("prompt"),
                                             QStringLiteral("code"), {QStringLiteral("/tmp/a.png")})});
        QVERIFY(code->transcript().contains(
            QStringLiteral("(attached: /tmp/a.png)\nAssistant (sent to a coding session in the terminal)")));
    }

    // tests/test_agent.py:ChatTests.test_store_moves_updated_conversation_first_and_searches
    void storeMovesUpdatedConversationFirstAndSearches() {
        ChatStore store(m_dir.filePath(QStringLiteral("moves/chats.json")));
        const auto a = conversation({turn(1, QStringLiteral("météo"), QStringLiteral("Il pleut"), "answer")});
        const auto b = conversation({turn(2, QStringLiteral("pommes"), QStringLiteral("Golden"), "answer")});
        store.save(a);
        store.save(b);
        a->turns.emplace_back(turn(1, QStringLiteral("et demain ?"), QStringLiteral("Soleil"), "answer"));
        store.save(a);
        QCOMPARE(store.conversations().size(), std::size_t{2});
        QCOMPARE(store.conversations()[0]->id, a->id);
        QCOMPARE(store.conversations()[1]->id, b->id);
        const auto found = store.search(QStringLiteral("soleil"));
        QCOMPARE(found.size(), std::size_t{1});
        QCOMPARE(found[0]->id, a->id);
        store.remove(a->id);
        QCOMPARE(store.conversations().size(), std::size_t{1});
        QCOMPARE(store.conversations()[0]->title(), QStringLiteral("pommes"));
        QCOMPARE(Conversation::load(b->dump()).turns, b->turns);

        // Relu depuis le disque : même contenu.
        ChatStore again(m_dir.filePath(QStringLiteral("moves/chats.json")));
        QCOMPARE(again.conversations().size(), std::size_t{1});
        QCOMPARE(again.conversations()[0]->turns, b->turns);
    }

    void emptyConversationIsNotSaved() {
        ChatStore store(m_dir.filePath(QStringLiteral("empty/chats.json")));
        store.save(conversation({}));
        QVERIFY(store.conversations().empty());
        QVERIFY(!QFile::exists(m_dir.filePath(QStringLiteral("empty/chats.json"))));
    }

    void keepsOnlyTheLimit() {
        ChatStore store(m_dir.filePath(QStringLiteral("limit/chats.json")));
        for (std::size_t i = 0; i < ChatStore::LIMIT + 5; ++i)
            store.save(conversation({turn(1, QString::number(i), {}, "answer")}));
        QCOMPARE(store.conversations().size(), std::size_t{ChatStore::LIMIT});
        QCOMPARE(store.conversations()[0]->title(), QString::number(ChatStore::LIMIT + 4));
    }

    // Un chats.json écrit par la 2.1 est relu tel quel, et réécrit relisible (clés inconnues gardées).
    void readsAndRewritesA21File() {
        const QString path = m_dir.filePath(QStringLiteral("v21/chats.json"));
        QDir().mkpath(m_dir.filePath(QStringLiteral("v21")));
        QVERIFY(QFile::copy(QStringLiteral(QT_TESTCASE_SOURCEDIR "/data/agent/chats-2.1.json"), path));
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);

        ChatStore store(path);
        QCOMPARE(store.conversations().size(), std::size_t{2});
        const auto& first = store.conversations()[0];
        QCOMPARE(first->id, QStringLiteral("7d1f0c2e-1111-4a5b-9c3d-000000000001"));
        QCOMPARE(first->turns.size(), std::size_t{2});
        QCOMPARE(first->title(), QStringLiteral("Combien font 6 × 7 ?"));
        QCOMPARE(first->updated(), 1764700100.5);
        QCOMPARE(first->turns[1][QStringLiteral("sessionID")].toString(),
                 QStringLiteral("session-anonyme-1"));
        QCOMPARE(store.conversations()[1]->turns[0][QStringLiteral("kind")].toString(),
                 QStringLiteral("code"));

        const auto added =
            conversation({turn(1, QStringLiteral("Nouvelle"), QStringLiteral("Réponse"), "answer")});
        store.save(added);

        const QByteArray bytes = read(path);
        QVERIFY(bytes.startsWith("[\n {\n  \""));
        QVERIFY(bytes.contains("\"answer\": \"**42** — et $\\\\sqrt{1764} = 42$ 🎉\""));
        const QJsonArray written = QJsonDocument::fromJson(bytes).array();
        QCOMPARE(written.size(), 3);
        QCOMPARE(written[0].toObject()[QStringLiteral("id")].toString(), added->id);
        const QJsonObject old = written[1].toObject();
        QCOMPARE(old[QStringLiteral("pinned")], QJsonValue(true));
        const QJsonArray oldTurns = old[QStringLiteral("turns")].toArray();
        QCOMPARE(oldTurns.size(), 2);
        QCOMPARE(oldTurns[0].toObject()[QStringLiteral("futureKey")].toObject()[QStringLiteral("keep")],
                 QJsonValue(true));
        QCOMPARE(oldTurns[0].toObject()[QStringLiteral("sessionID")], QJsonValue(QJsonValue::Null));
        QCOMPARE(oldTurns[0].toObject()[QStringLiteral("date")].toDouble(), 1764700000.25);
        QCOMPARE(QFile::permissions(path) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());

        // Un nouvel échange a la forme de chats.py:new_turn.
        const QJsonObject fresh = written[0].toObject()[QStringLiteral("turns")].toArray()[0].toObject();
        for (const char* key : {"id", "date", "level", "request", "answer", "kind", "steps", "attachments",
                                "sessionID", "engine"})
            QVERIFY2(fresh.contains(QLatin1String(key)), key);
        QCOMPARE(fresh.size(), 10);
    }

    void unreadableFileIsNotOverwritten() {
        const QString path = m_dir.filePath(QStringLiteral("bad/chats.json"));
        QDir().mkpath(m_dir.filePath(QStringLiteral("bad")));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[{\"id\": tronqué");
        f.close();
        {
            ChatStore store(path);
            QVERIFY(store.conversations().empty());
            QVERIFY(store.search(QString()).empty());
        }
        QCOMPARE(read(path), QByteArray("[{\"id\": tronqué"));
    }

    // Mineur 5 : un id vide dans JSON reçoit un UUID neuf ; remove() sans correspondance n'écrit pas.
    void emptyIdGetsUuidAndNoopRemoveSkipsWrite() {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), QString());
        obj.insert(QStringLiteral("turns"),
                   QJsonArray{turn(1, QStringLiteral("q"), QStringLiteral("a"), "answer")});
        const Conversation loaded = Conversation::load(obj);
        QVERIFY(!loaded.id.isEmpty());

        const QString path = m_dir.filePath(QStringLiteral("noop/chats.json"));
        QDir().mkpath(m_dir.filePath(QStringLiteral("noop")));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[{\"id\": corrompu");
        f.close();
        ChatStore store(path);
        QSignalSpy spy(&store, &ChatStore::changed);
        store.remove(QStringLiteral("inexistant"));
        QCOMPARE(spy.count(), 0);
        QCOMPARE(read(path), QByteArray("[{\"id\": corrompu"));
    }
};

QTEST_GUILESS_MAIN(ChatStoreTest)
#include "ChatStoreTest.moc"
