#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "core/desktop_actions.hpp"
#include "core/settings.hpp"
#include "features/shell/shell_utils.hpp"
#include "system/desktop.hpp"

using hello::Desktop;
using hello::Settings;

namespace {

void makeExecutable(const QString& dir, const QString& name) {
    QFile f(dir + "/" + name);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("#!/bin/sh\n");
    f.close();
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

} // namespace

class DesktopTest : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_dir;

private slots:
    void initTestCase() {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));
        qputenv("XDG_DATA_HOME", (m_dir.path() + "/data").toUtf8());
        QDir().mkpath(m_dir.path() + "/bin");
        qputenv("PATH", (m_dir.path() + "/bin").toUtf8());
    }

    void applicationName() {
        QCOMPARE(Desktop::applicationName("files.desktop"), QStringLiteral("Files"));
        QCOMPARE(Desktop::applicationName("absent.desktop"), std::nullopt);
    }

    void terminalFollowsSetting() {
        Settings settings(m_dir.path() + "/settings.json");
        Desktop desktop(settings);
        QCOMPARE(desktop.terminal().name, QStringLiteral("XTerm"));
        makeExecutable(m_dir.path() + "/bin", "foot");
        makeExecutable(m_dir.path() + "/bin", "konsole");
        QCOMPARE(desktop.terminal().command, QStringLiteral("foot"));
        settings.setValue("terminal", "konsole");
        const auto konsole = desktop.terminal();
        QCOMPARE(konsole.name, QStringLiteral("Konsole"));
        QCOMPARE(konsole.argv, (QStringList{"konsole", "--workdir", "{dir}", "-e", "{argv}"}));
        settings.setValue("terminal", "kitty");
        QCOMPARE(desktop.terminal().command, QStringLiteral("foot"));
    }

    void editorFollowsSetting() {
        Settings settings(m_dir.path() + "/settings2.json");
        Desktop desktop(settings);
        QVERIFY(!desktop.editor());
        makeExecutable(m_dir.path() + "/bin", "kate");
        makeExecutable(m_dir.path() + "/bin", "zed");
        QCOMPARE(desktop.editor()->command, QStringLiteral("zed"));
        settings.setValue("editor", "kate");
        QCOMPARE(desktop.editor()->name, QStringLiteral("Kate"));
        settings.setValue("editor", "none");
        QVERIFY(!desktop.editor());
    }

    // desktop.run_in_terminal : la commande dans un shell de connexion, puis un shell reste ouvert.
    void terminalArgvRunsCommandThenShell() {
        const hello::TerminalInfo konsole{
            "konsole", "Konsole", {"konsole", "--workdir", "{dir}", "-e", "{argv}"}};
        QCOMPARE(Desktop::terminalArgv(konsole, "/bin/zsh", QStringLiteral("make test"), "/home/u/code"),
                 (QStringList{"konsole", "--workdir", "/home/u/code", "-e", "/bin/zsh", "-lic",
                              "make test; exec /bin/zsh -l"}));
        const hello::TerminalInfo ghostty{
            "ghostty", "Ghostty", {"ghostty", "--working-directory={dir}", "-e", "{argv}"}};
        QCOMPARE(Desktop::terminalArgv(ghostty, "/usr/bin/my shell", std::nullopt, "/tmp/a b"),
                 (QStringList{"ghostty", "--working-directory=/tmp/a b", "-e", "/usr/bin/my shell", "-l"}));
        QCOMPARE(Desktop::terminalArgv(ghostty, "/usr/bin/my shell", QStringLiteral("ls"), "/tmp"),
                 (QStringList{"ghostty", "--working-directory=/tmp", "-e", "/usr/bin/my shell", "-lic",
                              "ls; exec '/usr/bin/my shell' -l"}));
    }

    // shlex.quote / shlex.join (re.ASCII : tout caractère non ASCII est cité), un seul shellQuote.
    void shellQuoting() {
        using hello::shell_utils::shellJoin;
        using hello::shell_utils::shellQuote;
        QCOMPARE(shellQuote("abc-1.2/x_y"), QStringLiteral("abc-1.2/x_y"));
        QCOMPARE(shellQuote(""), QStringLiteral("''"));
        QCOMPARE(shellQuote("a b"), QStringLiteral("'a b'"));
        QCOMPARE(shellQuote("it's"), QStringLiteral("'it'\"'\"'s'"));
        QCOMPARE(shellQuote("été"), QStringLiteral("'été'"));
        QCOMPARE(shellJoin({"sudo", "pacman", "-Rns", "my app"}),
                 QStringLiteral("sudo pacman -Rns 'my app'"));
    }

    // Desktop est l'unique implémentation de l'interface DesktopActions.
    void userShellFollowsEnvironment() {
        Settings settings(m_dir.path() + "/settings3.json");
        Desktop desktop(settings);
        const hello::DesktopActions& actions = desktop;
        qputenv("SHELL", "/bin/fish");
        QCOMPARE(actions.userShell(), QStringLiteral("/bin/fish"));
        qunsetenv("SHELL");
        QVERIFY(!actions.userShell().isEmpty());
        QCOMPARE(actions.terminalName(), desktop.terminal().name);
    }
};

QTEST_GUILESS_MAIN(DesktopTest)
#include "DesktopTest.moc"
