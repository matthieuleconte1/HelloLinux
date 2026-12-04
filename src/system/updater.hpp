#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QTimer>
#include <QUrl>
#include <chrono>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "core/item.hpp"

class QNetworkReply;
class QTemporaryDir;

namespace hello {

class Settings;

// Une release GitHub qui contient l'archive Linux (updater.py:newest).
struct Release {
    QString version, notes, asset, page;
};

struct UpdaterConfig {
    static constexpr qint64 DEFAULT_MAX_ARCHIVE_BYTES = 256LL * 1024 * 1024;

    QUrl releasesUrl;
    QString appDir;
    QString markerPath;
    QString currentVersion;
    qint64 maxArchiveBytes = DEFAULT_MAX_ARCHIVE_BYTES;
};

// Mises à jour depuis les releases GitHub (hello/updater.py) : vérification toutes les 6 h, téléchargement de
// Hello-linux-<v>.tar.gz, contrôle de l'archive, décompression dans $XDG_DATA_HOME/hello/app/<v>, puis
// install.sh --update, lancé quand le panneau est fermé et que rien n'est occupé (IA…).
class Updater : public QObject {
    Q_OBJECT

public:
    enum class State { Idle, Checking, UpToDate, Available, Downloading, Installing, Failed };

    static constexpr auto REPO = "matthieuleconte1/HelloLinux";
    static constexpr std::chrono::seconds CHECK_EVERY{6 * 3600};
    static constexpr std::chrono::seconds RETRY{10 * 60};
    static constexpr std::chrono::seconds FIRST_CHECK{8};
    static constexpr std::chrono::seconds TICK{3600};
    static constexpr int CHECK_TIMEOUT_MS = 20000;
    static constexpr int DOWNLOAD_TIMEOUT_MS = 30000;

    Updater(Settings& settings, UpdaterConfig config, QObject* parent = nullptr);
    ~Updater() override;

    // Configuration réelle : API GitHub, $XDG_DATA_HOME/hello/app, updated.json, HELLO_VERSION.
    static UpdaterConfig defaultConfig();

    // Comparaison façon semver (updater.py:compare) : 2.0.0 > 2.0.0-alpha.2 > 2.0.0-alpha.1 > 1.9.
    static int compare(QStringView a, QStringView b);
    static QString assetName(QStringView version);
    static std::optional<Release> newest(const QJsonDocument& releases, bool prereleases);
    // Vérifie l'archive décompressée dans `extracted` et la place dans appDir/<version>.
    static std::expected<QString, QString> stage(const QString& extracted, const QString& version,
                                                 const QString& appDir);
    // Contrôle de la liste des entrées avant extraction (`verbose` : tar -tvzf, `names` : tar -tzf) :
    // première entrée qui n'est pas un fichier ou un dossier, chemin absolu ou contenant « .. » ; listes
    // incohérentes.
    static std::optional<QString> refusedListing(QStringView verbose, QStringView names);
    // Au démarrage : {from, to, page} laissé par la version précédente, lu une seule fois.
    static std::optional<QJsonObject> arrived(const QString& markerPath, const QString& currentVersion);

    // Minuteurs : première vérification après 8 s, puis toutes les heures si l'échéance de 6 h est passée.
    void start();
    void check();
    void checkIfDue();
    void install();
    // Réessaie tout de suite l'installation automatique en attente (au lieu d'attendre 10 min).
    void retryNow();

    // Hello est occupé (panneau ouvert, IA au travail…) : l'installation automatique attend.
    void addBusyCheck(std::function<bool()> busy);
    // Remplace le lancement de install.sh --update (le marqueur updated.json est écrit avant) ; pour les
    // tests.
    void setInstaller(std::function<bool(const QString& folder, const Release& release)> installer);
    // Ouvre la page de la release (bouton « Notes de version »).
    void setPageOpener(std::function<void(const QString& url)> opener);

    State state() const { return m_state; }
    QString error() const { return m_error; }
    double progress() const { return m_progress; }
    const std::optional<Release>& pending() const { return m_pending; }
    // Une vérification, un téléchargement ou une installation est en cours (pas l'occupation de Hello :
    // ready()).
    bool busy() const;
    // Rien n'occupe Hello (panneau fermé, IA au repos…) : l'installation automatique peut partir.
    bool ready() const;
    QString currentVersion() const { return m_config.currentVersion; }

    // En tête des suggestions quand une mise à jour attend (model.py:update_item).
    std::optional<Item> updateItem();

signals:
    void changed();

private:
    void setState(State state, const QString& error = {});
    void installWhenReady();
    void downloaded(QNetworkReply* reply, std::shared_ptr<QTemporaryDir> work, Release release);
    void extracted(std::shared_ptr<QTemporaryDir> work, Release release, bool ok);
    // tar en processus séparé, sans bloquer : `done` reçoit la réussite et la sortie standard.
    void runTar(const QStringList& arguments, std::function<void(bool ok, QString out)> done);
    bool swap(const QString& folder, const Release& release);

    Settings& m_settings;
    UpdaterConfig m_config;
    QNetworkAccessManager m_network;
    State m_state = State::Idle;
    QString m_error;
    double m_progress = 0.0;
    std::optional<Release> m_pending;
    std::optional<std::chrono::steady_clock::time_point> m_lastCheck;
    std::vector<std::function<bool()>> m_busyChecks;
    std::function<bool(const QString&, const Release&)> m_installer;
    std::function<void(const QString&)> m_pageOpener;
    QTimer m_retryTimer;
    QTimer m_firstTimer;
    QTimer m_tickTimer;
};

} // namespace hello
