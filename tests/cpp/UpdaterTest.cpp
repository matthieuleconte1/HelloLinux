#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <memory>
#include <optional>

#include "core/settings.hpp"
#include "system/updater.hpp"

using hello::Release;
using hello::Settings;
using hello::Updater;
using hello::UpdaterConfig;

namespace {

constexpr auto CURRENT = "3.0.0-beta.1";

// Serveur HTTP minimal : une réponse par chemin, connexion fermée après chaque réponse.
class FakeGitHub : public QObject {
public:
    struct Reply {
        int status = 200;
        QByteArray body;
    };

    FakeGitHub() {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* socket = m_server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket] { serve(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        QVERIFY(m_server.listen(QHostAddress::LocalHost));
    }

    QString url(const QString& path) const {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(path);
    }
    void set(const QString& path, Reply reply) { m_replies.insert(path, std::move(reply)); }
    void close() { m_server.close(); }

private:
    void serve(QTcpSocket* socket) {
        QByteArray& buffer = m_buffers[socket];
        buffer += socket->readAll();
        if (!buffer.contains("\r\n\r\n")) return;
        const QList<QByteArray> line = buffer.left(buffer.indexOf("\r\n")).split(' ');
        const QString path = QString::fromLatin1(line.value(1));
        m_buffers.remove(socket);
        const Reply reply = m_replies.value(path, Reply{404, "not found"});
        QByteArray out = "HTTP/1.1 " + QByteArray::number(reply.status) +
                         " X\r\nContent-Length: " + QByteArray::number(reply.body.size()) +
                         "\r\nConnection: close\r\n\r\n" + reply.body;
        socket->write(out);
        socket->disconnectFromHost();
    }

    QTcpServer m_server;
    QHash<QString, Reply> m_replies;
    QHash<QTcpSocket*, QByteArray> m_buffers;
};

QJsonObject release(const QString& version, const QString& assetUrl, bool prerelease = false) {
    return QJsonObject{
        {"tag_name", "v" + version},
        {"html_url", "https://github.com/matthieuleconte1/HelloLinux/releases/tag/v" + version},
        {"draft", false},
        {"prerelease", prerelease},
        {"body", "Notes"},
        {"assets",
         QJsonArray{QJsonObject{{"name", Updater::assetName(version)}, {"browser_download_url", assetUrl}}}},
    };
}

void writeFile(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

struct ArchiveSpec {
    std::optional<QString> initVersion; // nullopt : pas de hello/__init__.py
    bool binHello = true;
    bool binExecutable = true;
    bool installSh = true;
};

// Hello-linux-<v>.tar.gz : un dossier racine Hello-linux-<v>/ comme ./install.sh dist.
QByteArray makeArchive(const QString& version, const ArchiveSpec& spec) {
    QTemporaryDir dir;
    const QString root = dir.path() + "/Hello-linux-" + version;
    QDir().mkpath(root);
    if (spec.initVersion)
        writeFile(root + "/hello/__init__.py", "__version__ = \"" + spec.initVersion->toUtf8() + "\"\n");
    if (spec.binHello) {
        writeFile(root + "/bin/hello", "#!/bin/sh\n");
        if (spec.binExecutable)
            QFile::setPermissions(root + "/bin/hello",
                                  QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
    if (spec.installSh) writeFile(root + "/install.sh", "#!/bin/sh\n");
    writeFile(root + "/README.md", "Hello\n");
    const QString archive = dir.path() + "/a.tar.gz";
    QProcess tar;
    tar.start("tar", {"-czf", archive, "-C", dir.path(), "Hello-linux-" + version});
    tar.waitForFinished();
    QFile f(archive);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

} // namespace

class UpdaterTest : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    std::unique_ptr<FakeGitHub> m_github;
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<Updater> m_updater;
    std::optional<QString> m_installed;

    QString dataDir() const { return m_dir.path() + "/data"; }

    void publish(const QJsonArray& releases) {
        m_github->set("/releases", {200, QJsonDocument(releases).toJson()});
    }

    void waitIdle() { QTRY_VERIFY_WITH_TIMEOUT(!m_updater->busy(), 10000); }

private slots:
    void init() {
        QVERIFY(m_dir.isValid());
        QDir(dataDir()).removeRecursively();
        QDir().mkpath(dataDir());
        writeFile(dataDir() + "/usage.json", "{\"keep\": 1}");
        m_github = std::make_unique<FakeGitHub>();
        m_settings = std::make_unique<Settings>(m_dir.path() + "/settings.json");
        m_settings->setValue("autoUpdateInstall", true);
        m_settings->setValue("updatePrereleases", true);
        m_updater = std::make_unique<Updater>(
            *m_settings, UpdaterConfig{QUrl(m_github->url("/releases")), dataDir() + "/app",
                                       dataDir() + "/updated.json", QString::fromLatin1(CURRENT)});
        m_installed.reset();
        m_updater->setInstaller([this](const QString& folder, const Release&) {
            m_installed = folder;
            return true;
        });
    }

    void cleanup() {
        m_updater.reset();
        m_settings.reset();
        m_github.reset();
    }

    void stagesValidArchive() {
        const QString v = "3.0.0-beta.2";
        m_github->set("/asset", {200, makeArchive(v, {.initVersion = v})});
        publish({release(v, m_github->url("/asset"), true)});
        m_updater->check();
        QTRY_VERIFY_WITH_TIMEOUT(m_installed.has_value(), 10000);

        const QString target = dataDir() + "/app/" + v;
        QCOMPARE(*m_installed, target);
        QVERIFY(QFileInfo(target + "/bin/hello").isExecutable());
        QVERIFY(QFileInfo(target + "/install.sh").isExecutable());
        QVERIFY(QFile::exists(target + "/hello/__init__.py"));
        QCOMPARE(QDir(dataDir() + "/app").entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
                 QStringList{v});
        // Rien d'autre touché : seuls app/<v> et le marqueur de mise à jour apparaissent.
        QCOMPARE(QDir(dataDir()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
                 (QStringList{"app", "updated.json", "usage.json"}));
        QFile usage(dataDir() + "/usage.json");
        QVERIFY(usage.open(QIODevice::ReadOnly));
        QCOMPARE(usage.readAll(), QByteArray("{\"keep\": 1}"));
        QFile markerFile(dataDir() + "/updated.json");
        QVERIFY(markerFile.open(QIODevice::ReadOnly));
        const QJsonObject marker = QJsonDocument::fromJson(markerFile.readAll()).object();
        QCOMPARE(marker.value("from").toString(), QString::fromLatin1(CURRENT));
        QCOMPARE(marker.value("to").toString(), v);
    }

    void rejectsMissingInitPy() {
        const QString v = "3.0.0-beta.2";
        m_github->set("/asset", {200, makeArchive(v, {.initVersion = std::nullopt})});
        publish({release(v, m_github->url("/asset"))});
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Failed, 10000);
        QCOMPARE(m_updater->error(), QStringLiteral("L'archive ne contient pas Hello."));
        QVERIFY(!m_installed);
        QVERIFY(!QFile::exists(dataDir() + "/app/" + v));
    }

    void rejectsMissingBinary() {
        const QString v = "3.0.0-beta.2";
        m_github->set("/asset", {200, makeArchive(v, {.initVersion = v, .binHello = false})});
        publish({release(v, m_github->url("/asset"))});
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Failed, 10000);
        QCOMPARE(m_updater->error(), QStringLiteral("L'archive ne contient pas Hello."));
        QVERIFY(!m_installed);
    }

    void rejectsNonExecutableBinary() {
        const QString v = "3.0.0-beta.2";
        m_github->set("/asset", {200, makeArchive(v, {.initVersion = v, .binExecutable = false})});
        publish({release(v, m_github->url("/asset"))});
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Failed, 10000);
        QCOMPARE(m_updater->error(), QStringLiteral("L'archive ne contient pas Hello."));
        QVERIFY(!m_installed);
        QVERIFY(!QFile::exists(dataDir() + "/app/" + v));
    }

    void rejectsWrongVersion() {
        const QString v = "3.0.0-beta.2";
        m_github->set("/asset", {200, makeArchive(v, {.initVersion = QStringLiteral("3.0.0-beta.3")})});
        publish({release(v, m_github->url("/asset"))});
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Failed, 10000);
        QCOMPARE(m_updater->error(),
                 QStringLiteral("L'archive contient la version 3.0.0-beta.3, pas la 3.0.0-beta.2."));
        QVERIFY(!m_installed);
        QVERIFY(!QFile::exists(dataDir() + "/app/" + v));
    }

    void rejectsOlder() {
        m_github->set("/asset", {200, makeArchive("2.1.4", {.initVersion = QStringLiteral("2.1.4")})});
        publish({release("2.1.4", m_github->url("/asset"))});
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::UpToDate, 10000);
        QVERIFY(!m_updater->pending());
        QVERIFY(!m_installed);
        QVERIFY(!m_updater->updateItem());
    }

    void ignoresPrereleaseWhenOff() {
        m_settings->setValue("updatePrereleases", false);
        m_settings->setValue("autoUpdateInstall", false);
        publish({release("3.0.0-beta.2", m_github->url("/asset"), true),
                 release("2.1.4", m_github->url("/old"), false)});
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::UpToDate, 10000);
        QVERIFY(!m_updater->pending());

        m_settings->setValue("updatePrereleases", true);
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Available, 10000);
        QCOMPARE(m_updater->pending()->version, QStringLiteral("3.0.0-beta.2"));
        QVERIFY(!m_installed);
        const auto item = m_updater->updateItem();
        QVERIFY(item);
        QCOMPARE(item->title, QStringLiteral("Hello 3.0.0-beta.2 est disponible"));
        QCOMPARE(item->section, QStringLiteral("Mise à jour"));
        QCOMPARE(item->subtitle, QStringLiteral("Tu as la 3.0.0-beta.1 · ↵ installe et relance Hello"));
    }

    void networkErrorKeepsCurrent() {
        m_github->close();
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Failed, 10000);
        QVERIFY(!m_updater->error().isEmpty());
        QVERIFY(!m_updater->pending());
        QVERIFY(!m_installed);
        QVERIFY(!QFile::exists(dataDir() + "/app"));
    }

    void downloadErrorKeepsCurrent() {
        const QString v = "3.0.0-beta.2";
        m_github->set("/asset", {500, "boom"});
        publish({release(v, m_github->url("/asset"))});
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Failed, 10000);
        QVERIFY(!m_installed);
        QVERIFY(!QFile::exists(dataDir() + "/app/" + v));
        const auto item = m_updater->updateItem();
        QVERIFY(item);
        QVERIFY(item->subtitle->startsWith(QStringLiteral("Échec : ")));
        QVERIFY(item->subtitle->endsWith(QStringLiteral(" · ↵ pour réessayer")));
    }

    void waitsUntilReady() {
        const QString v = "3.0.0-beta.2";
        m_github->set("/asset", {200, makeArchive(v, {.initVersion = v})});
        publish({release(v, m_github->url("/asset"))});
        bool busy = true;
        m_updater->addBusyCheck([&busy] { return busy; });
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Available, 10000);
        QTest::qWait(200);
        QVERIFY(!m_installed);
        busy = false;
        m_updater->retryNow();
        QTRY_VERIFY_WITH_TIMEOUT(m_installed.has_value(), 10000);
    }

    void arrivedReadsMarkerOnce() {
        const QString marker = dataDir() + "/updated.json";
        writeFile(marker, "{\"from\": \"2.1.4\", \"to\": \"3.0.0-beta.1\", \"page\": \"https://x\"}");
        const auto info = Updater::arrived(marker, QString::fromLatin1(CURRENT));
        QVERIFY(info);
        QCOMPARE(info->value("from").toString(), QStringLiteral("2.1.4"));
        QVERIFY(!QFile::exists(marker));
        QVERIFY(!Updater::arrived(marker, QString::fromLatin1(CURRENT)));
        writeFile(marker, "{\"from\": \"2.1.4\", \"to\": \"9.9.9\"}");
        QVERIFY(!Updater::arrived(marker, QString::fromLatin1(CURRENT)));
    }

    void newestSkipsDraftsAndMissingAssets() {
        QJsonObject draft = release("9.0.0", "http://x/a");
        draft["draft"] = true;
        QJsonObject noAsset = release("8.0.0", "http://x/b");
        noAsset["assets"] = QJsonArray{};
        const QJsonArray list{draft, noAsset, release("7.0.0", "http://x/c")};
        const auto found = Updater::newest(QJsonDocument(list), false);
        QVERIFY(found);
        QCOMPARE(found->version, QStringLiteral("7.0.0"));
        QCOMPARE(found->asset, QStringLiteral("http://x/c"));
        QVERIFY(!Updater::newest(QJsonDocument(QJsonObject{}), true));
    }
};

QTEST_GUILESS_MAIN(UpdaterTest)
#include "UpdaterTest.moc"
