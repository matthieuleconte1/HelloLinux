#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <filesystem>

#include "core/json_store.hpp"
#include "core/paths.hpp"

using namespace hello;

class JsonStoreTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;

    QString path(const QString& name) const { return m_dir.filePath(name); }

    static QByteArray read(const QString& path) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return {};
        return f.readAll();
    }

private slots:
    void initTestCase() {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", m_dir.filePath("config").toUtf8());
        qputenv("XDG_DATA_HOME", m_dir.filePath("data").toUtf8());
    }

    void roundTrip() {
        const QJsonObject value{
            {"name", QStringLiteral("Éditeur")},
            {"count", 3},
            {"ratio", 0.5},
            {"on", true},
            {"none", QJsonValue::Null},
            {"list", QJsonArray{1, QStringLiteral("deux"), QJsonObject{{"k", "v"}}}},
            {"empty", QJsonObject{}},
            {"emptyList", QJsonArray{}},
            {"escaped", QStringLiteral("a\"b\\c\nd\te\x01")},
        };
        const QString p = path("round.json");
        QVERIFY(JsonStore::save(p, value));
        const auto loaded = JsonStore::load(p);
        QVERIFY(loaded.has_value());
        QCOMPARE(*loaded, QJsonValue(value));

        const QByteArray bytes = read(p);
        QVERIFY(bytes.startsWith("{\n \""));
        QVERIFY(bytes.contains("\n \"list\": [\n  1,\n  \"deux\",\n  {\n   \"k\": \"v\"\n  }\n ]"));
        QVERIFY(bytes.contains("\"empty\": {}"));
        QVERIFY(bytes.contains("\"emptyList\": []"));
        QVERIFY(bytes.contains("\"ratio\": 0.5"));
        QVERIFY(bytes.contains("\"count\": 3,"));
        QVERIFY(bytes.contains("\"escaped\": \"a\\\"b\\\\c\\nd\\te\\u0001\""));
        QVERIFY(bytes.contains("\"name\": \"\xc3\x89"
                               "diteur\""));
        QVERIFY(!bytes.contains("\\u00c9"));
    }

    void atomic() {
        const QString p = path("atomic.json");
        QVERIFY(JsonStore::save(p, QJsonObject{{"a", 1}}));
        QVERIFY(JsonStore::save(p, QJsonObject{{"a", 2}}));
        QVERIFY(!QFile::exists(p + ".tmp"));
        QCOMPARE(JsonStore::load(p)->toObject().value("a").toInt(), 2);
        const QStringList left = QDir(m_dir.path()).entryList({"*.tmp"}, QDir::Files | QDir::Hidden);
        QVERIFY2(left.isEmpty(), qPrintable(left.join(", ")));
    }

    void privateMode() {
        const QString p = path("private.json");
        QVERIFY(JsonStore::save(p, QJsonArray{1, 2}, true));
        namespace fs = std::filesystem;
        const auto perms = fs::status(p.toStdString()).permissions();
        QCOMPARE(perms, fs::perms::owner_read | fs::perms::owner_write);
    }

    void corruptFileIsNotOverwritten() {
        const QString p = path("corrupt.json");
        {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("{\"a\":");
        }
        QVERIFY(!JsonStore::load(p).has_value());
        QCOMPARE(read(p), QByteArray("{\"a\":"));
    }

    void missingFileIsNullopt() { QVERIFY(!JsonStore::load(path("absent.json")).has_value()); }

    void pathsCreatePrivateDirs() {
        namespace fs = std::filesystem;
        const QString config = Paths::configDir();
        const QString data = Paths::dataDir();
        const QString clip = Paths::clipDir();
        QCOMPARE(config, m_dir.filePath("config/hello"));
        QCOMPARE(data, m_dir.filePath("data/hello"));
        QCOMPARE(clip, m_dir.filePath("data/hello/clipboard"));
        for (const QString& d : {config, data, clip}) {
            QVERIFY(QDir(d).exists());
            QCOMPARE(fs::status(d.toStdString()).permissions(), fs::perms::owner_all);
        }
    }
};

QTEST_GUILESS_MAIN(JsonStoreTest)
#include "JsonStoreTest.moc"
