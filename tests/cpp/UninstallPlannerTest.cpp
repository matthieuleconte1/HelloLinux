#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "core/application_context.hpp"
#include "core/item_model.hpp"
#include "features/uninstall/executor.hpp"
#include "features/uninstall/planner.hpp"
#include "features/uninstall/uninstall_mode.hpp"
#include "search/app_index.hpp"
#include "search/register_search.hpp"
#include "system/register_system.hpp"

using namespace hello;
using namespace hello::uninstall;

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

struct RecordedCommand {
    QString program;
    QStringList args;
};

class FakeCommandRunner : public CommandRunner {
public:
    std::map<QString, QString> executables;
    std::map<QString, CommandResult> responses;
    std::vector<RecordedCommand> recorded;

    QString findExecutable(const QString& name) const override {
        const auto it = executables.find(name);
        return it == executables.end() ? QString() : it->second;
    }

    CommandResult run(const QString& program, const QStringList& args, int) override {
        recorded.push_back({program, args});
        const QString key = program + u' ' + args.join(u' ');
        if (const auto it = responses.find(key); it != responses.end()) return it->second;
        if (const auto it = responses.find(program); it != responses.end()) return it->second;
        return CommandResult{1, {}, {}};
    }
};

class RecordingTrasher : public FileTrasher {
public:
    QStringList trashed;
    std::set<QString> failOn;

    bool trash(const QString& path) override {
        trashed.append(path);
        return !failOn.contains(path);
    }
};

QString writeFile(const QString& path, const QByteArray& content = QByteArray("donnees")) {
    const QFileInfo fi(path);
    QDir().mkpath(fi.absolutePath());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(content);
    return QDir::cleanPath(path);
}

QString makeDir(const QString& path) {
    QDir().mkpath(path);
    return QDir::cleanPath(path);
}

std::map<QString, QString> pathKinds(const Plan& plan) {
    std::map<QString, QString> out;
    for (const Leftover& f : plan.files)
        out.emplace(f.path, f.kind);
    return out;
}

PlannerEnvironment fakeEnv(const QString& root) {
    return PlannerEnvironment{
        .homeDir = QDir::cleanPath(root),
        .configHome = QDir::cleanPath(root + QStringLiteral("/.config")),
        .dataHome = QDir::cleanPath(root + QStringLiteral("/.local/share")),
        .stateHome = QDir::cleanPath(root + QStringLiteral("/.local/state")),
        .cacheHome = QDir::cleanPath(root + QStringLiteral("/.cache")),
    };
}

} // namespace

class UninstallPlannerTest : public QObject {
    Q_OBJECT

private slots:
    void flatpakPlanAndLeftovers() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString home = tmp.path();
        ScopedEnv envHome("HOME", home.toUtf8());
        ScopedEnv envCfg("XDG_CONFIG_HOME", (home + QStringLiteral("/.config")).toUtf8());
        ScopedEnv envData("XDG_DATA_HOME", (home + QStringLiteral("/.local/share")).toUtf8());
        ScopedEnv envState("XDG_STATE_HOME", (home + QStringLiteral("/.local/state")).toUtf8());
        ScopedEnv envCache("XDG_CACHE_HOME", (home + QStringLiteral("/.cache")).toUtf8());

        const QString desktopPath = writeFile(
            home +
            QStringLiteral("/.local/share/flatpak/exports/share/applications/org.example.Demo.desktop"));
        const QString varAppDir = makeDir(home + QStringLiteral("/.var/app/org.example.Demo"));
        writeFile(varAppDir + QStringLiteral("/state.dat"), QByteArray(8192, 'a'));
        const QString cfgConf = writeFile(home + QStringLiteral("/.config/org.example.Demo.conf"));
        const QString cacheDir = makeDir(home + QStringLiteral("/.cache/demo"));
        const QString autostart =
            writeFile(home + QStringLiteral("/.config/autostart/org.example.Demo.desktop"));

        // Dossiers protégés et sans rapport : jamais proposés.
        makeDir(home + QStringLiteral("/.config/flatpak"));
        makeDir(home + QStringLiteral("/.local/share/flatpak"));
        makeDir(home + QStringLiteral("/.local/share/applications"));
        makeDir(home + QStringLiteral("/.config/unrelated"));

        App app;
        app.id = QStringLiteral("app:org.example.Demo.desktop");
        app.desktopId = QStringLiteral("org.example.Demo.desktop");
        app.name = QStringLiteral("Demo");
        app.path = desktopPath;
        app.exec = QStringLiteral("/usr/bin/flatpak run org.example.Demo");
        app.flatpak = true;

        FakeCommandRunner runner;
        Planner planner(runner);
        const Plan plan = planner.plan(app);

        QCOMPARE(plan.origin, Origin::Flatpak);
        QCOMPARE(plan.packageName, QStringLiteral("org.example.Demo"));
        QCOMPARE(plan.sourceLabel(), QStringLiteral("Flatpak · org.example.Demo"));
        QCOMPARE(plan.removeCommand,
                 (QStringList{"flatpak", "uninstall", "-y", "--noninteractive", "org.example.Demo"}));

        const auto found = pathKinds(plan);
        QCOMPARE(found.at(desktopPath), QStringLiteral("Application"));
        QCOMPARE(found.at(varAppDir), QStringLiteral("Données Flatpak"));
        QCOMPARE(found.at(cfgConf), QStringLiteral("Réglages"));
        QCOMPARE(found.at(cacheDir), QStringLiteral("Cache"));
        QCOMPARE(found.at(autostart), QStringLiteral("Lancement au démarrage"));
        QCOMPARE(found.size(), std::size_t{5});

        for (const Leftover& f : plan.files) {
            QVERIFY(!f.keepByDefault);
            QVERIFY(f.size.has_value());
        }
    }

    void packagePlanDetectsPacmanAptDnfZypper() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString home = tmp.path();
        const PlannerEnvironment env = fakeEnv(home);

        const QString desktopPath = writeFile(home + QStringLiteral("/sys/applications/firefox.desktop"));
        const QString cfgDir = makeDir(home + QStringLiteral("/.config/firefox"));
        const QString dataDir = makeDir(home + QStringLiteral("/.local/share/firefox"));
        const QString stateDir = makeDir(home + QStringLiteral("/.local/state/firefox"));
        const QString cacheDir = makeDir(home + QStringLiteral("/.cache/firefox"));

        App app;
        app.id = QStringLiteral("app:firefox.desktop");
        app.desktopId = QStringLiteral("firefox.desktop");
        app.name = QStringLiteral("Firefox");
        app.path = desktopPath;
        app.exec = QStringLiteral("/usr/bin/firefox %u");

        // 1. Pacman
        {
            FakeCommandRunner runner;
            runner.executables[QStringLiteral("pacman")] = QStringLiteral("/usr/bin/pacman");
            runner.responses[QStringLiteral("pacman -Qqo ") + desktopPath] =
                CommandResult{0, QStringLiteral("firefox\n"), {}};
            Planner planner(runner, env);
            const Plan plan = planner.plan(app);

            QCOMPARE(plan.origin, Origin::Package);
            QCOMPARE(plan.packageManager, PackageManager::Pacman);
            QCOMPARE(plan.packageName, QStringLiteral("firefox"));
            QCOMPARE(plan.sourceLabel(), QStringLiteral("Paquet · firefox"));
            // Comme la 2.1 : un paquet se retire dans le terminal, qui montre ce qui part et demande le mot
            // de passe.
            QVERIFY(plan.removeCommand.isEmpty());
            QCOMPARE(plan.terminalCommand, (QStringList{"sudo", "pacman", "-Rns", "firefox"}));
            QCOMPARE(plan.displayCommand, QStringLiteral("sudo pacman -Rns firefox"));

            const auto found = pathKinds(plan);
            QCOMPARE(found.at(desktopPath), QStringLiteral("Application"));
            QCOMPARE(found.at(cfgDir), QStringLiteral("Réglages"));
            QCOMPARE(found.at(dataDir), QStringLiteral("Données"));
            QCOMPARE(found.at(stateDir), QStringLiteral("État"));
            QCOMPARE(found.at(cacheDir), QStringLiteral("Cache"));
            QCOMPARE(found.size(), std::size_t{5});
        }

        // 2. dpkg / apt
        {
            FakeCommandRunner runner;
            runner.executables[QStringLiteral("dpkg")] = QStringLiteral("/usr/bin/dpkg");
            runner.responses[QStringLiteral("dpkg -S ") + desktopPath] =
                CommandResult{0, QStringLiteral("firefox: ") + desktopPath + u'\n', {}};
            Planner planner(runner, env);
            const Plan plan = planner.plan(app);

            QCOMPARE(plan.origin, Origin::Package);
            QCOMPARE(plan.packageManager, PackageManager::Apt);
            QCOMPARE(plan.packageName, QStringLiteral("firefox"));
            QVERIFY(plan.removeCommand.isEmpty());
            QCOMPARE(plan.terminalCommand, (QStringList{"sudo", "apt", "remove", "firefox"}));
        }

        // 3. rpm + dnf
        {
            FakeCommandRunner runner;
            runner.executables[QStringLiteral("rpm")] = QStringLiteral("/usr/bin/rpm");
            runner.executables[QStringLiteral("dnf")] = QStringLiteral("/usr/bin/dnf");
            runner.responses[QStringLiteral("rpm -qf --qf %{NAME} ") + desktopPath] =
                CommandResult{0, QStringLiteral("firefox\n"), {}};
            Planner planner(runner, env);
            const Plan plan = planner.plan(app);

            QCOMPARE(plan.origin, Origin::Package);
            QCOMPARE(plan.packageManager, PackageManager::Dnf);
            QCOMPARE(plan.packageName, QStringLiteral("firefox"));
            QVERIFY(plan.removeCommand.isEmpty());
            QCOMPARE(plan.terminalCommand, (QStringList{"sudo", "dnf", "remove", "firefox"}));
        }

        // 4. rpm sans dnf → zypper
        {
            FakeCommandRunner runner;
            runner.executables[QStringLiteral("rpm")] = QStringLiteral("/usr/bin/rpm");
            runner.responses[QStringLiteral("rpm -qf --qf %{NAME} ") + desktopPath] =
                CommandResult{0, QStringLiteral("firefox\n"), {}};
            Planner planner(runner, env);
            const Plan plan = planner.plan(app);

            QCOMPARE(plan.origin, Origin::Package);
            QCOMPARE(plan.packageManager, PackageManager::Zypper);
            QCOMPARE(plan.packageName, QStringLiteral("firefox"));
            QVERIFY(plan.removeCommand.isEmpty());
            QCOMPARE(plan.terminalCommand, (QStringList{"sudo", "zypper", "remove", "firefox"}));
        }

        // 5. Origine inconnue (aucun gestionnaire)
        {
            FakeCommandRunner runner;
            Planner planner(runner, env);
            const Plan plan = planner.plan(app);

            QCOMPARE(plan.origin, Origin::Unknown);
            QCOMPARE(plan.packageManager, PackageManager::None);
            QCOMPARE(plan.sourceLabel(), QStringLiteral("Origine inconnue"));
            QVERIFY(plan.removeCommand.isEmpty());
        }
    }

    void localAppPlanFindsDesktopBinaryAndLeftovers() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString home = tmp.path();
        const PlannerEnvironment env = fakeEnv(home);

        const QString desktopPath =
            writeFile(home + QStringLiteral("/.local/share/applications/my-notes.desktop"));
        const QString binaryPath = writeFile(home + QStringLiteral("/Applications/MyNotes.AppImage"));
        const QString cfgRc = writeFile(home + QStringLiteral("/.config/mynotesrc"));
        const QString dataDir = makeDir(home + QStringLiteral("/.local/share/my-notes"));
        const QString autostart = writeFile(home + QStringLiteral("/.config/autostart/my-notes.desktop"));

        App app;
        app.id = QStringLiteral("app:my-notes.desktop");
        app.desktopId = QStringLiteral("my-notes.desktop");
        app.name = QStringLiteral("My Notes");
        app.path = desktopPath;
        app.exec = binaryPath + QStringLiteral(" %F");

        FakeCommandRunner runner;
        Planner planner(runner, env);
        const Plan plan = planner.plan(app);

        QCOMPARE(plan.origin, Origin::Local);
        QCOMPARE(plan.sourceLabel(), QStringLiteral("App locale"));
        QVERIFY(plan.removeCommand.isEmpty());
        QVERIFY(plan.files.size() >= 2);
        QCOMPARE(plan.files[0].path, desktopPath);
        QCOMPARE(plan.files[0].kind, QStringLiteral("Application"));
        QCOMPARE(plan.files[1].path, binaryPath);
        QCOMPARE(plan.files[1].kind, QStringLiteral("Programme"));

        const auto found = pathKinds(plan);
        QVERIFY(found.contains(cfgRc));
        QCOMPARE(found.at(cfgRc), QStringLiteral("Réglages"));
        QVERIFY(found.contains(dataDir));
        QCOMPARE(found.at(dataDir), QStringLiteral("Données"));
        QVERIFY(found.contains(autostart));
        QCOMPARE(found.at(autostart), QStringLiteral("Lancement au démarrage"));
        QCOMPARE(found.size(), std::size_t{5});

        // Variante : Exec= avec nom de commande nu résolu dans ~/.local/bin via PATH.
        const QString binPath = writeFile(home + QStringLiteral("/.local/bin/my-cli"));
        const QString cliDesktop =
            writeFile(home + QStringLiteral("/.local/share/applications/my-cli.desktop"));
        App cliApp;
        cliApp.id = QStringLiteral("app:my-cli.desktop");
        cliApp.desktopId = QStringLiteral("my-cli.desktop");
        cliApp.name = QStringLiteral("My CLI");
        cliApp.path = cliDesktop;
        cliApp.exec = QStringLiteral("my-cli --flag");
        runner.executables[QStringLiteral("my-cli")] = binPath;
        const Plan cliPlan = planner.plan(cliApp);
        QCOMPARE(cliPlan.origin, Origin::Local);
        QVERIFY(cliPlan.files.size() >= 2);
        QCOMPARE(cliPlan.files[0].path, cliDesktop);
        QCOMPARE(cliPlan.files[1].path, binPath);
        QCOMPARE(cliPlan.files[1].kind, QStringLiteral("Programme"));
    }

    void parityWithPythonUninstallPyRules() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString home = tmp.path();
        const PlannerEnvironment env = fakeEnv(home);

        // Nom accentué + extensions (.conf, rc, .json, .ini, .toml, .desktop) + préfixe id + protégés + <3
        // lettres.
        const QString desktopPath = writeFile(home + QStringLiteral("/sys/org.kde.editeur.desktop"));
        const QString matchConf = writeFile(home + QStringLiteral("/.config/editeur.conf"));
        const QString matchRc = writeFile(home + QStringLiteral("/.config/editeurrc"));
        const QString matchJson = writeFile(home + QStringLiteral("/.config/editeur.json"));
        const QString matchIni = writeFile(home + QStringLiteral("/.config/editeur.ini"));
        const QString matchToml = writeFile(home + QStringLiteral("/.config/editeur.toml"));
        const QString matchPrefix = makeDir(home + QStringLiteral("/.local/share/org.kde.editeur.plugins"));
        const QString matchDesktop =
            writeFile(home + QStringLiteral("/.local/share/applications/org.kde.editeur.desktop"));
        const QString matchDash = makeDir(home + QStringLiteral("/.cache/mon-editeur"));
        const QString matchNoSpace = makeDir(home + QStringLiteral("/.local/state/monediteur"));

        // Protégés : doivent être ignorés même si le nom correspondait.
        makeDir(home + QStringLiteral("/.config/keyrings"));
        makeDir(home + QStringLiteral("/.config/systemd"));
        writeFile(home + QStringLiteral("/.local/share/recently-used.xbel"));
        // Entrée qui ne correspond pas.
        writeFile(home + QStringLiteral("/.config/autre.conf"));

        App app;
        app.id = QStringLiteral("app:org.kde.editeur.desktop");
        app.desktopId = QStringLiteral("org.kde.editeur.desktop");
        app.name = QStringLiteral("Mon Éditeur");
        app.path = desktopPath;
        app.exec = QStringLiteral("/usr/bin/ed"); // 2 lettres → ignoré pour names (< 3)

        // Un fichier « ed.conf » ne doit PAS correspondre car exec_name fait 2 caractères.
        writeFile(home + QStringLiteral("/.config/ed.conf"));

        FakeCommandRunner runner;
        Planner planner(runner, env);
        const Plan plan = planner.plan(app);

        const auto found = pathKinds(plan);
        QCOMPARE(found.at(desktopPath), QStringLiteral("Application"));
        QCOMPARE(found.at(matchConf), QStringLiteral("Réglages"));
        QCOMPARE(found.at(matchRc), QStringLiteral("Réglages"));
        QCOMPARE(found.at(matchJson), QStringLiteral("Réglages"));
        QCOMPARE(found.at(matchIni), QStringLiteral("Réglages"));
        QCOMPARE(found.at(matchToml), QStringLiteral("Réglages"));
        QCOMPARE(found.at(matchPrefix), QStringLiteral("Données"));
        QCOMPARE(found.at(matchDesktop), QStringLiteral("Raccourci de lancement"));
        QCOMPARE(found.at(matchDash), QStringLiteral("Cache"));
        QCOMPARE(found.at(matchNoSpace), QStringLiteral("État"));
        QVERIFY(!found.contains(home + QStringLiteral("/.config/ed.conf")));
        QVERIFY(!found.contains(home + QStringLiteral("/.config/autre.conf")));
        QCOMPARE(found.size(), std::size_t{10});
    }

    void formatSizeAndAbbreviate() {
        QCOMPARE(Planner::formatSize(std::nullopt), QStringLiteral("…"));
        QCOMPARE(Planner::formatSize(0), QStringLiteral("0 octets"));
        QCOMPARE(Planner::formatSize(999), QStringLiteral("999 octets"));
        QCOMPARE(Planner::formatSize(1000), QStringLiteral("1,0 Ko"));
        QCOMPARE(Planner::formatSize(1500), QStringLiteral("1,5 Ko"));
        QCOMPARE(Planner::formatSize(2'500'000), QStringLiteral("2,5 Mo"));
        QCOMPARE(Planner::formatSize(3'200'000'000ULL), QStringLiteral("3,2 Go"));

        const QString home = QStringLiteral("/home/alice");
        QCOMPARE(Planner::abbreviatePath(home, home), QStringLiteral("~"));
        QCOMPARE(Planner::abbreviatePath(QStringLiteral("/home/alice/.config/foo"), home),
                 QStringLiteral("~/.config/foo"));
        QCOMPARE(Planner::abbreviatePath(QStringLiteral("/usr/share/foo"), home),
                 QStringLiteral("/usr/share/foo"));
    }

    void doubleConfirmationWindowAndReset() {
        using Clock = DoubleConfirmation::Clock;
        const auto t0 = Clock::time_point{};
        DoubleConfirmation confirm;

        QVERIFY(!confirm.press(QStringLiteral("uninstall"), t0));
        QVERIFY(confirm.isPending(QStringLiteral("uninstall"), t0 + std::chrono::milliseconds(1000)));
        // Seconde pression dans la fenêtre (2,5 s) → confirmée puis réinitialisée.
        QVERIFY(confirm.press(QStringLiteral("uninstall"), t0 + std::chrono::milliseconds(1000)));
        QVERIFY(!confirm.isPending(QStringLiteral("uninstall"), t0 + std::chrono::milliseconds(1001)));
        QVERIFY(!confirm.press(QStringLiteral("uninstall"), t0 + std::chrono::milliseconds(1100)));

        // Action différente réinitialise la fenêtre.
        confirm.reset();
        QVERIFY(!confirm.press(QStringLiteral("a"), t0));
        QVERIFY(!confirm.press(QStringLiteral("b"), t0 + std::chrono::milliseconds(500)));
        QVERIFY(confirm.press(QStringLiteral("b"), t0 + std::chrono::milliseconds(1000)));

        // Fenêtre expirée (2500 ms) → pas confirmée.
        confirm.reset();
        QVERIFY(!confirm.press(QStringLiteral("uninstall"), t0));
        QVERIFY(!confirm.press(QStringLiteral("uninstall"), t0 + std::chrono::milliseconds(2500)));
        QVERIFY(confirm.press(QStringLiteral("uninstall"), t0 + std::chrono::milliseconds(3000)));
    }

    void executorRecordsCommandsAndTrashesSelectedOnly() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString home = tmp.path();

        const QString flatpakDesktop =
            writeFile(home + QStringLiteral("/flatpak/exports/org.ex.App.desktop"));
        const QString flatpakData = makeDir(home + QStringLiteral("/.var/app/org.ex.App"));
        const QString flatpakCache = makeDir(home + QStringLiteral("/.cache/app"));

        // Flatpak : commande flatpak uninstall + corbeille uniquement sur les restes cochés, jamais le
        // .desktop.
        {
            Plan plan;
            plan.app.path = flatpakDesktop;
            plan.origin = Origin::Flatpak;
            plan.packageName = QStringLiteral("org.ex.App");
            plan.removeCommand = {QStringLiteral("flatpak"), QStringLiteral("uninstall"),
                                  QStringLiteral("-y"), QStringLiteral("--noninteractive"),
                                  QStringLiteral("org.ex.App")};
            plan.files = {
                Leftover{flatpakDesktop, 512, QStringLiteral("Application"), false},
                Leftover{flatpakData, 4096, QStringLiteral("Données Flatpak"), false},
                Leftover{flatpakCache, 1024, QStringLiteral("Cache"), false},
            };

            FakeCommandRunner runner;
            runner.responses[QStringLiteral("flatpak")] = CommandResult{0, {}, {}};
            RecordingTrasher trasher;
            Executor executor(runner, trasher);

            const ExecutionResult res = executor.execute(plan, {flatpakDesktop, flatpakData});
            QVERIFY(res.ok());
            QCOMPARE(res.done, 2);
            QCOMPARE(res.totalBytes, std::uint64_t{512 + 4096});
            QCOMPARE(runner.recorded.size(), std::size_t{1});
            QCOMPARE(runner.recorded[0].program, QStringLiteral("flatpak"));
            QCOMPARE(runner.recorded[0].args,
                     (QStringList{"uninstall", "-y", "--noninteractive", "org.ex.App"}));
            QCOMPARE(trasher.trashed, QStringList{flatpakData});

            // Si l'app est décochée, seul le reste coché va à la corbeille et flatpak uninstall n'est pas
            // appelé.
            runner.recorded.clear();
            trasher.trashed.clear();
            const ExecutionResult onlyLeftover = executor.execute(plan, {flatpakCache});
            QVERIFY(onlyLeftover.ok());
            QCOMPARE(onlyLeftover.done, 1);
            QVERIFY(runner.recorded.empty());
            QCOMPARE(trasher.trashed, QStringList{flatpakCache});
        }

        // Paquet système : rien n'est lancé en arrière-plan ; la commande est rendue pour le terminal,
        // le .desktop n'est pas mis à la corbeille.
        {
            const QString sysDesktop =
                writeFile(home + QStringLiteral("/usr/share/applications/foo.desktop"));
            const QString cfg = makeDir(home + QStringLiteral("/.config/foo"));
            Plan plan;
            plan.app.path = sysDesktop;
            plan.origin = Origin::Package;
            plan.packageManager = PackageManager::Pacman;
            plan.packageName = QStringLiteral("foo");
            plan.terminalCommand = {QStringLiteral("sudo"), QStringLiteral("pacman"), QStringLiteral("-Rns"),
                                    QStringLiteral("foo")};
            plan.files = {
                Leftover{sysDesktop, 512, QStringLiteral("Application"), false},
                Leftover{cfg, 2048, QStringLiteral("Réglages"), false},
            };

            FakeCommandRunner runner;
            RecordingTrasher trasher;
            Executor executor(runner, trasher);

            const ExecutionResult res = executor.execute(plan, {sysDesktop, cfg});
            QVERIFY(res.ok());
            QVERIFY(runner.recorded.empty());
            QCOMPARE(res.terminalCommand, plan.terminalCommand);
            QCOMPARE(res.done, 1);
            QCOMPARE(trasher.trashed, QStringList{cfg});

            // Application décochée : pas de commande terminal.
            const ExecutionResult keepApp = executor.execute(plan, {cfg});
            QVERIFY(keepApp.terminalCommand.isEmpty());
        }

        // App locale : tout passe à la corbeille (.desktop + binaire + restes), aucune commande lancée.
        {
            const QString localDesktop = writeFile(home + QStringLiteral("/local/app.desktop"));
            const QString localBin = writeFile(home + QStringLiteral("/local/app.bin"));
            Plan plan;
            plan.app.path = localDesktop;
            plan.origin = Origin::Local;
            plan.files = {
                Leftover{localDesktop, 512, QStringLiteral("Application"), false},
                Leftover{localBin, 4096, QStringLiteral("Programme"), false},
            };

            FakeCommandRunner runner;
            RecordingTrasher trasher;
            Executor executor(runner, trasher);

            const ExecutionResult res = executor.execute(plan, {localDesktop, localBin});
            QVERIFY(res.ok());
            QCOMPARE(res.done, 2);
            QVERIFY(runner.recorded.empty());
            QCOMPARE(trasher.trashed, (QStringList{localDesktop, localBin}));
        }
    }

    void uninstallModesRemoveHookAndDoubleConfirmationFlow() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString home = tmp.path();
        ScopedEnv envHome("HOME", home.toUtf8());
        ScopedEnv envCfg("XDG_CONFIG_HOME", (home + QStringLiteral("/.config")).toUtf8());
        ScopedEnv envData("XDG_DATA_HOME", (home + QStringLiteral("/.local/share")).toUtf8());
        ScopedEnv envState("XDG_STATE_HOME", (home + QStringLiteral("/.local/state")).toUtf8());
        ScopedEnv envCache("XDG_CACHE_HOME", (home + QStringLiteral("/.cache")).toUtf8());
        ScopedEnv envDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "fr_FR.UTF-8");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv language("LANGUAGE", {});

        const QString firefoxCfg = makeDir(home + QStringLiteral("/.config/firefox"));
        writeFile(firefoxCfg + QStringLiteral("/prefs.js"), QByteArray(4096, 'x'));

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);

        auto runner = std::make_shared<FakeCommandRunner>();
        runner->executables[QStringLiteral("pacman")] = QStringLiteral("/usr/bin/pacman");
        runner->responses[QStringLiteral("pacman")] = CommandResult{0, QStringLiteral("firefox\n"), {}};
        QList<QStringList> terminalRuns;
        auto trasher = std::make_shared<RecordingTrasher>();

        auto& controller = ctx.addService(std::make_unique<UninstallController>(
            ctx.service<AppIndex>(), ctx.launcher(), runner, trasher, fakeEnv(home)));
        controller.setAsync(false);
        QStringList quitApps;
        controller.setQuitAppHandler([&quitApps](const App& a) { quitApps.append(a.desktopId); });
        QStringList revealed;
        controller.setRevealHandler([&revealed](const QString& p) { revealed.append(p); });
        controller.setTerminalHandler([&terminalRuns](const QStringList& cmd) { terminalRuns.append(cmd); });
        QSignalSpy hides(&ctx.launcher(), &LauncherModel::requestHide);
        auto now = DoubleConfirmation::Clock::time_point{};
        controller.setClockNow([&now] { return now; });

        ctx.registries().addMode(new UninstallPickerMode(ctx.service<AppIndex>(), controller));
        ctx.registries().addMode(new UninstallFilesMode(controller));
        ctx.service<AppIndex>().setUninstallHandler(
            [&controller](const App& app) { controller.startUninstall(app); });

        // 1. ⇧ Suppr (Item::remove) sur Firefox depuis la recherche racine ouvre uninstallFiles.
        ctx.launcher().setQuery(QStringLiteral("fir"));
        const Item* first = ctx.launcher().selectedItem();
        QVERIFY(first != nullptr);
        QCOMPARE(first->id, QStringLiteral("app:firefox.desktop"));
        QVERIFY(first->remove.has_value());
        QCOMPARE(first->remove->title, QStringLiteral("Désinstaller"));

        ctx.launcher().activate(QStringLiteral("remove"));
        QCOMPARE(ctx.launcher().mode(), QStringLiteral("uninstallFiles"));
        QCOMPARE(ctx.launcher().placeholder(), QStringLiteral("Filtrer les fichiers…"));
        QCOMPARE(ctx.launcher().items()->rowCount(), 2);

        const Item* appRow = ctx.launcher().items()->at(0);
        const Item* cfgRow = ctx.launcher().items()->at(1);
        QCOMPARE(appRow->title, QStringLiteral("Firefox"));
        QCOMPARE(appRow->kind, ItemKind::App);
        QCOMPARE(appRow->checked, std::optional<bool>{true});
        QCOMPARE(appRow->primary.title, QStringLiteral("Garder"));
        QCOMPARE(cfgRow->title, QStringLiteral("firefox"));
        QCOMPARE(cfgRow->kind, ItemKind::Folder);
        QCOMPARE(cfgRow->checked, std::optional<bool>{true});

        // 2. Basculer un élément (↵) passe de coché à décoché (« Supprimer »).
        ctx.launcher().select(1);
        ctx.launcher().activate(QStringLiteral("primary"));
        QCOMPARE(ctx.launcher().items()->at(1)->checked, std::optional<bool>{false});
        QCOMPARE(ctx.launcher().items()->at(1)->primary.title, QStringLiteral("Supprimer"));

        // 3. Tab (complete) coche tout puis décoche tout.
        ctx.launcher().complete();
        QCOMPARE(ctx.launcher().items()->at(0)->checked, std::optional<bool>{true});
        QCOMPARE(ctx.launcher().items()->at(1)->checked, std::optional<bool>{true});
        ctx.launcher().complete();
        QCOMPARE(ctx.launcher().items()->at(0)->checked, std::optional<bool>{false});
        QCOMPARE(ctx.launcher().items()->at(1)->checked, std::optional<bool>{false});

        // Rien de coché → Ctrl ↵ affiche « Rien de coché » et n'exécute rien.
        ctx.launcher().activate(QStringLiteral("secondary"));
        QCOMPARE(ctx.launcher().flash(), QStringLiteral("Rien de coché"));
        QVERIFY(trasher->trashed.isEmpty());

        // Recocher tout avec Tab.
        ctx.launcher().complete();
        QCOMPARE(ctx.launcher().items()->at(0)->checked, std::optional<bool>{true});
        QCOMPARE(ctx.launcher().items()->at(1)->checked, std::optional<bool>{true});

        // 4. Tertiary révèle le fichier sans ouvrir de gestionnaire réel.
        ctx.launcher().select(1);
        ctx.launcher().activate(QStringLiteral("tertiary"));
        QCOMPARE(revealed, QStringList{firefoxCfg});

        // 5. Double confirmation : 1ère pression arme seulement, 2ème pression dans la fenêtre exécute.
        const std::size_t commandsBefore = runner->recorded.size();
        ctx.launcher().activate(QStringLiteral("secondary"));
        QCOMPARE(ctx.launcher().mode(), QStringLiteral("uninstallFiles"));
        QVERIFY(ctx.launcher().flash().contains(QStringLiteral("Encore")));
        QCOMPARE(runner->recorded.size(), commandsBefore);
        QVERIFY(trasher->trashed.isEmpty());

        now += std::chrono::milliseconds(1000);
        ctx.launcher().activate(QStringLiteral("secondary"));
        QCOMPARE(ctx.launcher().mode(), QStringLiteral("root"));
        QCOMPARE(quitApps, QStringList{QStringLiteral("firefox.desktop")});
        QCOMPARE(trasher->trashed, QStringList{firefoxCfg});
        QCOMPARE(runner->recorded.size(), commandsBefore);
        QCOMPARE(terminalRuns.size(), 1);
        QCOMPARE(terminalRuns[0].first(), QStringLiteral("sudo"));
        QCOMPARE(hides.size(), 1);
        QVERIFY(ctx.launcher().flash().contains(QStringLiteral("Firefox désinstallée")));
        QVERIFY(ctx.launcher().flash().contains(QStringLiteral("à la corbeille")));

        // 6. Filtrage dans uninstallFiles et mode picker « uninstall » → « uninstallFiles » → back().
        ctx.launcher().enter(QStringLiteral("uninstall"));
        QCOMPARE(ctx.launcher().mode(), QStringLiteral("uninstall"));
        QCOMPARE(ctx.launcher().placeholder(), QStringLiteral("Quelle application désinstaller ?"));
        ctx.launcher().setQuery(QStringLiteral("fir"));
        QVERIFY(ctx.launcher().items()->rowCount() >= 1);
        QCOMPARE(ctx.launcher().items()->at(0)->primary.title, QStringLiteral("Choisir"));
        ctx.launcher().activate(QStringLiteral("primary"));
        QCOMPARE(ctx.launcher().mode(), QStringLiteral("uninstallFiles"));
        ctx.launcher().setQuery(QStringLiteral("reglages"));
        QCOMPARE(ctx.launcher().items()->rowCount(), 1);
        QCOMPARE(ctx.launcher().items()->at(0)->title, QStringLiteral("firefox"));
        QVERIFY(ctx.launcher().back()); // efface la requête
        QCOMPARE(ctx.launcher().mode(), QStringLiteral("uninstallFiles"));
        QVERIFY(ctx.launcher().back()); // revient au picker
        QCOMPARE(ctx.launcher().mode(), QStringLiteral("uninstall"));
    }

    void asyncControllerFlowComputesPlanSizesAndExecutes() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString home = tmp.path();
        ScopedEnv envHome("HOME", home.toUtf8());
        ScopedEnv envCfg("XDG_CONFIG_HOME", (home + QStringLiteral("/.config")).toUtf8());
        ScopedEnv envData("XDG_DATA_HOME", (home + QStringLiteral("/.local/share")).toUtf8());
        ScopedEnv envState("XDG_STATE_HOME", (home + QStringLiteral("/.local/state")).toUtf8());
        ScopedEnv envCache("XDG_CACHE_HOME", (home + QStringLiteral("/.cache")).toUtf8());
        ScopedEnv envDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));

        const QString desktopPath =
            writeFile(home + QStringLiteral("/.local/share/applications/demo-async.desktop"));
        const QString cfgPath =
            writeFile(home + QStringLiteral("/.config/demo-async.conf"), QByteArray(4096, 'z'));

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);

        auto runner = std::make_shared<FakeCommandRunner>();
        auto trasher = std::make_shared<RecordingTrasher>();
        auto& controller = ctx.addService(std::make_unique<UninstallController>(
            ctx.service<AppIndex>(), ctx.launcher(), runner, trasher, fakeEnv(home)));
        controller.setQuitAppHandler([](const App&) {});
        ctx.registries().addMode(new UninstallFilesMode(controller));

        App app;
        app.id = QStringLiteral("app:demo-async.desktop");
        app.desktopId = QStringLiteral("demo-async.desktop");
        app.name = QStringLiteral("Demo Async");
        app.path = desktopPath;
        app.exec = QStringLiteral("/usr/bin/true");

        controller.startUninstall(app);
        QCOMPARE(ctx.launcher().flash(), QStringLiteral("Recherche des fichiers…"));
        QTRY_COMPARE_WITH_TIMEOUT(ctx.launcher().mode(), QStringLiteral("uninstallFiles"), 3000);
        QCOMPARE(ctx.launcher().items()->rowCount(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(controller.currentPlan().has_value() &&
                                     controller.currentPlan()->files[1].size.has_value(),
                                 3000);

        ctx.launcher().activate(QStringLiteral("secondary"));
        QVERIFY(trasher->trashed.isEmpty());
        ctx.launcher().activate(QStringLiteral("secondary"));
        QTRY_COMPARE_WITH_TIMEOUT(ctx.launcher().mode(), QStringLiteral("root"), 3000);
        QCOMPARE(trasher->trashed, (QStringList{desktopPath, cfgPath}));
        QVERIFY(runner->recorded.empty());
    }

    void registerUninstallAddsCommandAndModes() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);
        registerUninstall(ctx);

        QVERIFY(ctx.registries().mode(QStringLiteral("uninstall")) != nullptr);
        QVERIFY(ctx.registries().mode(QStringLiteral("uninstallFiles")) != nullptr);
        QVERIFY(static_cast<bool>(ctx.service<AppIndex>().uninstallHandler()));

        const auto& cmds = ctx.registries().commands();
        const auto it = std::ranges::find_if(
            cmds, [](const Command& c) { return c.id == QStringLiteral("cmd.uninstall"); });
        QVERIFY(it != cmds.end());
        QCOMPARE(it->title, QStringLiteral("Désinstaller une application"));
        QCOMPARE(it->subtitle, QStringLiteral("Supprime l'app et les fichiers de votre choix"));
        QVERIFY(it->suggested);
    }
};

QTEST_MAIN(UninstallPlannerTest)
#include "UninstallPlannerTest.moc"
