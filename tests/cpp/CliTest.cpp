#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <memory>

#include "system/single_instance.hpp"

using hello::CliRequest;
using hello::SingleInstance;

namespace {

constexpr auto HOLD_NAME = "--hold-name";
constexpr auto HOLD_FROZEN = "--hold-frozen";

bool serviceRegistered() {
    return QDBusConnection::sessionBus().interface()->isServiceRegistered(
        QString::fromLatin1(SingleInstance::SERVICE));
}

} // namespace

// Tourne sur un bus de session privé (`dbus-run-session`, voir tests/cpp/CMakeLists.txt) : jamais sur le bus
// de l'utilisateur, où une vraie Hello pourrait tenir le nom.
class CliTest : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    QProcessEnvironment helloEnv() const {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("QT_QPA_PLATFORM", "offscreen");
        env.insert("XDG_CONFIG_HOME", m_dir.path() + "/config");
        env.insert("XDG_DATA_HOME", m_dir.path() + "/data");
        // Ni kglobalaccel ni portail : rien à enregistrer dans la configuration réelle.
        env.insert("XDG_CURRENT_DESKTOP", "");
        env.insert("QT_LOGGING_RULES", "hello.cli.debug=true");
        env.insert("QT_FORCE_STDERR_LOGGING", "1");
        return env;
    }

    int runHello(const QStringList& args, qint64* elapsedMs = nullptr) {
        QProcess second;
        second.setProcessEnvironment(helloEnv());
        QElapsedTimer timer;
        timer.start();
        second.start(QStringLiteral(HELLO_BINARY), args);
        if (!second.waitForFinished(10000)) return -1;
        if (elapsedMs) *elapsedMs = timer.elapsed();
        return second.exitStatus() == QProcess::NormalExit ? second.exitCode() : -2;
    }

private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsEmpty("HELLO_TEST_PRIVATE_BUS"))
            QSKIP("Bus de session privé requis : lancer par ctest (dbus-run-session).");
        QVERIFY(QDBusConnection::sessionBus().isConnected());
        QVERIFY(m_dir.isValid());
        QDir().mkpath(m_dir.path() + "/config/hello");
        QFile settings(m_dir.path() + "/config/hello/settings.json");
        QVERIFY(settings.open(QIODevice::WriteOnly));
        // Jamais de vraie requête vers GitHub depuis un test.
        settings.write("{\n \"onboarded\": true,\n \"autoUpdateCheck\": false\n}\n");
    }

    void requestRoundTrip() {
        const auto roundTrip = [](const CliRequest& r) { return CliRequest::parse(r.toArguments()); };
        QCOMPARE(CliRequest::parse({}).action, CliRequest::Action::Show);
        QCOMPARE(CliRequest::parse({"--toggle"}).action, CliRequest::Action::Toggle);
        QCOMPARE(CliRequest::parse({"--quit", "--toggle"}).action, CliRequest::Action::Quit);
        QCOMPARE(CliRequest::parse({"--background"}).action, CliRequest::Action::Background);
        const CliRequest show = CliRequest::parse({"--show", "emoji"});
        QCOMPARE(show.action, CliRequest::Action::Show);
        QCOMPARE(show.mode, QStringLiteral("emoji"));
        QCOMPARE(roundTrip(show).mode, QStringLiteral("emoji"));
        const CliRequest query = CliRequest::parse({"--query", "cd ~/"});
        QCOMPARE(query.query, QStringLiteral("cd ~/"));
        QCOMPARE(roundTrip(query).query, QStringLiteral("cd ~/"));
        QCOMPARE(roundTrip(CliRequest::parse({"-t"})).action, CliRequest::Action::Toggle);
    }

    void secondInstanceForwards() {
        QVERIFY(!serviceRegistered());
        QProcess first;
        first.setProcessEnvironment(helloEnv());
        first.setProcessChannelMode(QProcess::SeparateChannels);
        first.start(QStringLiteral(HELLO_BINARY), {"--background"});
        QVERIFY(first.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(serviceRegistered(), 10000);

        qint64 elapsed = 0;
        QCOMPARE(runHello({"--toggle"}, &elapsed), 0);
        QVERIFY2(elapsed < 1000, qPrintable(QString("deuxième instance : %1 ms").arg(elapsed)));

        QByteArray log;
        QTRY_VERIFY_WITH_TIMEOUT((log += first.readAllStandardError()).contains("commande : --toggle"), 5000);
        QCOMPARE(first.state(), QProcess::Running);

        QCOMPARE(runHello({"--quit"}), 0);
        QVERIFY(first.waitForFinished(5000));
        QCOMPARE(first.exitStatus(), QProcess::NormalExit);
        QCOMPARE(first.exitCode(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(!serviceRegistered(), 5000);
    }

    void quitWithoutInstanceDoesNothing() {
        QVERIFY(!serviceRegistered());
        QCOMPARE(runHello({"--quit"}), 0);
        QVERIFY(!serviceRegistered());
    }

    // La Hello 2.1 (GApplication) tient le nom sans connaître l'interface Cli : elle est arrêtée et
    // remplacée.
    void staleOwnerIsReplaced() {
        QVERIFY(!serviceRegistered());
        QProcess holder;
        holder.start(QCoreApplication::applicationFilePath(), {QString::fromLatin1(HOLD_NAME)});
        QVERIFY(holder.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(serviceRegistered(), 5000);

        SingleInstance instance;
        QElapsedTimer timer;
        timer.start();
        const SingleInstance::Claim claim = instance.claim(QDBusConnection::sessionBus(), {"--toggle"});
        QCOMPARE(claim.outcome, SingleInstance::Outcome::Primary);
        QVERIFY(instance.claimed());
        QVERIFY(timer.elapsed() < 3000);
        QVERIFY(holder.waitForFinished(2000));
        QCOMPARE(holder.exitStatus(), QProcess::CrashExit);
        QCOMPARE(QDBusConnection::sessionBus()
                     .interface()
                     ->serviceOwner(QString::fromLatin1(SingleInstance::SERVICE))
                     .value(),
                 QDBusConnection::sessionBus().baseService());
    }

    // Une instance qui tient le nom mais ne répond plus (figée) n'est pas tuée : la deuxième abandonne.
    void frozenOwnerIsKept() {
        QVERIFY(!serviceRegistered());
        QProcess holder;
        holder.start(QCoreApplication::applicationFilePath(), {QString::fromLatin1(HOLD_FROZEN)});
        QVERIFY(holder.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(serviceRegistered(), 5000);

        SingleInstance instance;
        const SingleInstance::Claim claim = instance.claim(QDBusConnection::sessionBus(), {"--toggle"});
        QCOMPARE(claim.outcome, SingleInstance::Outcome::Failed);
        QCOMPARE(claim.code, 1);
        QVERIFY(!instance.claimed());
        QCOMPARE(holder.state(), QProcess::Running);
        holder.kill();
        QVERIFY(holder.waitForFinished(2000));
        QTRY_VERIFY_WITH_TIMEOUT(!serviceRegistered(), 5000);
    }

    void commandEmitsSignal() {
        SingleInstance instance;
        QSignalSpy spy(&instance, &SingleInstance::commandReceived);
        QCOMPARE(instance.Command({"--show", "clipboard"}), 0);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toStringList(), (QStringList{"--show", "clipboard"}));
    }
};

int main(int argc, char* argv[]) {
    if (argc > 1 && QByteArrayView(argv[1]) == HOLD_NAME) {
        // Imite la Hello 2.1 : tient le nom, sans objet Cli.
        QCoreApplication app(argc, argv);
        if (!QDBusConnection::sessionBus().registerService(QString::fromLatin1(SingleInstance::SERVICE)))
            return 3;
        return QCoreApplication::exec();
    }
    if (argc > 1 && QByteArrayView(argv[1]) == HOLD_FROZEN) {
        // Tient le nom puis ne traite plus aucun message (boucle d'événements bloquée).
        QCoreApplication app(argc, argv);
        if (!QDBusConnection::sessionBus().registerService(QString::fromLatin1(SingleInstance::SERVICE)))
            return 3;
        for (;;)
            QThread::sleep(std::chrono::seconds(1));
    }
    QCoreApplication app(argc, argv);
    CliTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "CliTest.moc"
