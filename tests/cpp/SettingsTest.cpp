#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "core/json_store.hpp"
#include "core/settings.hpp"

using namespace hello;

class SettingsTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;

    QString path() const { return m_dir->filePath("settings.json"); }

    void writeFile(const QByteArray& bytes) const {
        QFile f(path());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(bytes);
    }

private slots:
    void init() {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        qputenv("XDG_CONFIG_HOME", m_dir->filePath("config").toUtf8());
        qputenv("XDG_DATA_HOME", m_dir->filePath("data").toUtf8());
    }

    void defaultsWithoutFile() {
        Settings settings(path());
        QCOMPARE(settings.value("hotkey").toString(), QStringLiteral("ALT+space"));
        QCOMPARE(settings.value("panelStyle").toString(), QStringLiteral("kde"));
        QCOMPARE(settings.value("clipboardLimit").toInt(), 300);
        QCOMPARE(settings.value("animationSpeed").toDouble(), 1.0);
        QCOMPARE(settings.value("onboarded").toBool(), false);
        QCOMPARE(settings.value("agentResearchModel").toString(), QStringLiteral("claude-sonnet-5-5"));

        const QVariantList commands = settings.value("customCommands").toList();
        QCOMPARE(commands.size(), 3);
        const auto gh = std::ranges::find_if(
            commands, [](const QVariant& c) { return c.toMap().value("keyword").toString() == "gh"; });
        QVERIFY(gh != commands.end());
        QCOMPARE(gh->toMap().value("command").toString(), QStringLiteral("xdg-open https://github.com/{}"));
        QCOMPARE(commands.first().toMap().value("name").toString(),
                 QStringLiteral("Mettre à jour le système"));

        QVERIFY(!settings.value("noSuchKey").isValid());
        QVERIFY(!QFile::exists(path()));
    }

    void readsPython21File() {
        writeFile("{\n \"panelStyle\": \"glyph\",\n \"futureKey\": 1\n}");
        Settings settings(path());
        QCOMPARE(settings.value("panelStyle").toString(), QStringLiteral("glyph"));
        QCOMPARE(settings.value("futureKey").toInt(), 1);
        QCOMPARE(settings.value("hotkey").toString(), QStringLiteral("ALT+space"));
    }

    void unknownKeysPreserved() {
        writeFile("{\n \"panelStyle\": \"glyph\",\n \"futureKey\": 1\n}");
        {
            Settings settings(path());
            settings.setValue("paperTone", "white");
            settings.flush();
        }
        const QJsonObject file = JsonStore::load(path())->toObject();
        QCOMPARE(file.value("futureKey").toInt(), 1);
        QCOMPARE(file.value("panelStyle").toString(), QStringLiteral("glyph"));
        QCOMPARE(file.value("paperTone").toString(), QStringLiteral("white"));
        // Comme Python : seules les valeurs qui diffèrent des défauts sont écrites.
        QVERIFY(!file.contains("hotkey"));
    }

    void wrongTypeFallsBackToDefault() {
        writeFile("{\"clipboardLimit\": \"x\", \"showTrayIcon\": 0}");
        Settings settings(path());
        QCOMPARE(settings.value("clipboardLimit").toInt(), 300);
        QCOMPARE(settings.value("showTrayIcon").toBool(), true);
    }

    void corruptFileUsesDefaultsAndIsKept() {
        writeFile("{\"a\":");
        {
            Settings settings(path());
            QCOMPARE(settings.value("hotkey").toString(), QStringLiteral("ALT+space"));
            settings.flush();
        }
        QFile f(path());
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("{\"a\":"));
    }

    void changedSignal() {
        Settings settings(path());
        QSignalSpy spy(&settings, &Settings::changed);
        settings.setValue("clipboardLimit", 50);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().first().toString(), QStringLiteral("clipboardLimit"));
        QCOMPARE(settings.value("clipboardLimit").toInt(), 50);
        settings.setValue("clipboardLimit", 50);
        QCOMPARE(spy.count(), 1);
    }

    void saveIsGroupedAndFlushedOnDestruction() {
        {
            Settings settings(path());
            settings.setValue("clipboardLimit", 50);
            settings.setValue("hotkey", "META+space");
            QVERIFY(!QFile::exists(path()));
        }
        const QJsonObject file = JsonStore::load(path())->toObject();
        QCOMPARE(file.value("clipboardLimit").toInt(), 50);
        QCOMPARE(file.value("hotkey").toString(), QStringLiteral("META+space"));
    }

    void resetToDefaultRemovesKey() {
        writeFile("{\"clipboardLimit\": 50}");
        {
            Settings settings(path());
            settings.setValue("clipboardLimit", 300);
            settings.flush();
        }
        QVERIFY(!JsonStore::load(path())->toObject().contains("clipboardLimit"));
    }
};

QTEST_GUILESS_MAIN(SettingsTest)
#include "SettingsTest.moc"
