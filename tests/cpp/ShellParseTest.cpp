#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "core/application_context.hpp"
#include "core/desktop_actions.hpp"
#include "core/item_model.hpp"
#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "core/settings.hpp"
#include "features/files/file_url_source.hpp"
#include "features/files/files_service.hpp"
#include "features/files/folder_jump.hpp"
#include "features/focus/focus_command.hpp"
#include "features/panel/plasma_panel.hpp"
#include "features/process/network_info.hpp"
#include "features/process/ports_service.hpp"
#include "features/process/process_service.hpp"
#include "features/shell/output_host.hpp"
#include "features/shell/shell_history.hpp"
#include "features/shell/shell_source.hpp"
#include "features/shell/shell_utils.hpp"
#include "features/stats/stats_host.hpp"
#include "search/app_index.hpp"
#include "search/usage.hpp"

using namespace hello;

namespace {

class FakeDesktopActions : public DesktopActions {
public:
    QString userShell() const override { return QStringLiteral("/bin/zsh"); }
    QString terminalName() const override { return QStringLiteral("Ghostty"); }
    std::optional<EditorInfo> editor() const override {
        return EditorInfo{QStringLiteral("code"), QStringLiteral("Visual Studio Code")};
    }
    QString fileManagerName() const override { return QStringLiteral("Dolphin"); }
    void openPath(const QString& path) override { openedPaths << path; }
    void openUri(const QString& uri) override { openedUris << uri; }
    void reveal(const QStringList& paths) override { revealedPaths << paths; }
    void runInTerminal(const std::optional<QString>& command, const QString& directory) override {
        terminalRuns.emplace_back(command.value_or(QString()), directory);
    }
    void openWithEditor(const QString& path) override { editorPaths << path; }

    QStringList openedPaths;
    QStringList openedUris;
    QStringList revealedPaths;
    std::vector<std::pair<QString, QString>> terminalRuns;
    QStringList editorPaths;
};

struct TestHarness {
    QTemporaryDir tmp;
    Settings settings;
    Registries registries;
    LauncherModel launcher;
    Usage usage;
    FakeDesktopActions desktop;
    ShellPathCache pathCache;
    ShellHistory history;
    OutputHost outputHost;
    FilesService files;
    FolderJump folderJump;
    ProcessService processes;
    PortsService ports;

    TestHarness()
        : settings(tmp.filePath(QStringLiteral("settings.json"))), launcher(registries),
          usage(tmp.filePath(QStringLiteral("usage.json")), settings),
          history(tmp.filePath(QStringLiteral("shell_history.json")), settings, tmp.path()),
          outputHost(launcher, settings, desktop, history, pathCache),
          files(launcher, usage, desktop, tmp.path()), folderJump(usage, settings), processes(launcher),
          ports(launcher, desktop, processes) {
        registries.addMode(new OutputMode(outputHost));
        registries.addRootSource(std::make_unique<FileUrlRootSource>(files, launcher, desktop));
        registries.addRootSource(std::make_unique<TerminalRootSource>(
            settings, launcher, desktop, history, outputHost, files, folderJump, processes, ports));
        registries.addRootSource(std::make_unique<ShellHistoryFallbackSource>(
            settings, launcher, desktop, history, pathCache, outputHost));
        registries.addRootSource(std::make_unique<FocusCommandSource>(settings, usage, launcher));
    }
};

} // namespace

class ShellParseTest : public QObject {
    Q_OBJECT

private slots:
    void splitOperatorsAndIsCommand() {
        const auto [word, rest] = shell_utils::splitFirst(QStringLiteral("cd  ~/code"));
        QCOMPARE(word, QStringLiteral("cd"));
        QCOMPARE(rest, QStringLiteral("~/code"));
        QVERIFY(shell_utils::hasOperators(QStringLiteral("ls | wc")));
        QVERIFY(!shell_utils::hasOperators(QStringLiteral("git status")));

        ShellPathCache cache;
        QVERIFY(cache.isCommand(QStringLiteral("ls")));
        QVERIFY(cache.isCommand(QStringLiteral("cd")));
        QVERIFY(!cache.isCommand(QStringLiteral("cette-commande-n-existe-pas")));
    }

    void promptPrefixAndDollarProduceTerminalItems() {
        TestHarness h;
        h.history.record(QStringLiteral("git status -s"));

        h.launcher.setQuery(QStringLiteral("> git status"));
        QVERIFY(h.launcher.items()->rowCount() >= 2);
        const Item* first = h.launcher.items()->at(0);
        QCOMPARE(first->id, QStringLiteral("run:git status"));
        QCOMPARE(first->title, QStringLiteral("git status"));
        QCOMPARE(first->subtitle, std::optional<QString>{QStringLiteral("Exécuter dans zsh depuis ~")});
        QCOMPARE(first->accessory, std::optional<QString>{QStringLiteral("Shell")});
        QCOMPARE(first->kind, ItemKind::Terminal);
        QCOMPARE(first->primary.title, QStringLiteral("Exécuter"));
        QCOMPARE(first->secondary->title, QStringLiteral("Dans le terminal"));
        QCOMPARE(first->completion, std::optional<QString>{QStringLiteral("> git status")});

        const Item* second = h.launcher.items()->at(1);
        QCOMPARE(second->id, QStringLiteral("hist:git status -s"));
        QCOMPARE(second->title, QStringLiteral("git status -s"));
        QCOMPARE(second->accessory, std::optional<QString>{QStringLiteral("Historique")});
        QCOMPARE(second->section, std::optional<QString>{QStringLiteral("Historique")});
        QCOMPARE(second->kind, ItemKind::Terminal);

        h.launcher.setQuery(QStringLiteral("$ ls"));
        QVERIFY(h.launcher.items()->rowCount() >= 1);
        QCOMPARE(h.launcher.items()->at(0)->id, QStringLiteral("run:ls"));
        QCOMPARE(h.launcher.items()->at(0)->title, QStringLiteral("ls"));
        QCOMPARE(h.launcher.items()->at(0)->kind, ItemKind::Terminal);
    }

    void cdProducesFolderItem() {
        TestHarness h;
        QVERIFY(QDir(h.tmp.path()).mkpath(QStringLiteral("code")));

        h.launcher.setQuery(QStringLiteral("cd ~/code"));
        QVERIFY(h.launcher.items()->rowCount() >= 1);
        const Item* item = h.launcher.items()->at(0);
        QCOMPARE(item->id, QStringLiteral("path:") + h.tmp.filePath(QStringLiteral("code")));
        QCOMPARE(item->title, QStringLiteral("code"));
        QCOMPARE(item->subtitle, std::optional<QString>{QStringLiteral("~/code")});
        QCOMPARE(item->accessory, std::optional<QString>{QStringLiteral("Dossier")});
        QCOMPARE(item->kind, ItemKind::Folder);
        QCOMPARE(item->primary.title, QStringLiteral("Ouvrir dans Dolphin"));
        QCOMPARE(item->secondary->title, QStringLiteral("Ouvrir dans Ghostty"));
        QCOMPARE(item->tertiary->title, QStringLiteral("Ouvrir dans Visual Studio Code"));
    }

    void zProducesFrequentFolderItem() {
        TestHarness h;
        const QString projPath = h.tmp.filePath(QStringLiteral("proj"));
        QVERIFY(QDir().mkpath(projPath));
        h.folderJump.setZoxideEntries({{projPath, 42.0}});

        h.launcher.setQuery(QStringLiteral("z proj"));
        QCOMPARE(h.launcher.items()->rowCount(), 1);
        const Item* item = h.launcher.items()->at(0);
        QCOMPARE(item->id, QStringLiteral("path:") + projPath);
        QCOMPARE(item->title, QStringLiteral("proj"));
        QCOMPARE(item->kind, ItemKind::Folder);
        QCOMPARE(item->completion, std::optional<QString>{QStringLiteral("cd ~/proj/")});
    }

    void killProducesProcessItems() {
        TestHarness h;
        h.processes.setListProvider([] {
            return std::vector<ProcessEntry>{
                {4242, QStringLiteral("slack"), QStringLiteral("/usr/bin/slack")},
                {1000, QStringLiteral("firefox"), QStringLiteral("/usr/bin/firefox")},
            };
        });

        h.launcher.setQuery(QStringLiteral("kill slack"));
        QCOMPARE(h.launcher.items()->rowCount(), 1);
        const Item* item = h.launcher.items()->at(0);
        QCOMPARE(item->id, QStringLiteral("proc:4242"));
        QCOMPARE(item->title, QStringLiteral("slack"));
        QCOMPARE(item->subtitle, std::optional<QString>{QStringLiteral("PID 4242 · /usr/bin/slack")});
        QCOMPARE(item->accessory, std::optional<QString>{QStringLiteral("Processus")});
        QCOMPARE(item->kind, ItemKind::Process);
        QCOMPARE(item->primary.title, QStringLiteral("Terminer"));
        QCOMPARE(item->secondary->title, QStringLiteral("Forcer"));
        QCOMPARE(item->copyText, std::optional<QString>{QStringLiteral("4242")});
    }

    void portProducesPortItems() {
        TestHarness h;
        h.ports.setEntriesForTest({
            {3000, 1234, QStringLiteral("node"), QStringLiteral("127.0.0.1")},
            {5432, 999, QStringLiteral("postgres"), QStringLiteral("*")},
        });

        h.launcher.setQuery(QStringLiteral("port 3000"));
        QCOMPARE(h.launcher.items()->rowCount(), 1);
        const Item* item = h.launcher.items()->at(0);
        QCOMPARE(item->id, QStringLiteral("port:1234:3000"));
        QCOMPARE(item->title, QStringLiteral(":3000  ·  node"));
        QCOMPARE(item->subtitle, std::optional<QString>{QStringLiteral("PID 1234 · 127.0.0.1")});
        QCOMPARE(item->accessory, std::optional<QString>{QStringLiteral("Port")});
        QCOMPARE(item->kind, ItemKind::Port);
        QCOMPARE(item->primary.title, QStringLiteral("Ouvrir localhost"));
        QCOMPARE(item->secondary->title, QStringLiteral("Arrêter le processus"));
        QCOMPARE(item->tertiary->title, QStringLiteral("Forcer"));
        QCOMPARE(item->copyText, std::optional<QString>{QStringLiteral("http://localhost:3000")});

        // Syntaxe raccourcie « :3000 »
        h.launcher.setQuery(QStringLiteral(":3000"));
        QCOMPARE(h.launcher.items()->rowCount(), 1);
        QCOMPARE(h.launcher.items()->at(0)->id, QStringLiteral("port:1234:3000"));
    }

    void ipProducesHostItemAndHistoryFallbackWorks() {
        TestHarness h;
        h.launcher.setQuery(QStringLiteral("ip"));
        QVERIFY(h.launcher.items()->rowCount() >= 1);
        const Item* hostItem = nullptr;
        for (int i = 0; i < h.launcher.items()->rowCount(); ++i) {
            if (h.launcher.items()->at(i)->id == QLatin1String("ip.host")) {
                hostItem = h.launcher.items()->at(i);
                break;
            }
        }
        QVERIFY(hostItem != nullptr);
        QCOMPARE(hostItem->subtitle, std::optional<QString>{QStringLiteral("Nom d'hôte")});

        // Fallback historique pour une commande sans '>'
        h.history.record(QStringLiteral("echo bonjour"));
        h.launcher.setQuery(QStringLiteral("echo salut"));
        QVERIFY(h.launcher.items()->rowCount() >= 1);
        QCOMPARE(h.launcher.items()->at(0)->id, QStringLiteral("run:echo salut"));
        QCOMPARE(h.launcher.items()->at(0)->kind, ItemKind::Terminal);
    }

    void focusCommandTogglesFocusMode() {
        TestHarness h;
        QCOMPARE(h.settings.value(QStringLiteral("focusMode")).toBool(), false);

        h.launcher.setQuery(QStringLiteral("focus"));
        QVERIFY(h.launcher.items()->rowCount() >= 1);
        const Item* item = h.launcher.items()->at(0);
        QCOMPARE(item->id, QStringLiteral("cmd.focus"));
        QCOMPARE(item->title, QStringLiteral("Activer le mode focus"));
        QCOMPARE(item->kind, ItemKind::Setting);

        h.launcher.activate(QStringLiteral("primary"));
        QCOMPARE(h.settings.value(QStringLiteral("focusMode")).toBool(), true);
        QCOMPARE(h.launcher.flash(), QStringLiteral("Mode focus activé"));

        h.launcher.setQuery(QStringLiteral("focus"));
        QCOMPARE(h.launcher.items()->at(0)->title, QStringLiteral("Désactiver le mode focus"));
    }

    void plasmaPanelModeAndStatsRelativeTime() {
        TestHarness h;
        PlasmaPanelService panelService(h.launcher);
        QString appliedScript;
        panelService.setScriptRunner([&appliedScript](const QString& script) -> std::optional<QString> {
            appliedScript = script;
            return QStringLiteral("autohide");
        });
        QCOMPARE(panelService.queryMode(), std::optional<QString>{QStringLiteral("autohide")});
        QCOMPARE(panelService.cachedTitle(), std::optional<QString>{QStringLiteral("Masquage automatique")});

        PanelMode panelMode(panelService);
        const auto panelItems = panelMode.items(QString());
        QCOMPARE(panelItems.size(), std::size_t{4});
        QCOMPARE(panelItems[1].title, QStringLiteral("Masquage automatique"));
        QCOMPARE(panelItems[1].accessory, std::optional<QString>{QStringLiteral("✓ Actuel")});
        QCOMPARE(panelItems[1].kind, ItemKind::Setting);

        QVERIFY(
            panelService.applyMode(QStringLiteral("dodgewindows"), QStringLiteral("Esquiver les fenêtres")));
        QVERIFY(appliedScript.contains(QStringLiteral("dodgewindows")));
        QCOMPARE(h.launcher.flash(), QStringLiteral("Panneau : Esquiver les fenêtres"));

        // Temps relatif
        const double now = 1'700'000'000.0;
        QCOMPARE(formatRelativeTime(now - 10.0, now), QStringLiteral("à l'instant"));
        QCOMPARE(formatRelativeTime(now - 300.0, now), QStringLiteral("il y a 5 min"));
        QCOMPARE(formatRelativeTime(now - 7200.0, now), QStringLiteral("il y a 2 h"));
        QCOMPARE(formatRelativeTime(now - 86400.0, now), QStringLiteral("hier"));
        QCOMPARE(formatRelativeTime(now - 3 * 86400.0, now), QStringLiteral("il y a 3 j"));
        QCOMPARE(formatRelativeTime(now - 14 * 86400.0, now), QStringLiteral("il y a 2 sem."));
    }

    void statsModeAndHostUseUsageService() {
        TestHarness h;
        const QString projDir = h.tmp.filePath(QStringLiteral("monproj"));
        QVERIFY(QDir().mkpath(projDir));

        AppIndex appIndex;
        StatsHost statsHost(h.launcher, h.usage);
        h.registries.addMode(new StatsMode(h.launcher, h.registries, appIndex, h.usage, h.settings, h.files));

        const QString pathId = QStringLiteral("path:") + projDir;
        h.usage.record(pathId, QStringLiteral("mon"));
        h.usage.record(pathId, QStringLiteral("mon"));

        h.launcher.enter(QStringLiteral("stats"));
        QCOMPARE(h.launcher.mode(), QStringLiteral("stats"));
        QCOMPARE(h.launcher.items()->rowCount(), 1);
        const Item* row = h.launcher.items()->at(0);
        QCOMPARE(row->title, QStringLiteral("1. ~/monproj"));
        QCOMPARE(row->kind, ItemKind::Folder);
        QVERIFY(row->subtitle->contains(QStringLiteral("2 ouvertures")));

        QVERIFY(statsHost.hasSelection());
        QCOMPARE(statsHost.title(), QStringLiteral("~/monproj"));
        QCOMPARE(statsHost.total(), 2);
        QCOMPARE(statsHost.week(), 2);
        QCOMPARE(statsHost.daily().size(), 14);
        QCOMPARE(statsHost.daily().last().toInt(), 2);
        QVERIFY(statsHost.shortcutsText().contains(QStringLiteral("« mon »")));
    }
};

QTEST_GUILESS_MAIN(ShellParseTest)
#include "ShellParseTest.moc"
