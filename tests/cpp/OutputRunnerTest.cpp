#include <QCoreApplication>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <cerrno>
#include <csignal>

#include "core/application_context.hpp"
#include "core/desktop_actions.hpp"
#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "core/settings.hpp"
#include "features/shell/output_host.hpp"
#include "features/shell/register_shell.hpp"
#include "features/shell/shell_history.hpp"
#include "features/shell/shell_run.hpp"
#include "features/shell/shell_utils.hpp"
#include "features/shell/terminal_buffer.hpp"
#include "register.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

using namespace hello;

namespace {

bool isDeadOrZombie(pid_t pid) {
    if (::kill(pid, 0) == -1 && errno == ESRCH) return true;
    QFile status(QStringLiteral("/proc/%1/status").arg(pid));
    if (!status.open(QIODevice::ReadOnly)) return true;
    const QByteArray data = status.readAll();
    return data.contains("State:\tZ") || data.contains("State:\tX");
}

// Diagnostic d'échec : état, groupe et session du processus, et le shell réel derrière /bin/sh.
QByteArray procInfo(pid_t pid) {
    QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
    QByteArray info = stat.open(QIODevice::ReadOnly) ? stat.readAll().trimmed() : QByteArray("absent");
    QFile status(QStringLiteral("/proc/%1/status").arg(pid));
    if (status.open(QIODevice::ReadOnly)) {
        for (const QByteArray& line : status.readAll().split('\n'))
            if (line.startsWith("PPid") || line.startsWith("Sig") || line.startsWith("NSpgid"))
                info += " | " + line;
    }
    info += " | /bin/sh -> " + QFile::symLinkTarget(QStringLiteral("/bin/sh")).toUtf8();
    info += " | test pgrp " + QByteArray::number(::getpgrp());
    return info;
}

class StubDesktop : public DesktopActions {
public:
    QString userShell() const override { return QStringLiteral("/bin/sh"); }
    QString terminalName() const override { return QStringLiteral("XTerm"); }
    std::optional<EditorInfo> editor() const override { return std::nullopt; }
    QString fileManagerName() const override { return QStringLiteral("Dolphin"); }
    void openPath(const QString&) override {}
    void openUri(const QString&) override {}
    void reveal(const QStringList&) override {}
    void runInTerminal(const std::optional<QString>& command, const QString&) override {
        terminalCommands << command.value_or(QString());
    }
    void openWithEditor(const QString&) override {}

    QStringList terminalCommands;
};

} // namespace

class OutputRunnerTest : public QObject {
    Q_OBJECT

private slots:
    void terminalBufferColorsProgressAndSplitEscape() {
        TerminalBuffer buf;
        buf.feed(QStringLiteral("\x1b[1;32mvert\x1b[0m normal\n10%\r50%\r100%\n"));
        QCOMPARE(buf.plainText(), QStringLiteral("vert normal\n100%\n"));
        QVERIFY(!buf.lines().empty());
        QVERIFY(!buf.lines()[0].empty());
        const TermStyle expected{.fg = 2, .bold = true};
        QCOMPARE(buf.lines()[0][0].style, expected);
        QVERIFY(buf.toRichText().contains(QStringLiteral("font-weight:bold")));

        TerminalBuffer split;
        split.feed(QStringLiteral("a\x1b[3"));
        split.feed(QStringLiteral("8;2;255;0;0mb"));
        QCOMPARE(split.plainText(), QStringLiteral("ab"));
        QCOMPARE(split.lines()[0][1].style.fg, TermColor(TermRgb{255, 0, 0}));
        QCOMPARE(termColorHex(split.lines()[0][1].style.fg), QStringLiteral("#ff0000"));
    }

    void shellRunInPtyPreservesAnsiColors() {
        ShellRun run(QStringLiteral("printf '\\033[31mrouge\\033[0m ok'"), QStringLiteral("/bin/sh"),
                     qEnvironmentVariable("PATH"), false, 80);
        QSignalSpy finishedSpy(&run, &ShellRun::finished);
        run.start();
        QVERIFY(finishedSpy.wait(5000));
        QCOMPARE(run.status(), std::optional<int>{0});
        QCOMPARE(run.output().trimmed(), QStringLiteral("rouge ok"));
        QVERIFY(!run.buffer().lines().empty());
        QVERIFY(!run.buffer().lines()[0].empty());
        QCOMPARE(run.buffer().lines()[0][0].style.fg, TermColor(1));
    }

    void cancelKillsEntireProcessGroup() {
        QTemporaryDir tmp;
        const QString pidFile = tmp.filePath(QStringLiteral("child.pid"));
        const QString cmd = QStringLiteral("sleep 30 & echo $! > '%1'; wait").arg(pidFile);

        ShellRun run(cmd, QStringLiteral("/bin/sh"), qEnvironmentVariable("PATH"), false, 80);
        QSignalSpy finishedSpy(&run, &ShellRun::finished);
        run.start();

        // Attend que le sous-processus ait écrit son PID.
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(pidFile) && QFile(pidFile).size() > 0, 3000);
        QFile f(pidFile);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const int childPid = QString::fromUtf8(f.readAll()).trimmed().toInt();
        QVERIFY(childPid > 0);
        QVERIFY(!isDeadOrZombie(static_cast<pid_t>(childPid)));

        run.cancel();
        QVERIFY(finishedSpy.wait(3000));
        QVERIFY(!run.running());

        // Le sous-processus du même groupe doit avoir été tué (disparu ou zombie en attente de PID 1).
        QTRY_VERIFY2_WITH_TIMEOUT(isDeadOrZombie(static_cast<pid_t>(childPid)),
                                  procInfo(static_cast<pid_t>(childPid)).constData(), 2000);

        // Une fois le run terminé, plus aucun groupe n'est visé : le destructeur ne doit rien tuer
        // (le numéro du groupe a pu être recyclé par un autre processus).
        QCOMPARE(run.processGroup(), pid_t{-1});
    }

    void ctrlCAndCtrlRGoThroughTheLauncherKeyPath() {
        // Le champ de recherche garde le focus et avale Ctrl C (copie) : l'arrêt passe par
        // Launcher.handleKey, appelé par Panel.handleKey avant tout le reste.
        QTemporaryDir tmp;
        Settings settings(tmp.filePath(QStringLiteral("settings.json")));
        Registries registries;
        LauncherModel launcher(registries);
        StubDesktop desktop;
        ShellPathCache pathCache;
        ShellHistory history(tmp.filePath(QStringLiteral("shell_history.json")), settings, tmp.path());
        OutputHost host(launcher, settings, desktop, history, pathCache);
        registries.addMode(new OutputMode(host));

        QVERIFY(!launcher.handleKey(Qt::Key_C, Qt::ControlModifier)); // racine : rien à faire

        host.startRun(QStringLiteral("sleep 30"));
        QCOMPARE(launcher.mode(), QStringLiteral("output"));
        QTRY_VERIFY_WITH_TIMEOUT(host.running(), 3000);
        QVERIFY(!launcher.handleKey(Qt::Key_C, Qt::NoModifier)); // un « c » tapé reste du texte
        QVERIFY(launcher.handleKey(Qt::Key_C, Qt::ControlModifier));
        QTRY_VERIFY_WITH_TIMEOUT(host.finished(), 5000);

        QVERIFY(launcher.handleKey(Qt::Key_R, Qt::ControlModifier));
        QTRY_VERIFY_WITH_TIMEOUT(host.running(), 3000);
        host.cancel();
        QTRY_VERIFY_WITH_TIMEOUT(host.finished(), 5000);
    }

    void outputModeCopyTerminalAndBackActions() {
        QTemporaryDir tmp;
        Settings settings(tmp.filePath(QStringLiteral("settings.json")));
        Registries registries;
        LauncherModel launcher(registries);
        StubDesktop desktop;
        ShellPathCache pathCache;
        ShellHistory history(tmp.filePath(QStringLiteral("shell_history.json")), settings, tmp.path());
        OutputHost host(launcher, settings, desktop, history, pathCache);
        registries.addMode(new OutputMode(host));

        host.startRun(QStringLiteral("echo salut_hello"));
        QCOMPARE(launcher.mode(), QStringLiteral("output"));
        QTRY_VERIFY_WITH_TIMEOUT(host.finished(), 5000);
        QCOMPARE(host.succeeded(), true);

        QSignalSpy copySpy(&launcher, &LauncherModel::copyRequested);
        launcher.activate(QStringLiteral("primary"));
        QCOMPARE(copySpy.count(), 1);
        QVERIFY(copySpy.first().first().toString().contains(QStringLiteral("salut_hello")));
        QCOMPARE(launcher.flash(), QStringLiteral("Sortie copiée"));

        QSignalSpy hideSpy(&launcher, &LauncherModel::requestHide);
        launcher.activate(QStringLiteral("secondary"));
        QCOMPARE(hideSpy.count(), 1);
        QCOMPARE(desktop.terminalCommands, QStringList{QStringLiteral("echo salut_hello")});

        QVERIFY(launcher.back());
        QCOMPARE(launcher.mode(), QStringLiteral("root"));
    }

    void qmlFeatureViewsLoadWithoutWarnings() {
        QTemporaryDir tmp;
        qputenv("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        qputenv("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());

        ApplicationContext ctx;
        registerAll(ctx);

        QList<QQmlError> warnings;
        connect(&ctx.engine(), &QQmlEngine::warnings, this,
                [&warnings](const QList<QQmlError>& errs) { warnings.append(errs); });

        for (const QString& modeId : {QStringLiteral("output"), QStringLiteral("stats")}) {
            Mode* mode = ctx.registries().mode(modeId);
            QVERIFY(mode != nullptr);
            QVERIFY(!mode->view().isEmpty());
            QQmlComponent comp(&ctx.engine(), mode->view());
            QVERIFY2(comp.status() == QQmlComponent::Ready, qPrintable(comp.errorString()));
            QObject* obj = comp.create();
            QVERIFY2(obj != nullptr, qPrintable(comp.errorString()));
            obj->deleteLater();
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY2(warnings.isEmpty(),
                 qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
    }
};

QTEST_MAIN(OutputRunnerTest)
#include "OutputRunnerTest.moc"
