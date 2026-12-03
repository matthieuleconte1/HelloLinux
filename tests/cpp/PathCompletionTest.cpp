#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "core/item_model.hpp"
#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "core/settings.hpp"
#include "features/files/file_url_source.hpp"
#include "features/files/files_service.hpp"
#include "features/files/folder_jump.hpp"
#include "features/files/paths_utils.hpp"
#include "features/process/ports_service.hpp"
#include "features/process/process_service.hpp"
#include "features/shell/desktop_actions.hpp"
#include "features/shell/output_host.hpp"
#include "features/shell/shell_history.hpp"
#include "features/shell/shell_source.hpp"
#include "features/shell/shell_utils.hpp"
#include "search/usage.hpp"

using namespace hello;

namespace {

class StubDesktop : public DesktopActions {
public:
    QString userShell() const override { return QStringLiteral("/bin/bash"); }
    QString terminalName() const override { return QStringLiteral("Konsole"); }
    std::optional<EditorInfo> editor() const override { return std::nullopt; }
    QString fileManagerName() const override { return QStringLiteral("Dolphin"); }
    void openPath(const QString&) override {}
    void openUri(const QString&) override {}
    void reveal(const QStringList&) override {}
    void runInTerminal(const std::optional<QString>&, const QString&) override {}
    void openWithEditor(const QString&) override {}
};

} // namespace

class PathCompletionTest : public QObject {
    Q_OBJECT

private slots:
    void expandAndAbbreviateMatchPython() {
        const QString home = QDir::homePath();
        QCOMPARE(files::expandPath(QStringLiteral("~/code")), home + QStringLiteral("/code"));
        QCOMPARE(files::expandPath(QStringLiteral("code")), home + QStringLiteral("/code"));
        QCOMPARE(files::expandPath(QStringLiteral("'/tmp/a b'")), QStringLiteral("/tmp/a b"));
        QCOMPARE(files::abbreviatePath(home + QStringLiteral("/x")), QStringLiteral("~/x"));
        QCOMPARE(files::abbreviatePath(home), QStringLiteral("~"));
    }

    void fileUrlPathMatchesPython() {
        QCOMPARE(files::fileUrlPath(QStringLiteral("'file:///tmp/a%20b.txt'")),
                 std::optional<QString>{QStringLiteral("/tmp/a b.txt")});
        QCOMPARE(files::fileUrlPath(QStringLiteral("/tmp/x")), std::nullopt);
    }

    void completionsFoldersOnlyMatchesPython() {
        QTemporaryDir root;
        QVERIFY(QDir(root.path()).mkdir(QStringLiteral("Projets")));
        QVERIFY(QDir(root.path()).mkdir(QStringLiteral("photos")));
        QFile f(root.filePath(QStringLiteral("pomme.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();

        const QStringList found = files::completions(root.path() + QStringLiteral("/p"), true);
        QStringList names;
        for (const QString& p : found)
            names << QFileInfo(p).fileName();
        QCOMPARE(names, (QStringList{QStringLiteral("photos"), QStringLiteral("Projets")}));
    }

    void gitBranchReadsHead() {
        QTemporaryDir root;
        QVERIFY(QDir(root.path()).mkpath(QStringLiteral(".git")));
        QFile head(root.filePath(QStringLiteral(".git/HEAD")));
        QVERIFY(head.open(QIODevice::WriteOnly));
        head.write("ref: refs/heads/linux\n");
        head.close();

        QCOMPARE(files::gitBranch(root.path()), std::optional<QString>{QStringLiteral("linux")});
    }

    void tabCompletionAndFoldersOnlyForCd() {
        QTemporaryDir home;
        QVERIFY(QDir(home.path()).mkdir(QStringLiteral("Documents")));
        QFile docFile(home.filePath(QStringLiteral("Docker.txt")));
        QVERIFY(docFile.open(QIODevice::WriteOnly));
        docFile.close();

        Settings settings(home.filePath(QStringLiteral("settings.json")));
        Registries registries;
        LauncherModel launcher(registries);
        Usage usage(home.filePath(QStringLiteral("usage.json")), settings);
        StubDesktop desktop;
        ShellPathCache pathCache;
        ShellHistory history(home.filePath(QStringLiteral("shell_history.json")), settings, home.path());
        OutputHost outputHost(launcher, settings, desktop, history, pathCache);
        FilesService filesService(launcher, usage, desktop, home.path());
        FolderJump folderJump(usage, settings);
        ProcessService processes(launcher);
        PortsService ports(launcher, desktop, processes);

        registries.addRootSource(std::make_unique<FileUrlRootSource>(filesService, launcher, desktop));
        registries.addRootSource(std::make_unique<TerminalRootSource>(
            settings, launcher, desktop, history, outputHost, filesService, folderJump, processes, ports));

        // cd ~/Doc : uniquement des dossiers (Docker.txt exclu), Tab complète vers cd ~/Documents/
        launcher.setQuery(QStringLiteral("cd ~/Doc"));
        QCOMPARE(launcher.items()->rowCount(), 1);
        QCOMPARE(launcher.items()->at(0)->title, QStringLiteral("Documents"));
        QCOMPARE(launcher.items()->at(0)->kind, ItemKind::Folder);
        launcher.complete();
        QCOMPARE(launcher.query(), QStringLiteral("cd ~/Documents/"));

        // ~/Doc (sans cd) : inclut le fichier Docker.txt et le dossier Documents, Tab complète ~/Doc...
        launcher.setQuery(QStringLiteral("~/Doc"));
        QCOMPARE(launcher.items()->rowCount(), 2);
        QCOMPARE(launcher.items()->at(0)->kind, ItemKind::File);
        QCOMPARE(launcher.items()->at(1)->kind, ItemKind::Folder);

        // Complétion directe sur ~/Docum -> ~/Documents/
        launcher.setQuery(QStringLiteral("~/Docum"));
        QCOMPARE(launcher.items()->rowCount(), 1);
        launcher.complete();
        QCOMPARE(launcher.query(), QStringLiteral("~/Documents/"));

        // Lien file:// intercepte tout et renvoie un item File
        launcher.setQuery(QStringLiteral("file://") + home.filePath(QStringLiteral("Docker.txt")));
        QCOMPARE(launcher.items()->rowCount(), 1);
        QCOMPARE(launcher.items()->at(0)->title, QStringLiteral("Docker.txt"));
        QCOMPARE(launcher.items()->at(0)->section,
                 std::optional<QString>{QStringLiteral("Lien vers un fichier")});
        QCOMPARE(launcher.items()->at(0)->kind, ItemKind::File);
    }
};

QTEST_GUILESS_MAIN(PathCompletionTest)
#include "PathCompletionTest.moc"
