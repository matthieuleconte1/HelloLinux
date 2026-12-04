#include "system/updater.hpp"

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringList>
#include <QTemporaryDir>
#include <algorithm>
#include <array>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

#include "core/paths.hpp"
#include "core/settings.hpp"

namespace hello {

namespace {

struct SplitVersion {
    std::vector<int> numbers;
    std::vector<QString> pre;
};

bool isDigits(QStringView s) {
    return !s.isEmpty() && std::ranges::all_of(s, [](QChar c) { return c.isDigit(); });
}

// « 2.0.0-alpha.2 » → ([2, 0, 0], ["alpha", "2"]) ; une étiquette vide ou réduite à un suffixe ne plante pas.
SplitVersion split(QStringView v) {
    const qsizetype dash = v.indexOf(u'-');
    const QStringView head = dash < 0 ? v : v.left(dash);
    const QStringView pre = dash < 0 ? QStringView() : v.mid(dash + 1);
    SplitVersion out;
    if (!head.isEmpty()) {
        const auto parts = head.split(u'.');
        out.numbers.reserve(parts.size());
        for (QStringView part : parts)
            out.numbers.emplace_back(isDigits(part) ? part.toInt() : 0);
    }
    if (!pre.isEmpty()) {
        const auto parts = pre.split(u'.');
        out.pre.reserve(parts.size());
        for (QStringView part : parts)
            out.pre.emplace_back(part.toString());
    }
    return out;
}

constexpr auto USER_AGENT_PREFIX = "Hello/";
constexpr int PROGRESS_EVERY_MS = 200;
const QString NOT_HELLO = QStringLiteral("L'archive ne contient pas Hello.");

QByteArray userAgent(const QString& version) {
    return QByteArray(USER_AGENT_PREFIX) + version.toUtf8();
}

enum class Node { Missing, Directory, Regular, Other };

// Nature du chemin lui-même, sans jamais suivre un lien symbolique (lstat).
Node nodeAt(const QString& path) {
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0) return Node::Missing;
    if (S_ISDIR(st.st_mode)) return Node::Directory;
    if (S_ISREG(st.st_mode)) return Node::Regular;
    return Node::Other;
}

// Premier élément ni dossier ni fichier régulier (lien symbolique, tube, périphérique…) sous `dir`, sans
// suivre les liens : l'équivalent du filter="data" de tarfile dans la 2.1, en plus strict (aucun lien).
std::optional<QString> refusedEntry(const QString& dir) {
    QDirIterator it(dir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        const Node node = nodeAt(path);
        if (node != Node::Directory && node != Node::Regular) return QDir(dir).relativeFilePath(path);
    }
    return std::nullopt;
}

// chmod 0755 du fichier régulier lui-même : O_NOFOLLOW, jamais la cible d'un lien.
void makeExecutable(const QString& path) {
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    struct stat st{};
    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) ::fchmod(fd, 0755);
    ::close(fd);
}

// HELLO_UPDATE_RELEASES_URL : API des releases de remplacement pour l'essai de migration local
// (scripts/test-migration.sh). L'archive téléchargée est exécutée par install.sh : seule une adresse http(s)
// de la boucle locale est acceptée, toute autre valeur est ignorée.
std::optional<QUrl> releasesOverride() {
    const QString value = qEnvironmentVariable("HELLO_UPDATE_RELEASES_URL");
    if (value.isEmpty()) return std::nullopt;
    const QUrl url(value, QUrl::StrictMode);
    static const auto LOOPBACK = std::to_array<QLatin1StringView>(
        {QLatin1StringView("127.0.0.1"), QLatin1StringView("::1"), QLatin1StringView("localhost")});
    const bool web = url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https");
    if (!url.isValid() || !web || !std::ranges::contains(LOOPBACK, url.host().toLower())) {
        qWarning("HELLO_UPDATE_RELEASES_URL ignorée : seule une adresse de la boucle locale est acceptée.");
        return std::nullopt;
    }
    qWarning("HELLO_UPDATE_RELEASES_URL : releases lues sur %s", qPrintable(url.toDisplayString()));
    return url;
}

// État d'un téléchargement : dossier de travail (dans app/, pour un simple renommage à la fin) et archive.
struct Download {
    std::shared_ptr<QTemporaryDir> work;
    std::unique_ptr<QFile> file;
    QElapsedTimer sinceReport;
    qint64 written = 0;
    qint64 maxBytes = 0;
    // Une écriture incomplète (disque plein) ou une archive trop grosse : rien n'est extrait.
    bool writeFailed = false;
    bool tooLarge = false;

    void append(const QByteArray& data) {
        if (writeFailed || tooLarge || data.isEmpty()) return;
        if (maxBytes > 0 && written + data.size() > maxBytes) {
            tooLarge = true;
            return;
        }
        if (file->write(data) != data.size()) {
            writeFailed = true;
            return;
        }
        written += data.size();
    }
};

} // namespace

Updater::Updater(Settings& settings, UpdaterConfig config, QObject* parent)
    : QObject(parent), m_settings(settings), m_config(std::move(config)) {
    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, &Updater::installWhenReady);
    m_firstTimer.setSingleShot(true);
    connect(&m_firstTimer, &QTimer::timeout, this, &Updater::checkIfDue);
    connect(&m_tickTimer, &QTimer::timeout, this, &Updater::checkIfDue);
}

Updater::~Updater() = default;

UpdaterConfig Updater::defaultConfig() {
    return UpdaterConfig{
        .releasesUrl = releasesOverride().value_or(
            QUrl(QStringLiteral("https://api.github.com/repos/%1/releases?per_page=15")
                     .arg(QString::fromLatin1(REPO)))),
        .appDir = Paths::dataDir() + QStringLiteral("/app"),
        .markerPath = Paths::dataDir() + QStringLiteral("/updated.json"),
        .currentVersion = QStringLiteral(HELLO_VERSION),
    };
}

QString Updater::assetName(QStringView version) {
    return QStringLiteral("Hello-linux-%1.tar.gz").arg(version);
}

std::optional<Release> Updater::newest(const QJsonDocument& releases, bool prereleases) {
    if (!releases.isArray()) return std::nullopt;
    for (const QJsonValue& value : releases.array()) {
        if (!value.isObject()) continue;
        const QJsonObject release = value.toObject();
        if (release.value(QLatin1String("draft")).toBool()) continue;
        if (release.value(QLatin1String("prerelease")).toBool() && !prereleases) continue;
        const QString tag = release.value(QLatin1String("tag_name")).toString();
        const QString page = release.value(QLatin1String("html_url")).toString();
        if (tag.isEmpty() || page.isEmpty()) continue;
        const QString version = tag.startsWith(u'v') ? tag.mid(1) : tag;
        const QString wanted = assetName(version);
        for (const QJsonValue& asset : release.value(QLatin1String("assets")).toArray()) {
            const QJsonObject a = asset.toObject();
            const QString url = a.value(QLatin1String("browser_download_url")).toString();
            if (a.value(QLatin1String("name")).toString() == wanted && !url.isEmpty())
                return Release{version, release.value(QLatin1String("body")).toString(), url, page};
        }
    }
    return std::nullopt;
}

std::optional<QString> Updater::refusedListing(QStringView verbose, QStringView names) {
    const auto lines = [](QStringView text) {
        std::vector<QStringView> out;
        for (QStringView line : text.split(u'\n'))
            if (!line.isEmpty()) out.emplace_back(line);
        return out;
    };
    const std::vector<QStringView> types = lines(verbose);
    const std::vector<QStringView> paths = lines(names);
    if (types.size() != paths.size()) return paths.empty() ? QStringLiteral("?") : paths.front().toString();
    for (std::size_t i = 0; i < paths.size(); ++i) {
        const QStringView path = paths[i];
        const QChar type = types[i].front();
        const bool escapes =
            std::ranges::any_of(path.split(u'/'), [](QStringView part) { return part == u".."; });
        if ((type != u'-' && type != u'd') || path.startsWith(u'/') || escapes) return path.toString();
    }
    return std::nullopt;
}

std::expected<QString, QString> Updater::stage(const QString& extracted, const QString& version,
                                               const QString& appDir) {
    if (nodeAt(extracted) != Node::Directory) return std::unexpected(NOT_HELLO);
    if (const auto refused = refusedEntry(extracted))
        return std::unexpected(QStringLiteral("L'archive contient un élément refusé : %1.").arg(*refused));
    const QStringList entries =
        QDir(extracted).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    QString root = extracted;
    if (entries.size() == 1 && nodeAt(extracted + u'/' + entries.first()) == Node::Directory)
        root = extracted + u'/' + entries.first();
    if (nodeAt(root) != Node::Directory) return std::unexpected(NOT_HELLO);
    for (const auto* required : {"/install.sh", "/bin/hello", "/hello/__init__.py"})
        if (nodeAt(root + QLatin1String(required)) != Node::Regular) return std::unexpected(NOT_HELLO);

    QFile init(root + QStringLiteral("/hello/__init__.py"));
    std::optional<QString> found;
    if (init.open(QIODevice::ReadOnly)) {
        static const QRegularExpression VERSION_RE(QStringLiteral(R"re(__version__\s*=\s*"([^"]+)")re"));
        const QRegularExpressionMatch match = VERSION_RE.match(QString::fromUtf8(init.readAll()));
        if (match.hasMatch()) found = match.captured(1);
    }
    const QFileInfo binary(root + QStringLiteral("/bin/hello"));
    if (!found || !binary.isExecutable()) return std::unexpected(NOT_HELLO);
    if (*found != version)
        return std::unexpected(
            QStringLiteral("L'archive contient la version %1, pas la %2.").arg(*found, version));

    const QString target = appDir + u'/' + version;
    QDir(target).removeRecursively();
    QDir().mkpath(appDir);
    QFile::setPermissions(appDir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    if (!QDir().rename(root, target))
        return std::unexpected(QStringLiteral("Impossible d'installer l'archive dans %1.").arg(target));
    makeExecutable(target + QStringLiteral("/install.sh"));
    makeExecutable(target + QStringLiteral("/bin/hello"));
    return target;
}

std::optional<QJsonObject> Updater::arrived(const QString& markerPath, const QString& currentVersion) {
    QFile file(markerPath);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const QByteArray data = file.readAll();
    file.close();
    if (!QFile::remove(markerPath)) return std::nullopt;
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject()) return std::nullopt;
    QJsonObject info = doc.object();
    if (info.value(QLatin1String("to")).toString() != currentVersion) return std::nullopt;
    return info;
}

void Updater::start() {
    m_firstTimer.start(FIRST_CHECK);
    m_tickTimer.start(TICK);
}

bool Updater::busy() const {
    return m_state == State::Checking || m_state == State::Downloading || m_state == State::Installing;
}

void Updater::setState(State state, const QString& error) {
    const bool changedNow = state != m_state || error != m_error;
    m_state = state;
    m_error = error;
    if (changedNow) emit changed();
}

void Updater::checkIfDue() {
    if (!m_settings.value(QStringLiteral("autoUpdateCheck")).toBool()) return;
    if (m_lastCheck && std::chrono::steady_clock::now() - *m_lastCheck < CHECK_EVERY) return;
    if (busy() || m_state == State::Available) return;
    check();
}

void Updater::check() {
    if (busy()) return;
    m_lastCheck = std::chrono::steady_clock::now();
    setState(State::Checking);
    const bool prereleases = m_settings.value(QStringLiteral("updatePrereleases")).toBool();

    QNetworkRequest request(m_config.releasesUrl);
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent(m_config.currentVersion));
    request.setTransferTimeout(CHECK_TIMEOUT_MS);
    QNetworkReply* reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, prereleases] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            setState(State::Failed, reply->errorString());
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError) {
            setState(State::Failed, parseError.errorString());
            return;
        }
        std::optional<Release> release = newest(doc, prereleases);
        if (release && compare(release->version, m_config.currentVersion) > 0) {
            m_pending = std::move(release);
            setState(State::Available);
            installWhenReady();
        } else {
            // Plus rien de plus récent (préversions désactivées entre-temps…) : l'item obsolète disparaît.
            m_pending.reset();
            setState(State::UpToDate);
        }
    });
}

void Updater::addBusyCheck(std::function<bool()> busy) {
    m_busyChecks.emplace_back(std::move(busy));
}

void Updater::setInstaller(std::function<bool(const QString&, const Release&)> installer) {
    m_installer = std::move(installer);
}

void Updater::setPageOpener(std::function<void(const QString&)> opener) {
    m_pageOpener = std::move(opener);
}

bool Updater::ready() const {
    return std::ranges::none_of(m_busyChecks, [](const std::function<bool()>& busy) { return busy(); });
}

void Updater::installWhenReady() {
    if (!m_settings.value(QStringLiteral("autoUpdateInstall")).toBool()) return;
    if (m_retryTimer.isActive() || m_state != State::Available) return;
    if (ready()) {
        install();
        return;
    }
    m_retryTimer.start(RETRY);
}

void Updater::retryNow() {
    m_retryTimer.stop();
    installWhenReady();
}

void Updater::install() {
    if (busy() || !m_pending) return;
    const Release release = *m_pending;
    m_progress = 0.0;
    setState(State::Downloading);

    QDir().mkpath(m_config.appDir);
    auto download = std::make_shared<Download>();
    download->work = std::make_shared<QTemporaryDir>(m_config.appDir + QStringLiteral("/.update-XXXXXX"));
    download->file = std::make_unique<QFile>(download->work->filePath(assetName(release.version)));
    download->maxBytes = m_config.maxArchiveBytes;
    if (!download->work->isValid() || !download->file->open(QIODevice::WriteOnly)) {
        setState(State::Failed, QStringLiteral("Impossible d'écrire dans %1.").arg(m_config.appDir));
        return;
    }
    download->sinceReport.start();

    QNetworkRequest request{QUrl(release.asset)};
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent(m_config.currentVersion));
    request.setTransferTimeout(DOWNLOAD_TIMEOUT_MS);
    QNetworkReply* reply = m_network.get(request);
    connect(reply, &QNetworkReply::readyRead, this, [reply, download] {
        download->append(reply->readAll());
        if (download->writeFailed || download->tooLarge) reply->abort();
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this, download](qint64 done, qint64 total) {
        if (total <= 0 || download->sinceReport.elapsed() < PROGRESS_EVERY_MS) return;
        download->sinceReport.restart();
        m_progress = static_cast<double>(done) / static_cast<double>(total);
        emit changed();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, download, release] {
        reply->deleteLater();
        if (!download->writeFailed && !download->tooLarge && reply->isOpen())
            download->append(reply->readAll());
        if (!download->writeFailed && !download->tooLarge && !download->file->flush())
            download->writeFailed = true;
        download->file->close();
        if (download->tooLarge) {
            download->work->remove();
            setState(State::Failed, QStringLiteral("L'archive est trop volumineuse."));
            return;
        }
        if (download->writeFailed) {
            download->work->remove();
            setState(State::Failed, QStringLiteral("Impossible d'écrire dans %1.").arg(m_config.appDir));
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            download->work->remove();
            setState(State::Failed, reply->errorString());
            return;
        }
        downloaded(reply, download->work, release);
    });
}

void Updater::downloaded(QNetworkReply*, std::shared_ptr<QTemporaryDir> work, Release release) {
    setState(State::Installing);
    const QString archive = work->filePath(assetName(release.version));
    const QString staged = work->filePath(QStringLiteral("staged"));
    // La liste des entrées est contrôlée avant d'extraire : un lien suivi d'un fichier écrit à travers lui
    // n'atteint jamais le disque (refusedEntry ne voit l'arbre qu'une fois extrait).
    runTar({QStringLiteral("-tvzf"), archive},
           [this, work, release, archive, staged](bool ok, QString verbose) {
               if (!ok) return extracted(work, release, false);
               runTar({QStringLiteral("-tzf"), archive}, [this, work, release, archive, staged,
                                                          verbose](bool ok, QString names) {
                   if (!ok) return extracted(work, release, false);
                   if (const auto refused = refusedListing(verbose, names)) {
                       work->remove();
                       setState(State::Failed,
                                QStringLiteral("L'archive contient un élément refusé : %1.").arg(*refused));
                       return;
                   }
                   QDir().mkpath(staged);
                   runTar({QStringLiteral("-xzf"), archive, QStringLiteral("-C"), staged,
                           QStringLiteral("--no-same-owner"), QStringLiteral("--no-same-permissions")},
                          [this, work, release](bool ok, QString) { extracted(work, release, ok); });
               });
           });
}

void Updater::runTar(const QStringList& arguments, std::function<void(bool ok, QString out)> done) {
    auto* tar = new QProcess(this);
    tar->setProgram(QStringLiteral("tar"));
    tar->setArguments(arguments);
    tar->setStandardInputFile(QProcess::nullDevice());
    tar->setStandardErrorFile(QProcess::nullDevice());
    auto finish = std::make_shared<std::function<void(bool, QString)>>(std::move(done));
    connect(tar, &QProcess::finished, this, [tar, finish](int code, QProcess::ExitStatus status) {
        tar->deleteLater();
        const bool ok = status == QProcess::NormalExit && code == 0;
        (*finish)(ok, ok ? QString::fromUtf8(tar->readAllStandardOutput()) : QString());
    });
    connect(tar, &QProcess::errorOccurred, this, [tar, finish](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        tar->deleteLater();
        (*finish)(false, {});
    });
    tar->start();
}

void Updater::extracted(std::shared_ptr<QTemporaryDir> work, Release release, bool ok) {
    if (!ok) {
        work->remove();
        setState(State::Failed, NOT_HELLO);
        return;
    }
    const auto folder = stage(work->filePath(QStringLiteral("staged")), release.version, m_config.appDir);
    work->remove();
    if (!folder) {
        setState(State::Failed, folder.error());
        return;
    }
    if (!swap(*folder, release))
        setState(State::Failed, QStringLiteral("Impossible de lancer l'installation."));
}

bool Updater::swap(const QString& folder, const Release& release) {
    QSaveFile marker(m_config.markerPath);
    if (marker.open(QIODevice::WriteOnly)) {
        const QJsonObject info{
            {"from", m_config.currentVersion}, {"to", release.version}, {"page", release.page}};
        marker.write(QJsonDocument(info).toJson(QJsonDocument::Compact));
        marker.commit();
    }
    if (m_installer) return m_installer(folder, release);
    // install.sh de la nouvelle version remplace le lanceur, quitte Hello et relance la nouvelle version.
    QProcess process;
    process.setProgram(QStringLiteral("bash"));
    process.setArguments({folder + QStringLiteral("/install.sh"), QStringLiteral("--update")});
    process.setWorkingDirectory(folder);
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    return process.startDetached();
}

std::optional<Item> Updater::updateItem() {
    if (!m_pending) return std::nullopt;
    QString subtitle;
    switch (m_state) {
    case State::Downloading:
        subtitle = QStringLiteral("Téléchargement… %1 %").arg(static_cast<int>(m_progress * 100));
        break;
    case State::Installing:
        subtitle = QStringLiteral("Installation… Hello va se relancer");
        break;
    case State::Failed:
        subtitle = QStringLiteral("Échec : %1 · ↵ pour réessayer").arg(m_error);
        break;
    default:
        subtitle = QStringLiteral("Tu as la %1 · ↵ installe et relance Hello").arg(m_config.currentVersion);
    }
    Item item;
    item.id = QStringLiteral("update");
    item.section = QStringLiteral("Mise à jour");
    item.title = QStringLiteral("Hello %1 est disponible").arg(m_pending->version);
    item.subtitle = subtitle;
    item.icon = Icon::symbol(QStringLiteral("hello-update-symbolic"), QStringLiteral("#26A269"));
    item.kind = ItemKind::Command;
    item.primary = Action{QStringLiteral("Installer"), [this] { install(); }};
    item.secondary = Action{QStringLiteral("Notes de version"), [this, page = m_pending->page] {
                                if (m_pageOpener) m_pageOpener(page);
                            }};
    return item;
}

int Updater::compare(QStringView a, QStringView b) {
    const SplitVersion va = split(a);
    const SplitVersion vb = split(b);
    const std::size_t count = std::max(va.numbers.size(), vb.numbers.size());
    for (std::size_t i = 0; i < count; ++i) {
        const int x = i < va.numbers.size() ? va.numbers[i] : 0;
        const int y = i < vb.numbers.size() ? vb.numbers[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    // Sans suffixe, c'est la version finale : elle passe devant ses préversions.
    if (va.pre.empty() || vb.pre.empty()) {
        if (va.pre.empty() == vb.pre.empty()) return 0;
        return va.pre.empty() ? 1 : -1;
    }
    const std::size_t preCount = std::max(va.pre.size(), vb.pre.size());
    for (std::size_t i = 0; i < preCount; ++i) {
        if (i >= va.pre.size()) return -1;
        if (i >= vb.pre.size()) return 1;
        const QString& x = va.pre[i];
        const QString& y = vb.pre[i];
        if (x == y) continue;
        if (isDigits(x) && isDigits(y)) return x.toLongLong() < y.toLongLong() ? -1 : 1;
        return x < y ? -1 : 1;
    }
    return 0;
}

} // namespace hello
