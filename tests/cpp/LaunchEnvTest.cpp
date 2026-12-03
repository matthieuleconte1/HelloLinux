#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTest>

#include "search/launch_env.hpp"

using namespace hello::launch_env;

namespace {

const QString LAYER_SHELL = QStringLiteral("/usr/lib/libgtk4-layer-shell.so");

} // namespace

class LaunchEnvTest : public QObject {
    Q_OBJECT

private slots:
    void removesStackedLayerShell() {
        QProcessEnvironment env;
        env.insert(QStringLiteral("LD_PRELOAD"),
                   QStringList{LAYER_SHELL, LAYER_SHELL, LAYER_SHELL, LAYER_SHELL}.join(u':'));
        env.insert(QStringLiteral("HOME"), QStringLiteral("/home/x"));

        const QProcessEnvironment out = cleaned(env);
        QVERIFY(!out.contains(QStringLiteral("LD_PRELOAD")));
        QCOMPARE(out.value(QStringLiteral("HOME")), QStringLiteral("/home/x"));
    }

    void keepsUserPreloads() {
        QProcessEnvironment env;
        env.insert(QStringLiteral("LD_PRELOAD"),
                   LAYER_SHELL + QStringLiteral(":/usr/lib/libmimalloc.so /opt/x/libfoo.so.0"));

        const QProcessEnvironment out = cleaned(env);
        QCOMPARE(out.value(QStringLiteral("LD_PRELOAD")),
                 QStringLiteral("/usr/lib/libmimalloc.so:/opt/x/libfoo.so.0"));
    }

    void removesVersionedLayerShell() {
        QProcessEnvironment env;
        env.insert(QStringLiteral("LD_PRELOAD"),
                   QStringLiteral("/usr/lib/x86_64-linux-gnu/libgtk4-layer-shell.so.0"));

        const QProcessEnvironment out = cleaned(env);
        QVERIFY(!out.contains(QStringLiteral("LD_PRELOAD")));
    }

    void removesHelloDirsFromPythonPath() {
        QTemporaryDir oldDir;
        QTemporaryDir userDir;
        QVERIFY(QDir(oldDir.path()).mkpath(QStringLiteral("hello")));
        QVERIFY(QDir(oldDir.path()).mkpath(QStringLiteral("bin")));
        QFile init(oldDir.filePath(QStringLiteral("hello/__init__.py")));
        QVERIFY(init.open(QIODevice::WriteOnly));
        init.close();
        QFile bin(oldDir.filePath(QStringLiteral("bin/hello")));
        QVERIFY(bin.open(QIODevice::WriteOnly));
        bin.close();

        QProcessEnvironment env;
        env.insert(QStringLiteral("PYTHONPATH"), oldDir.path() + u':' + userDir.path());
        const QProcessEnvironment out = cleaned(env);
        QCOMPARE(out.value(QStringLiteral("PYTHONPATH")), userDir.path());

        QProcessEnvironment onlyHello;
        onlyHello.insert(QStringLiteral("PYTHONPATH"), oldDir.path());
        QVERIFY(!cleaned(onlyHello).contains(QStringLiteral("PYTHONPATH")));
    }

    void expandExecFieldCodes() {
        const ExecContext ctx{
            .name = QStringLiteral("Firefox"),
            .icon = QStringLiteral("firefox"),
            .desktopPath = QStringLiteral("/usr/share/applications/firefox.desktop"),
            .args = {},
        };

        // Sans arguments : %u %U %f %F sont retirés.
        QCOMPARE(expandExec(QStringLiteral("firefox %u"), ctx), QStringList{QStringLiteral("firefox")});
        QCOMPARE(expandExec(QStringLiteral("firefox %U %f %F"), ctx), QStringList{QStringLiteral("firefox")});

        // %i %c %k %%
        QCOMPARE(
            expandExec(QStringLiteral("firefox %i %c %k 100%%"), ctx),
            (QStringList{QStringLiteral("firefox"), QStringLiteral("--icon"), QStringLiteral("firefox"),
                         QStringLiteral("Firefox"), QStringLiteral("/usr/share/applications/firefox.desktop"),
                         QStringLiteral("100%")}));

        // %i sans icône est ignoré.
        ExecContext noIcon = ctx;
        noIcon.icon.clear();
        QCOMPARE(expandExec(QStringLiteral("firefox %i"), noIcon), QStringList{QStringLiteral("firefox")});

        // Codes obsolètes ignorés.
        QCOMPARE(expandExec(QStringLiteral("app %d %D %n %N %v %m --ok"), ctx),
                 (QStringList{QStringLiteral("app"), QStringLiteral("--ok")}));
    }

    void expandExecWithArgsAndQuotes() {
        const ExecContext ctx{
            .name = QStringLiteral("Éditeur"),
            .icon = QStringLiteral("edit"),
            .desktopPath = QStringLiteral("/tmp/edit.desktop"),
            .args = {QStringLiteral("/tmp/a.txt"), QStringLiteral("/tmp/b.txt")},
        };

        QCOMPARE(expandExec(QStringLiteral("ed %f"), ctx),
                 (QStringList{QStringLiteral("ed"), QStringLiteral("/tmp/a.txt")}));
        QCOMPARE(
            expandExec(QStringLiteral("ed %F"), ctx),
            (QStringList{QStringLiteral("ed"), QStringLiteral("/tmp/a.txt"), QStringLiteral("/tmp/b.txt")}));
        QCOMPARE(expandExec(QStringLiteral("ed %u"), ctx),
                 (QStringList{QStringLiteral("ed"), QStringLiteral("/tmp/a.txt")}));
        QCOMPARE(
            expandExec(QStringLiteral("ed %U"), ctx),
            (QStringList{QStringLiteral("ed"), QStringLiteral("/tmp/a.txt"), QStringLiteral("/tmp/b.txt")}));
        QCOMPARE(expandExec(QStringLiteral("ed --title=\"Mon \\\"Éditeur\\\"\" --name=%c"), ctx),
                 (QStringList{QStringLiteral("ed"), QStringLiteral("--title=Mon \"Éditeur\""),
                              QStringLiteral("--name=Éditeur")}));
    }
};

QTEST_GUILESS_MAIN(LaunchEnvTest)
#include "LaunchEnvTest.moc"
