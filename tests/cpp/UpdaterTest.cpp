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
#include <functional>
#include <memory>
#include <optional>
#include <sys/stat.h>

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
    // Ajouts dans la racine avant l'archivage (liens symboliques…).
    std::function<void(const QString& root)> extra = {};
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
    if (spec.extra) spec.extra(root);
    const QString archive = dir.path() + "/a.tar.gz";
    QProcess tar;
    tar.start("tar", {"-czf", archive, "-C", dir.path(), "Hello-linux-" + version});
    tar.waitForFinished();
    QFile f(archive);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

// Un dossier Hello valide tel que tar le laisse, pour appeler Updater::stage directement.
void makeTree(const QString& root, const QString& version) {
    writeFile(root + "/hello/__init__.py", "__version__ = \"" + version.toUtf8() + "\"\n");
    writeFile(root + "/bin/hello", "#!/bin/sh\n");
    QFile::setPermissions(root + "/bin/hello",
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    writeFile(root + "/install.sh", "#!/bin/sh\n");
}

constexpr auto PRIVATE = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
// Ce qu'un chmod 0755 ajouterait à un fichier 0600.
constexpr auto OPENED = QFileDevice::ExeOwner | QFileDevice::ReadOther | QFileDevice::ExeOther;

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

    // Essai de migration local (scripts/test-migration.sh) : l'API des releases peut être remplacée, mais
    // seulement par une adresse de la boucle locale (http ou https) ; toute autre valeur est ignorée.
    void defaultConfigReleasesUrlOverride_data() {
        QTest::addColumn<QString>("value");
        QTest::addColumn<bool>("accepted");
        QTest::newRow("127.0.0.1") << QStringLiteral("http://127.0.0.1:8765/releases") << true;
        QTest::newRow("localhost https") << QStringLiteral("https://localhost/releases.json") << true;
        QTest::newRow("::1") << QStringLiteral("http://[::1]:9000/r") << true;
        QTest::newRow("hôte distant") << QStringLiteral("https://example.org/releases") << false;
        QTest::newRow("file") << QStringLiteral("file:///tmp/releases.json") << false;
        QTest::newRow("ftp local") << QStringLiteral("ftp://127.0.0.1/releases") << false;
        QTest::newRow("faux localhost") << QStringLiteral("http://localhost.example.org/r") << false;
        QTest::newRow("autre 127/8") << QStringLiteral("http://127.0.0.2/r") << false;
        QTest::newRow("illisible") << QStringLiteral("http://[::1/r") << false;
    }

    void defaultConfigReleasesUrlOverride() {
        QFETCH(QString, value);
        QFETCH(bool, accepted);
        const QUrl github("https://api.github.com/repos/matthieuleconte1/HelloLinux/releases?per_page=15");
        qunsetenv("HELLO_UPDATE_RELEASES_URL");
        QCOMPARE(Updater::defaultConfig().releasesUrl, github);
        qputenv("HELLO_UPDATE_RELEASES_URL", value.toUtf8());
        QCOMPARE(Updater::defaultConfig().releasesUrl, accepted ? QUrl(value) : github);
        qunsetenv("HELLO_UPDATE_RELEASES_URL");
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

    // Préversions désactivées après coup : la vérification suivante revient « à jour » et l'item
    // obsolète disparaît au lieu de rester installable.
    void upToDateClearsPending() {
        m_settings->setValue("autoUpdateInstall", false);
        publish({release("3.0.0-beta.2", m_github->url("/asset"), true)});
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Available, 10000);
        m_settings->setValue("updatePrereleases", false);
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::UpToDate, 10000);
        QVERIFY(!m_updater->pending());
        QVERIFY(!m_updater->updateItem());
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

    // Une archive qui dépasse la limite configurée est refusée avant toute extraction.
    void rejectsOversizedArchive() {
        const QString v = "3.0.0-beta.2";
        const QByteArray archive = makeArchive(v, {.initVersion = v});
        QVERIFY(archive.size() > 64);
        m_github->set("/asset", {200, archive});
        publish({release(v, m_github->url("/asset"))});
        UpdaterConfig cfg{QUrl(m_github->url("/releases")), dataDir() + "/app", dataDir() + "/updated.json",
                          QString::fromLatin1(CURRENT), 64};
        m_updater = std::make_unique<Updater>(*m_settings, cfg);
        m_updater->setInstaller([this](const QString& folder, const Release&) {
            m_installed = folder;
            return true;
        });
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Failed, 10000);
        QVERIFY(!m_installed);
        QVERIFY(!QFile::exists(dataDir() + "/app/" + v));
        QCOMPARE(QDir(dataDir() + "/app").entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
                 QStringList{});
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

    // Un lien symbolique dans l'archive (absolu ou en ../) : refusée, et sa cible n'est ni rendue exécutable
    // ni déplacée (équivalent du filter="data" de la 2.1).
    void rejectsEscapingSymlink_data() {
        QTest::addColumn<QString>("link");
        QTest::addColumn<bool>("absolute");
        QTest::newRow("install.sh absolu") << QStringLiteral("install.sh") << true;
        QTest::newRow("bin/hello absolu") << QStringLiteral("bin/hello") << true;
        QTest::newRow("docs en ../") << QStringLiteral("docs") << false;
    }

    void rejectsEscapingSymlink() {
        QFETCH(QString, link);
        QFETCH(bool, absolute);
        const QString v = "3.0.0-beta.2";
        const QString victim = m_dir.path() + "/victim";
        writeFile(victim, "secret\n");
        QVERIFY(QFile::setPermissions(victim, PRIVATE));
        m_github->set("/asset", {200, makeArchive(v, {.initVersion = v, .extra = [&](const QString& root) {
                                                          QFile::remove(root + u'/' + link);
                                                          const QString target =
                                                              absolute ? victim
                                                                       : QStringLiteral("../../../victim");
                                                          QVERIFY(QFile::link(target, root + u'/' + link));
                                                      }})});
        publish({release(v, m_github->url("/asset"))});
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Failed, 10000);
        QVERIFY(!m_installed);
        QVERIFY(!QFile::exists(dataDir() + "/app/" + v));
        QCOMPARE(QFile::permissions(victim) & OPENED, QFileDevice::Permissions{});
    }

    // Archive piégée : un lien vers un dossier extérieur, puis un fichier écrit « à travers » ce lien. La
    // liste des entrées est contrôlée avant toute extraction : rien n'est écrit hors du dossier de travail.
    void rejectsWriteThroughSymlinkBeforeExtracting_data() {
        QTest::addColumn<bool>("absolute");
        QTest::newRow("lien absolu") << true;
        QTest::newRow("lien en ../") << false;
    }

    void rejectsWriteThroughSymlinkBeforeExtracting() {
        QFETCH(bool, absolute);
        const QString v = "3.0.0-beta.2";
        const QString outside = m_dir.path() + "/outside";
        QDir(outside).removeRecursively();
        QVERIFY(QDir().mkpath(outside));
        QTemporaryDir src;
        const QString name = "Hello-linux-" + v;
        makeTree(src.path() + "/a/" + name, v);
        // Depuis appDir/.update-XXXXXX/staged/Hello-linux-<v>/ : quatre niveaux jusqu'à m_dir.
        QVERIFY(QFile::link(absolute ? outside : QStringLiteral("../../../../outside"),
                            src.path() + "/a/" + name + "/evil"));
        writeFile(src.path() + "/b/" + name + "/evil/pwned", "pwned\n");
        const QString tarPath = src.path() + "/t.tar";
        QProcess tar;
        tar.start("tar", {"-cf", tarPath, "-C", src.path() + "/a", name});
        QVERIFY(tar.waitForFinished() && tar.exitCode() == 0);
        tar.start("tar", {"-rf", tarPath, "-C", src.path() + "/b", name + "/evil/pwned"});
        QVERIFY(tar.waitForFinished() && tar.exitCode() == 0);
        tar.start("gzip", {"-kf", tarPath});
        QVERIFY(tar.waitForFinished() && tar.exitCode() == 0);
        QFile gz(tarPath + ".gz");
        QVERIFY(gz.open(QIODevice::ReadOnly));
        m_github->set("/asset", {200, gz.readAll()});
        publish({release(v, m_github->url("/asset"))});
        m_updater->check();
        QTRY_COMPARE_WITH_TIMEOUT(m_updater->state(), Updater::State::Failed, 10000);
        QCOMPARE(m_updater->error(),
                 QStringLiteral("L'archive contient un élément refusé : %1/evil.").arg(name));
        QVERIFY(!m_installed);
        QCOMPARE(QDir(outside).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
                 QStringList{});
        QVERIFY(!QFile::exists(dataDir() + "/app/" + v));
        QCOMPARE(QDir(dataDir() + "/app").entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
                 QStringList{});
    }

    // Liste d'entrées de tar (tar -tvzf puis tar -tzf) : seuls les fichiers et dossiers relatifs passent.
    void refusedListing_data() {
        QTest::addColumn<QString>("verbose");
        QTest::addColumn<QString>("names");
        QTest::addColumn<QString>("refused");
        const QString dir = "drwxr-xr-x 0/0 0 2026-12-04 16:49 R/\n";
        const QString file = "-rw-r--r-- 0/0 4 2026-12-04 16:49 R/a b\n";
        QTest::newRow("propre") << dir + file << "R/\nR/a b\n" << QString();
        QTest::newRow("lien") << dir + "lrwxrwxrwx 0/0 0 2026-12-04 16:49 R/l -> /etc\n"
                              << "R/\nR/l\n"
                              << "R/l";
        QTest::newRow("lien dur") << dir + "hrw-r--r-- 0/0 0 2026-12-04 16:49 R/h link to R/a\n"
                                  << "R/\nR/h\n"
                                  << "R/h";
        QTest::newRow("tube") << dir + "prw-r--r-- 0/0 0 2026-12-04 16:49 R/p\n" << "R/\nR/p\n" << "R/p";
        QTest::newRow("absolu") << file << "/R/a b\n" << "/R/a b";
        QTest::newRow("remonte") << file << "R/../../x\n" << "R/../../x";
        QTest::newRow("..") << dir << "..\n" << "..";
        QTest::newRow("listes incohérentes") << dir + file << "R/\n" << "R/";
    }

    void refusedListing() {
        QFETCH(QString, verbose);
        QFETCH(QString, names);
        QFETCH(QString, refused);
        const auto got = Updater::refusedListing(verbose, names);
        QCOMPARE(got.value_or(QString()), refused);
        QCOMPARE(got.has_value(), !refused.isEmpty());
    }

    // L'unique entrée de l'archive est un lien vers un dossier extérieur : jamais déplacé dans app/<v>.
    void rejectsSymlinkedRoot() {
        const QString v = "3.0.0-beta.2";
        const QString outside = m_dir.path() + "/outside";
        QDir(outside).removeRecursively();
        makeTree(outside, v);
        const QString staged = m_dir.path() + "/staged";
        QDir(staged).removeRecursively();
        QDir().mkpath(staged);
        QVERIFY(QFile::link(outside, staged + "/Hello-linux-" + v));
        const auto folder = Updater::stage(staged, v, dataDir() + "/app");
        QVERIFY(!folder);
        QVERIFY(QFileInfo(outside + "/install.sh").isFile());
        QVERIFY(!QFileInfo(outside + "/install.sh").isExecutable());
        QVERIFY(!QFileInfo::exists(dataDir() + "/app/" + v));
    }

    // Ni fichier régulier ni dossier (tube nommé…) : refusée.
    void rejectsSpecialFile() {
        const QString v = "3.0.0-beta.2";
        const QString staged = m_dir.path() + "/staged";
        QDir(staged).removeRecursively();
        const QString root = staged + "/Hello-linux-" + v;
        makeTree(root, v);
        QCOMPARE(::mkfifo(QFile::encodeName(root + "/hello/pipe").constData(), 0600), 0);
        const auto folder = Updater::stage(staged, v, dataDir() + "/app");
        QVERIFY(!folder);
        QVERIFY(!QFileInfo::exists(dataDir() + "/app/" + v));
    }

    // Le même arbre sans élément refusé passe : les contrôles ci-dessus ne rejettent pas tout.
    void stagesPlainTree() {
        const QString v = "3.0.0-beta.2";
        const QString staged = m_dir.path() + "/staged";
        QDir(staged).removeRecursively();
        makeTree(staged + "/Hello-linux-" + v, v);
        const auto folder = Updater::stage(staged, v, dataDir() + "/app");
        QVERIFY2(folder, qPrintable(folder ? QString() : folder.error()));
        QVERIFY(QFileInfo(*folder + "/install.sh").isExecutable());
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
