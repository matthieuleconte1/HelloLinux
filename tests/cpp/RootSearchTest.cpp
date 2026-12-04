#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "core/application_context.hpp"
#include "core/item_model.hpp"
#include "search/app_index.hpp"
#include "search/register_search.hpp"
#include "search/usage.hpp"
#include "system/register_system.hpp"

using namespace hello;

namespace {

class ScopedEnv {
public:
    ScopedEnv(const char* name, const QByteArray& value) : m_name(name) {
        if (qEnvironmentVariableIsSet(name)) {
            m_hadOld = true;
            m_old = qgetenv(name);
        }
        if (value.isNull())
            qunsetenv(name);
        else
            qputenv(name, value);
    }
    ~ScopedEnv() {
        if (m_hadOld)
            qputenv(m_name, m_old);
        else
            qunsetenv(m_name);
    }

private:
    const char* m_name;
    bool m_hadOld = false;
    QByteArray m_old;
};

QStringList itemIds(const LauncherModel& model) {
    QStringList out;
    const ItemModel& items = *model.items();
    for (int i = 0; i < items.rowCount(); ++i)
        out << items.at(i)->id;
    return out;
}

} // namespace

class RootSearchTest : public QObject {
    Q_OBJECT

private slots:
    void searchFindsFirefoxFirst() {
        QTemporaryDir tmp;
        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "fr_FR.UTF-8");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv language("LANGUAGE", {});

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);

        ctx.launcher().setQuery(QStringLiteral("fir"));
        QVERIFY(ctx.launcher().items()->rowCount() >= 1);
        const Item* first = ctx.launcher().items()->at(0);
        QVERIFY(first != nullptr);
        QCOMPARE(first->id, QStringLiteral("app:firefox.desktop"));
        QCOMPARE(first->title, QStringLiteral("Firefox"));
        QCOMPARE(first->primary.title, QStringLiteral("Ouvrir"));
        QCOMPARE(first->kind, ItemKind::App);
    }

    void learnedQueryPromotesFirefoxBeforeFiles() {
        QTemporaryDir tmp;
        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "fr_FR.UTF-8");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv language("LANGUAGE", {});

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);

        auto& usage = ctx.service<Usage>();
        // Sans usage, « f » classe Files (896) devant Firefox (894) : l'apprentissage doit inverser l'ordre.
        ctx.launcher().setQuery(QStringLiteral("f"));
        QStringList before = itemIds(ctx.launcher());
        QVERIFY(before.indexOf(QStringLiteral("app:files.desktop")) <
                before.indexOf(QStringLiteral("app:firefox.desktop")));

        usage.record(QStringLiteral("app:firefox.desktop"), QStringLiteral("f"));
        usage.record(QStringLiteral("app:firefox.desktop"), QStringLiteral("f"));
        usage.record(QStringLiteral("app:firefox.desktop"), QStringLiteral("f"));

        ctx.launcher().setQuery(QString());
        ctx.launcher().setQuery(QStringLiteral("f"));
        const QStringList ids = itemIds(ctx.launcher());
        const qsizetype filesIdx = ids.indexOf(QStringLiteral("app:files.desktop"));
        const qsizetype firefoxIdx = ids.indexOf(QStringLiteral("app:firefox.desktop"));
        QVERIFY(filesIdx >= 0);
        QVERIFY(firefoxIdx >= 0);
        QVERIFY(firefoxIdx < filesIdx);
    }

    void emptyQueryShowsRecentsThenCommandsAndTerminalHint() {
        QTemporaryDir tmp;
        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "fr_FR.UTF-8");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv language("LANGUAGE", {});

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);

        ctx.registries().addCommand(Command{
            .id = QStringLiteral("cmd.emoji"),
            .title = QStringLiteral("Emoji & Symboles"),
            .subtitle = QStringLiteral("Chercher un emoji"),
            .keywords = QStringLiteral("emoji smiley"),
            .icon = Icon::symbol(QStringLiteral("hello-emoji-symbolic")),
            .action = [] {},
            .suggested = true,
            .actionTitle = QStringLiteral("Ouvrir"),
            .secondary = std::nullopt,
        });

        ctx.service<Usage>().record(QStringLiteral("app:firefox.desktop"));
        ctx.launcher().setQuery(QString());

        const ItemModel& items = *ctx.launcher().items();
        QVERIFY(items.rowCount() >= 3);

        // Premier : Récents (Firefox)
        QCOMPARE(items.at(0)->id, QStringLiteral("app:firefox.desktop"));
        QCOMPARE(items.at(0)->section, std::optional<QString>{QStringLiteral("Récents")});
        QCOMPARE(items.at(0)->kind, ItemKind::App);

        // Puis : Commandes (cmd.emoji)
        QCOMPARE(items.at(1)->id, QStringLiteral("cmd.emoji"));
        QCOMPARE(items.at(1)->section, std::optional<QString>{QStringLiteral("Commandes")});
        QCOMPARE(items.at(1)->kind, ItemKind::Command);

        // Moins de 3 récents → astuce terminal en fin de liste
        const Item* last = items.at(items.rowCount() - 1);
        QCOMPARE(last->id, QStringLiteral("hint.shell"));
        QCOMPARE(last->section, std::optional<QString>{QStringLiteral("Terminal")});
        QCOMPARE(last->kind, ItemKind::Terminal);

        // À partir de 3 récents, l'astuce terminal disparaît.
        ctx.service<Usage>().record(QStringLiteral("app:files.desktop"));
        ctx.service<Usage>().record(QStringLiteral("app:code.desktop"));
        ctx.launcher().refresh();
        QVERIFY(!itemIds(ctx.launcher()).contains(QStringLiteral("hint.shell")));

        // En mode focus, la requête vide ne renvoie rien.
        ctx.settings().setValue(QStringLiteral("focusMode"), true);
        ctx.launcher().refresh();
        QCOMPARE(ctx.launcher().items()->rowCount(), 0);
    }

    void activateAppHidesWithTintAndRecordsUsage() {
        QTemporaryDir tmp;
        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "fr_FR.UTF-8");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv language("LANGUAGE", {});

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);

        ctx.launcher().setQuery(QStringLiteral("fir"));
        QCOMPARE(ctx.launcher().selectedItem()->id, QStringLiteral("app:firefox.desktop"));

        QSignalSpy hideSpy(&ctx.launcher(), &LauncherModel::requestHide);
        ctx.launcher().activate(QStringLiteral("primary"));

        QCOMPARE(hideSpy.count(), 1);
        QCOMPARE(hideSpy.first().first().toBool(), true);
        QVERIFY(ctx.service<Usage>().frecency(QStringLiteral("app:firefox.desktop")) > 0.0);
        QVERIFY(ctx.service<Usage>()
                    .shortcuts(QStringLiteral("app:firefox.desktop"))
                    .contains(QStringLiteral("fir")));
    }

    void commandsMatchByKeywordsAndRecordUsage() {
        QTemporaryDir tmp;
        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "fr_FR.UTF-8");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv language("LANGUAGE", {});

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);

        bool ran = false;
        ctx.registries().addCommand(Command{
            .id = QStringLiteral("cmd.clipboard"),
            .title = QStringLiteral("Historique du presse-papiers"),
            .subtitle = QStringLiteral("0 élément(s)"),
            .keywords = QStringLiteral("clipboard presse papiers copier coller"),
            .icon = Icon::symbol(QStringLiteral("hello-clipboard-symbolic")),
            .action = [&ran] { ran = true; },
            .suggested = true,
            .actionTitle = QStringLiteral("Ouvrir"),
            .secondary = std::nullopt,
        });

        ctx.launcher().setQuery(QStringLiteral("clip cop"));
        QVERIFY(ctx.launcher().items()->rowCount() >= 1);
        const Item* first = ctx.launcher().items()->at(0);
        QCOMPARE(first->id, QStringLiteral("cmd.clipboard"));
        QCOMPARE(first->kind, ItemKind::Command);
        QCOMPARE(first->accessory, std::optional<QString>{QStringLiteral("Commande")});

        ctx.launcher().activate(QStringLiteral("primary"));
        QVERIFY(ran);
        QVERIFY(ctx.service<Usage>().frecency(QStringLiteral("cmd.clipboard")) > 0.0);
    }
};

QTEST_MAIN(RootSearchTest)
#include "RootSearchTest.moc"
