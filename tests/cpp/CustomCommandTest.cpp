#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "core/item_model.hpp"
#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "core/settings.hpp"
#include "features/custom/custom_commands_source.hpp"
#include "features/shell/desktop_actions.hpp"
#include "features/shell/output_host.hpp"
#include "features/shell/shell_history.hpp"
#include "features/shell/shell_utils.hpp"
#include "search/usage.hpp"

using namespace hello;

namespace {

class MockDesktop : public DesktopActions {
public:
    QString userShell() const override { return QStringLiteral("/bin/sh"); }
    QString terminalName() const override { return QStringLiteral("Konsole"); }
    std::optional<EditorInfo> editor() const override { return std::nullopt; }
    QString fileManagerName() const override { return QStringLiteral("Dolphin"); }
    void openPath(const QString&) override {}
    void openUri(const QString&) override {}
    void reveal(const QStringList&) override {}
    void runInTerminal(const std::optional<QString>& command, const QString& directory) override {
        terminalCommands << command.value_or(QString());
        terminalDirs << directory;
    }
    void openWithEditor(const QString&) override {}

    QStringList terminalCommands;
    QStringList terminalDirs;
};

} // namespace

class CustomCommandTest : public QObject {
    Q_OBJECT

private slots:
    void githubArgumentSubstitution() {
        QTemporaryDir tmp;
        Settings settings(tmp.filePath(QStringLiteral("settings.json")));
        Registries registries;
        LauncherModel launcher(registries);
        Usage usage(tmp.filePath(QStringLiteral("usage.json")), settings);
        MockDesktop desktop;
        ShellPathCache pathCache;
        ShellHistory history(tmp.filePath(QStringLiteral("shell_history.json")), settings, tmp.path());
        OutputHost outputHost(launcher, settings, desktop, history, pathCache);
        registries.addMode(new OutputMode(outputHost));
        registries.addRootSource(
            std::make_unique<CustomCommandsSource>(settings, usage, launcher, desktop, outputHost));

        // Mot-clé sans argument → propose de compléter
        launcher.setQuery(QStringLiteral("gh"));
        QCOMPARE(launcher.items()->rowCount(), 1);
        const Item* prompt = launcher.items()->at(0);
        QCOMPARE(prompt->title, QStringLiteral("Ouvrir un dépôt GitHub"));
        QCOMPARE(prompt->subtitle,
                 std::optional<QString>{QStringLiteral("Tape « gh … » · xdg-open https://github.com/{}")});
        QCOMPARE(prompt->primary.title, QStringLiteral("Compléter"));
        QCOMPARE(prompt->completion, std::optional<QString>{QStringLiteral("gh ")});
        QCOMPARE(prompt->kind, ItemKind::Custom);

        // Mot-clé + argument → remplace {}
        launcher.setQuery(QStringLiteral("gh torvalds/linux"));
        QCOMPARE(launcher.items()->rowCount(), 1);
        const Item* resolved = launcher.items()->at(0);
        QCOMPARE(resolved->title, QStringLiteral("Ouvrir un dépôt GitHub : torvalds/linux"));
        QCOMPARE(resolved->subtitle,
                 std::optional<QString>{QStringLiteral("xdg-open https://github.com/torvalds/linux")});
        QCOMPARE(resolved->copyText,
                 std::optional<QString>{QStringLiteral("xdg-open https://github.com/torvalds/linux")});
        QCOMPARE(resolved->accessory, std::optional<QString>{QStringLiteral("En silence")});
        QCOMPARE(resolved->primary.title, QStringLiteral("Exécuter"));
        QCOMPARE(resolved->kind, ItemKind::Custom);
    }

    void terminalSilentAndAppModes() {
        QTemporaryDir tmp;
        Settings settings(tmp.filePath(QStringLiteral("settings.json")));
        QVariantList cmds;
        cmds.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("t1")},
            {QStringLiteral("name"), QStringLiteral("Dans terminal")},
            {QStringLiteral("keyword"), QStringLiteral("termcmd")},
            {QStringLiteral("command"), QStringLiteral("echo {}")},
            {QStringLiteral("mode"), QStringLiteral("terminal")},
        });
        cmds.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("s1")},
            {QStringLiteral("name"), QStringLiteral("Silencieux")},
            {QStringLiteral("keyword"), QStringLiteral("silcmd")},
            {QStringLiteral("command"), QStringLiteral("true")},
            {QStringLiteral("mode"), QStringLiteral("silent")},
        });
        cmds.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("a1")},
            {QStringLiteral("name"), QStringLiteral("Dans Hello")},
            {QStringLiteral("keyword"), QStringLiteral("appcmd")},
            {QStringLiteral("command"), QStringLiteral("echo bonjour_app")},
            {QStringLiteral("mode"), QStringLiteral("app")},
        });
        settings.setValue(QStringLiteral("customCommands"), cmds);

        Registries registries;
        LauncherModel launcher(registries);
        Usage usage(tmp.filePath(QStringLiteral("usage.json")), settings);
        MockDesktop desktop;
        ShellPathCache pathCache;
        ShellHistory history(tmp.filePath(QStringLiteral("shell_history.json")), settings, tmp.path());
        OutputHost outputHost(launcher, settings, desktop, history, pathCache);
        registries.addMode(new OutputMode(outputHost));
        registries.addRootSource(
            std::make_unique<CustomCommandsSource>(settings, usage, launcher, desktop, outputHost));

        // Mode terminal
        QSignalSpy hideSpy(&launcher, &LauncherModel::requestHide);
        launcher.setQuery(QStringLiteral("termcmd hello"));
        QCOMPARE(launcher.items()->rowCount(), 1);
        QCOMPARE(launcher.items()->at(0)->accessory,
                 std::optional<QString>{QStringLiteral("Dans le terminal")});
        launcher.activate(QStringLiteral("primary"));
        QCOMPARE(hideSpy.count(), 1);
        QCOMPARE(desktop.terminalCommands, QStringList{QStringLiteral("echo hello")});

        // Mode silent
        launcher.setQuery(QStringLiteral("silcmd"));
        QCOMPARE(launcher.items()->rowCount(), 1);
        QCOMPARE(launcher.items()->at(0)->accessory, std::optional<QString>{QStringLiteral("En silence")});
        launcher.activate(QStringLiteral("primary"));
        QCOMPARE(launcher.flash(), QStringLiteral("Silencieux…"));
        QTRY_COMPARE_WITH_TIMEOUT(launcher.flash(), QStringLiteral("✓ Silencieux terminé"), 5000);

        // Mode app
        launcher.setQuery(QStringLiteral("appcmd"));
        QCOMPARE(launcher.items()->rowCount(), 1);
        QCOMPARE(launcher.items()->at(0)->accessory, std::optional<QString>{QStringLiteral("Dans Hello")});
        launcher.activate(QStringLiteral("primary"));
        QCOMPARE(launcher.mode(), QStringLiteral("output"));
        QTRY_VERIFY_WITH_TIMEOUT(outputHost.finished(), 5000);
        QCOMPARE(outputHost.exitStatus(), 0);
        QVERIFY(outputHost.plainText().contains(QStringLiteral("bonjour_app")));
    }
};

QTEST_GUILESS_MAIN(CustomCommandTest)
#include "CustomCommandTest.moc"
