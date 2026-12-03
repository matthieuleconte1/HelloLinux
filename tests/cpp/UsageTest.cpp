#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>

#include "core/settings.hpp"
#include "search/usage.hpp"

using namespace hello;

namespace {

constexpr double DAY = 86400.0;
// Horodatage fixe en milieu de journée locale pour des tests `daily` déterministes (2026-06-15 12:00:00 UTC).
constexpr double BASE_NOW = 1781524800.0;

QJsonObject readJsonObject(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

} // namespace

class UsageTest : public QObject {
    Q_OBJECT

private slots:
    void recordLearnsPrefixes() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        usage.record(QStringLiteral("app:a"), QStringLiteral("Fir"));
        usage.flush();

        const QJsonObject root = readJsonObject(dir.filePath(QStringLiteral("usage.json")));
        const QJsonObject entry = root.value(QStringLiteral("app:a")).toObject();
        QCOMPARE(entry.value(QStringLiteral("count")).toInt(), 1);
        const QJsonObject queries = entry.value(QStringLiteral("queries")).toObject();
        QCOMPARE(queries.size(), 3);
        QCOMPARE(queries.value(QStringLiteral("f")).toInt(), 1);
        QCOMPARE(queries.value(QStringLiteral("fi")).toInt(), 1);
        QCOMPARE(queries.value(QStringLiteral("fir")).toInt(), 1);
    }

    void prefixesCappedAt8() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        usage.record(QStringLiteral("app:a"), QStringLiteral("abcdefghijkl"));
        usage.flush();

        const QJsonObject queries = readJsonObject(dir.filePath(QStringLiteral("usage.json")))
                                        .value(QStringLiteral("app:a"))
                                        .toObject()
                                        .value(QStringLiteral("queries"))
                                        .toObject();
        QCOMPARE(queries.size(), 8);
        QVERIFY(queries.contains(QStringLiteral("abcdefgh")));
        QVERIFY(!queries.contains(QStringLiteral("abcdefghi")));
    }

    void recentCappedAt60() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        for (int i = 0; i < 75; ++i) {
            now = BASE_NOW + i * 10.0;
            usage.record(QStringLiteral("app:a"));
        }
        usage.flush();

        const QJsonObject entry = readJsonObject(dir.filePath(QStringLiteral("usage.json")))
                                      .value(QStringLiteral("app:a"))
                                      .toObject();
        QCOMPARE(entry.value(QStringLiteral("count")).toInt(), 75);
        const QJsonArray recent = entry.value(QStringLiteral("recent")).toArray();
        QCOMPARE(recent.size(), 60);
        QCOMPARE(recent.first().toDouble(), BASE_NOW + 15 * 10.0);
        QCOMPARE(recent.last().toDouble(), BASE_NOW + 74 * 10.0);
    }

    void frecencyWeights() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        // Ouverture à t = BASE_NOW, puis on avance l'horloge.
        usage.record(QStringLiteral("app:a"));

        now = BASE_NOW + 0.5 * DAY;
        QCOMPARE(usage.frecency(QStringLiteral("app:a")), 100.0);

        now = BASE_NOW + 2.0 * DAY;
        QCOMPARE(usage.frecency(QStringLiteral("app:a")), 80.0);

        now = BASE_NOW + 10.0 * DAY;
        QCOMPARE(usage.frecency(QStringLiteral("app:a")), 60.0);

        now = BASE_NOW + 20.0 * DAY;
        QCOMPARE(usage.frecency(QStringLiteral("app:a")), 40.0);

        now = BASE_NOW + 60.0 * DAY;
        QCOMPARE(usage.frecency(QStringLiteral("app:a")), 20.0);

        now = BASE_NOW + 120.0 * DAY;
        QCOMPARE(usage.frecency(QStringLiteral("app:a")), 10.0);

        QCOMPARE(usage.frecency(QStringLiteral("app:unknown")), 0.0);
    }

    void boostFormula() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        // 1 ouverture il y a 2 jours → frecency = 80 → min(250, int(60 * log2(1 + 80/40))) = 95
        usage.record(QStringLiteral("app:a"));
        now = BASE_NOW + 2.0 * DAY;
        QCOMPARE(usage.frecency(QStringLiteral("app:a")), 80.0);
        QCOMPARE(usage.boost(QStringLiteral("app:a"), QStringLiteral("x")), 95);

        // Apprendre la requête 2 fois (on garde frecency 80 via un fichier préparé pour isoler la formule).
        const QString path2 = dir.filePath(QStringLiteral("usage2.json"));
        QFile f(path2);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(
            QStringLiteral(R"({"app:b":{"count":1,"first":%1,"last":%1,"recent":[%1],"queries":{"fi":2}}})")
                .arg(BASE_NOW, 0, 'f', 1)
                .toUtf8());
        f.close();

        Usage usage2(path2, settings, [&now] { return now; });
        QCOMPARE(usage2.frecency(QStringLiteral("app:b")), 80.0);
        // 95 + min(450, 150 + 2 * 60) = 95 + 270 = 365
        QCOMPARE(usage2.boost(QStringLiteral("app:b"), QStringLiteral("fi")), 365);
    }

    void learnQueriesOff() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        usage.record(QStringLiteral("app:a"), QStringLiteral("fir"));
        const int withLearn = usage.boost(QStringLiteral("app:a"), QStringLiteral("fir"));

        settings.setValue(QStringLiteral("learnQueries"), false);
        const int withoutLearn = usage.boost(QStringLiteral("app:a"), QStringLiteral("fir"));
        QVERIFY(withoutLearn < withLearn);

        usage.record(QStringLiteral("app:b"), QStringLiteral("code"));
        settings.setValue(QStringLiteral("learnQueries"), true);
        // "code" n'a pas été appris quand learnQueries était désactivé.
        QVERIFY(usage.shortcuts(QStringLiteral("app:b")).isEmpty());
    }

    void frecencyRankingOff() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        usage.record(QStringLiteral("app:a"));
        QVERIFY(usage.boost(QStringLiteral("app:a"), QStringLiteral("x")) > 0);

        settings.setValue(QStringLiteral("frecencyRanking"), false);
        QCOMPARE(usage.boost(QStringLiteral("app:a"), QStringLiteral("x")), 0);
    }

    void topAndLaunches() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        now = BASE_NOW - 200.0 * DAY;
        for (int i = 0; i < 3; ++i)
            usage.record(QStringLiteral("old"));

        now = BASE_NOW - 60.0;
        for (int i = 0; i < 3; ++i)
            usage.record(QStringLiteral("new"));

        now = BASE_NOW;
        QCOMPARE(usage.top(1), QStringList{QStringLiteral("new")});
        QCOMPARE(usage.top(2), (QStringList{QStringLiteral("new"), QStringLiteral("old")}));
        QCOMPARE(usage.launches(QStringLiteral("new"), 7), 3);
        QCOMPARE(usage.launches(QStringLiteral("old"), 7), 0);
    }

    void daily() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        now = BASE_NOW - 2.0 * DAY;
        usage.record(QStringLiteral("app:a"));
        now = BASE_NOW;
        usage.record(QStringLiteral("app:a"));
        usage.record(QStringLiteral("app:a"));
        usage.record(QStringLiteral("app:a"));

        QCOMPARE(usage.daily(QStringLiteral("app:a"), 3), (QList<int>{1, 0, 3}));
    }

    void shortcuts() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        usage.record(QStringLiteral("app:firefox.desktop"), QStringLiteral("firefox"));
        usage.record(QStringLiteral("app:firefox.desktop"), QStringLiteral("fi"));
        usage.record(QStringLiteral("app:firefox.desktop"), QStringLiteral("fox"));

        // f: 3 (len 1), fi: 2 (len 2), fo: 1 (len 2), fir: 1 (len 3), fox: 1 (len 3), fire: 1 (len 4)
        // Tri : -compte puis longueur, ≤ 4 caractères.
        const QStringList sc = usage.shortcuts(QStringLiteral("app:firefox.desktop"), 3);
        QCOMPARE(sc, (QStringList{QStringLiteral("f"), QStringLiteral("fi"), QStringLiteral("fo")}));
        for (const QString& s : usage.shortcuts(QStringLiteral("app:firefox.desktop"), 20))
            QVERIFY(s.size() <= 4);
    }

    void missingRecentUsesCount() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        const QString path = dir.filePath(QStringLiteral("usage.json"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"app:legacy.desktop":{"count":7,"first":1000,"last":2000,"queries":{}}})");
        f.close();

        double now = BASE_NOW;
        Usage usage(path, settings, [&now] { return now; });
        QCOMPARE(usage.frecency(QStringLiteral("app:legacy.desktop")), 70.0);
    }

    void readsPython21UsageJson() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        const QString path = dir.filePath(QStringLiteral("usage.json"));
        // Structure réelle d'un usage.json de Hello 2.1.4 (identifiants anonymisés).
        const QByteArray fixture = R"({
 "cmd.emoji": {
  "count": 2,
  "first": 1781000000.25,
  "last": 1781000100.5,
  "recent": [
   1781000000.25,
   1781000100.5
  ],
  "queries": {}
 },
 "app:firefox.desktop": {
  "count": 4,
  "first": 1781000003.5,
  "last": 1781524700.0,
  "recent": [
   1781000003.5,
   1781400000.0,
   1781500000.0,
   1781524700.0
  ],
  "queries": {
   "f": 3,
   "fi": 3,
   "fir": 2,
   "fire": 1,
   "firef": 1
  },
  "customExtra": "preserved"
 }
})";
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(fixture);
        f.close();

        double now = BASE_NOW;
        Usage usage(path, settings, [&now] { return now; });
        QCOMPARE(usage.top(2),
                 (QStringList{QStringLiteral("app:firefox.desktop"), QStringLiteral("cmd.emoji")}));
        QCOMPARE(usage.shortcuts(QStringLiteral("app:firefox.desktop"), 3),
                 (QStringList{QStringLiteral("f"), QStringLiteral("fi"), QStringLiteral("fir")}));
        QVERIFY(usage.frecency(QStringLiteral("app:firefox.desktop")) >
                usage.frecency(QStringLiteral("cmd.emoji")));
    }

    void writesPythonReadable() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        const QString path = dir.filePath(QStringLiteral("usage.json"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({
 "app:other.desktop": {
  "count": 5,
  "first": 1781000000.0,
  "last": 1781000100.0,
  "recent": [1781000100.0],
  "queries": {"o": 2},
  "unknownField": 42
 }
})");
        f.close();

        double now = BASE_NOW;
        {
            Usage usage(path, settings, [&now] { return now; });
            usage.record(QStringLiteral("app:firefox.desktop"), QStringLiteral("fir"));
            // Le destructeur doit flusher la sauvegarde regroupée.
        }

        QProcess py;
        py.start(QStringLiteral("python3"),
                 {QStringLiteral("-c"),
                  QStringLiteral("import json, sys; d = json.load(open(sys.argv[1])); "
                                 "assert 'app:firefox.desktop' in d; "
                                 "assert 'app:other.desktop' in d; "
                                 "assert d['app:other.desktop']['count'] == 5; "
                                 "assert d['app:other.desktop']['unknownField'] == 42; "
                                 "assert d['app:firefox.desktop']['queries'] == {'f': 1, 'fi': 1, 'fir': 1}"),
                  path});
        QVERIFY(py.waitForFinished(5000));
        QCOMPARE(py.exitCode(), 0);
    }

    void forgetAndReset() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        Usage usage(dir.filePath(QStringLiteral("usage.json")), settings, [&now] { return now; });

        usage.record(QStringLiteral("app:a"), QStringLiteral("a"));
        usage.record(QStringLiteral("app:b"), QStringLiteral("b"));
        usage.forget(QStringLiteral("app:a"));
        QCOMPARE(usage.frecency(QStringLiteral("app:a")), 0.0);
        QVERIFY(usage.frecency(QStringLiteral("app:b")) > 0.0);

        usage.reset();
        QVERIFY(usage.top(10).isEmpty());
    }
};

QTEST_GUILESS_MAIN(UsageTest)
#include "UsageTest.moc"
