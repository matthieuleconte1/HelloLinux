#include "features/uninstall/planner.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <array>
#include <set>
#include <sys/stat.h>

#include "search/fuzzy.hpp"
#include "search/launch_env.hpp"

namespace hello::uninstall {

namespace {

constexpr auto PROTECTED = std::to_array<QStringView>({
    u"applications",
    u"icons",
    u"fonts",
    u"themes",
    u"mime",
    u"trash",
    u"flatpak",
    u"systemd",
    u"autostart",
    u"kservices6",
    u"kxmlgui5",
    u"recently-used.xbel",
    u"user-places.xbel",
    u"keyrings",
    u"gnupg",
});

constexpr auto STRIP_EXTENSIONS = std::to_array<QStringView>({
    u".desktop",
    u".conf",
    u"rc",
    u".json",
    u".ini",
    u".toml",
});

bool isProtected(QStringView lower) {
    for (const QStringView p : PROTECTED) {
        if (lower == p) return true;
    }
    return false;
}

QString desktopStem(const QString& desktopId) {
    if (desktopId.endsWith(QLatin1String(".desktop"))) return desktopId.left(desktopId.size() - 8);
    return desktopId;
}

QString extractExecutable(const App& app) {
    const QStringList argv = launch_env::expandExec(app.exec);
    return argv.isEmpty() ? QString() : argv.first();
}

bool isFlatpakApp(const App& app) {
    return app.flatpak || app.path.contains(QLatin1String("/flatpak/exports/"));
}

bool isUserLocalApp(const App& app, const PlannerEnvironment& env) {
    const QString cleanPath = QDir::cleanPath(app.path);
    const QString dataApps = QDir::cleanPath(env.dataHome + QStringLiteral("/applications"));
    if (cleanPath.startsWith(dataApps + u'/')) return true;
    const QString defaultApps = QDir::cleanPath(env.homeDir + QStringLiteral("/.local/share/applications"));
    return cleanPath.startsWith(defaultApps + u'/');
}

struct PackageOwner {
    PackageManager manager = PackageManager::None;
    QString package;
};

std::optional<PackageOwner> detectPackageOwner(const QString& path, CommandRunner& runner) {
    struct Check {
        const char* binary;
        QStringList args;
        bool isDpkg;
        bool isRpm;
    };

    const std::array<Check, 3> checks = {{
        {"pacman", {QStringLiteral("-Qqo"), path}, false, false},
        {"dpkg", {QStringLiteral("-S"), path}, true, false},
        {"rpm",
         {QStringLiteral("-qf"), QStringLiteral("--qf"), QStringLiteral("%{NAME}"), path},
         false,
         true},
    }};

    for (const Check& check : checks) {
        const QString bin = QString::fromLatin1(check.binary);
        if (runner.findExecutable(bin).isEmpty()) continue;
        const CommandResult out = runner.run(bin, check.args, 5000);
        const QString trimmed = out.stdOut.trimmed();
        if (out.exitCode != 0 || trimmed.isEmpty()) continue;

        QString name = trimmed.section(u'\n', 0, 0).trimmed();
        if (check.isDpkg) name = name.section(u':', 0, 0).trimmed();
        if (name.isEmpty()) continue;

        PackageManager mgr = PackageManager::Pacman;
        if (check.isDpkg) {
            mgr = PackageManager::Apt;
        } else if (check.isRpm) {
            mgr = runner.findExecutable(QStringLiteral("dnf")).isEmpty() ? PackageManager::Zypper
                                                                         : PackageManager::Dnf;
        }
        return PackageOwner{mgr, std::move(name)};
    }
    return std::nullopt;
}

QStringList buildPackageRemoveCommand(PackageManager manager, const QString& package) {
    switch (manager) {
    case PackageManager::Pacman:
        return {QStringLiteral("pkexec"), QStringLiteral("pacman"), QStringLiteral("-Rns"),
                QStringLiteral("--noconfirm"), package};
    case PackageManager::Apt:
        return {QStringLiteral("pkexec"), QStringLiteral("apt"), QStringLiteral("remove"),
                QStringLiteral("-y"), package};
    case PackageManager::Dnf:
        return {QStringLiteral("pkexec"), QStringLiteral("dnf"), QStringLiteral("remove"),
                QStringLiteral("-y"), package};
    case PackageManager::Zypper:
        return {QStringLiteral("pkexec"), QStringLiteral("zypper"), QStringLiteral("remove"),
                QStringLiteral("-y"), package};
    case PackageManager::None:
        return {};
    }
    return {};
}

std::uint64_t lstatBlocksBytes(const QString& path) {
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0) return 0;
    return static_cast<std::uint64_t>(st.st_blocks) * 512ULL;
}

std::uint64_t measureDirRecursive(const QString& dirPath) {
    std::uint64_t total = 0;
    const QDir dir(dirPath);
    const QStringList entries =
        dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const QString& name : entries) {
        const QString child = dirPath + u'/' + name;
        struct stat st{};
        if (::lstat(QFile::encodeName(child).constData(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            total += measureDirRecursive(child);
        } else {
            total += static_cast<std::uint64_t>(st.st_blocks) * 512ULL;
        }
    }
    return total;
}

} // namespace

QString SystemCommandRunner::findExecutable(const QString& name) const {
    return QStandardPaths::findExecutable(name);
}

CommandResult SystemCommandRunner::run(const QString& program, const QStringList& args, int timeoutMs) {
    QProcess proc;
    proc.setProgram(program);
    proc.setArguments(args);
    proc.setProcessEnvironment(launch_env::cleaned(QProcessEnvironment::systemEnvironment()));
    proc.start();
    if (!proc.waitForStarted(timeoutMs)) return CommandResult{-1, {}, proc.errorString()};
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(1000);
        return CommandResult{-1, QString::fromUtf8(proc.readAllStandardOutput()),
                             QString::fromUtf8(proc.readAllStandardError())};
    }
    const int code = proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : -1;
    return CommandResult{code, QString::fromUtf8(proc.readAllStandardOutput()),
                         QString::fromUtf8(proc.readAllStandardError())};
}

QString Plan::sourceLabel() const {
    switch (origin) {
    case Origin::Flatpak:
        return QStringLiteral("Flatpak · ") + packageName;
    case Origin::Package:
        return QStringLiteral("Paquet · ") + packageName;
    case Origin::Local:
        return QStringLiteral("App locale");
    case Origin::Unknown:
        return QStringLiteral("Origine inconnue");
    }
    return QStringLiteral("Origine inconnue");
}

PlannerEnvironment PlannerEnvironment::fromProcessEnvironment() {
    QString home = qEnvironmentVariable("HOME");
    if (home.isEmpty()) home = QDir::homePath();
    home = QDir::cleanPath(home);

    const auto xdg = [&home](const char* var, QStringView fallbackSuffix) {
        const QString env = qEnvironmentVariable(var);
        return QDir::cleanPath(env.isEmpty() ? home + fallbackSuffix : env);
    };

    return PlannerEnvironment{
        .homeDir = home,
        .configHome = xdg("XDG_CONFIG_HOME", u"/.config"),
        .dataHome = xdg("XDG_DATA_HOME", u"/.local/share"),
        .stateHome = xdg("XDG_STATE_HOME", u"/.local/state"),
        .cacheHome = xdg("XDG_CACHE_HOME", u"/.cache"),
    };
}

Planner::Planner(CommandRunner& runner, PlannerEnvironment env) : m_runner(runner), m_env(std::move(env)) {}

Plan Planner::plan(const App& app, bool computeSizes) const {
    Plan result;
    result.app = app;

    const auto makeLeftover = [computeSizes](const QString& path, const QString& kind) {
        const QString clean = QDir::cleanPath(path);
        const std::optional<std::uint64_t> bytes =
            computeSizes ? std::optional<std::uint64_t>{measureSize(clean)} : std::nullopt;
        return Leftover{clean, bytes, kind, false};
    };

    result.files.emplace_back(makeLeftover(app.path, QStringLiteral("Application")));

    if (isFlatpakApp(app)) {
        result.origin = Origin::Flatpak;
        result.packageName = desktopStem(app.desktopId);
        if (!result.packageName.isEmpty()) {
            result.removeCommand = {QStringLiteral("flatpak"), QStringLiteral("uninstall"),
                                    QStringLiteral("-y"), QStringLiteral("--noninteractive"),
                                    result.packageName};
        }
    } else if (isUserLocalApp(app, m_env)) {
        result.origin = Origin::Local;
        const QString executable = extractExecutable(app);
        const QString execName = QFileInfo(executable).fileName();
        const QString target = execName.isEmpty() ? QString() : m_runner.findExecutable(execName);
        const QString homePrefix = m_env.homeDir + u'/';
        for (const QString& candidate : std::array<QString, 2>{executable, target}) {
            if (candidate.isEmpty()) continue;
            const QString clean = QDir::cleanPath(candidate);
            const QFileInfo fi(clean);
            if (fi.isAbsolute() && clean.startsWith(homePrefix) && fi.isFile()) {
                result.files.emplace_back(makeLeftover(clean, QStringLiteral("Programme")));
                break;
            }
        }
    } else {
        if (const std::optional<PackageOwner> owner = detectPackageOwner(app.path, m_runner)) {
            result.origin = Origin::Package;
            result.packageManager = owner->manager;
            result.packageName = owner->package;
            result.removeCommand = buildPackageRemoveCommand(owner->manager, owner->package);
            result.displayCommand = result.removeCommand.join(u' ');
        } else {
            result.origin = Origin::Unknown;
        }
    }

    std::set<QString> existing;
    for (const Leftover& f : result.files)
        existing.insert(f.path);

    std::vector<Leftover> extras = findLeftovers(app, computeSizes);
    result.files.reserve(result.files.size() + extras.size());
    for (Leftover& f : extras) {
        if (existing.insert(f.path).second) result.files.emplace_back(std::move(f));
    }

    return result;
}

std::vector<Leftover> Planner::findLeftovers(const App& app, bool computeSizes) const {
    const QString stem = desktopStem(app.desktopId);
    std::set<QString> ids;
    if (!stem.isEmpty()) ids.insert(stem.toLower());

    const QString executable = extractExecutable(app);
    const QString execName = QFileInfo(executable).fileName();
    const qsizetype dot = stem.lastIndexOf(u'.');
    const QString stemTail = dot >= 0 ? stem.mid(dot + 1) : stem;

    std::set<QString> names;
    for (const QString& rawName : std::array<QString, 3>{app.name, stemTail, execName}) {
        const QString folded = fuzzy::fold(rawName);
        if (folded.isEmpty()) continue;
        const std::array<QString, 3> variants = {
            folded,
            QString(folded).replace(u' ', QString()),
            QString(folded).replace(u' ', u'-'),
        };
        for (const QString& variant : variants) {
            if (variant.size() >= 3) names.insert(variant);
        }
    }

    struct Place {
        QString dir;
        QString kind;
    };

    const std::array<Place, 7> places = {{
        {m_env.configHome, QStringLiteral("Réglages")},
        {m_env.dataHome, QStringLiteral("Données")},
        {m_env.stateHome, QStringLiteral("État")},
        {m_env.cacheHome, QStringLiteral("Cache")},
        {QDir::cleanPath(m_env.homeDir + QStringLiteral("/.var/app")), QStringLiteral("Données Flatpak")},
        {QDir::cleanPath(m_env.configHome + QStringLiteral("/autostart")),
         QStringLiteral("Lancement au démarrage")},
        {QDir::cleanPath(m_env.dataHome + QStringLiteral("/applications")),
         QStringLiteral("Raccourci de lancement")},
    }};

    std::set<QString> seen;
    if (!app.path.isEmpty()) seen.insert(QDir::cleanPath(app.path));

    std::vector<Leftover> out;
    for (const Place& place : places) {
        const QDir dir(place.dir);
        if (!dir.exists()) continue;
        const QStringList entries =
            dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString& entry : entries) {
            const QString lower = entry.toLower();
            if (isProtected(lower)) continue;

            QString base = lower;
            for (const QStringView ext : STRIP_EXTENSIONS) {
                if (base.endsWith(ext) && base.size() > ext.size()) {
                    base.chop(ext.size());
                    break;
                }
            }

            bool byId = false;
            for (const QString& id : ids) {
                if (base == id || base.startsWith(id + u'.')) {
                    byId = true;
                    break;
                }
            }
            const bool byName = names.contains(fuzzy::fold(base));
            const QString fullPath = QDir::cleanPath(place.dir + u'/' + entry);
            if ((byId || byName) && seen.insert(fullPath).second) {
                const std::optional<std::uint64_t> bytes =
                    computeSizes ? std::optional<std::uint64_t>{measureSize(fullPath)} : std::nullopt;
                out.emplace_back(Leftover{fullPath, bytes, place.kind, false});
            }
        }
    }
    return out;
}

std::uint64_t Planner::measureSize(const QString& path) {
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0) return 0;
    if (S_ISLNK(st.st_mode) || S_ISREG(st.st_mode)) return lstatBlocksBytes(path);
    if (S_ISDIR(st.st_mode)) return measureDirRecursive(path);
    return lstatBlocksBytes(path);
}

QString Planner::formatSize(std::optional<std::uint64_t> bytes) {
    if (!bytes) return QStringLiteral("…");
    constexpr auto UNITS = std::to_array<QStringView>({u"octets", u"Ko", u"Mo", u"Go", u"To"});
    double n = static_cast<double>(*bytes);
    for (std::size_t i = 0; i < UNITS.size(); ++i) {
        if (n < 1000.0 || i + 1 == UNITS.size()) {
            if (i == 0) return QString::number(*bytes) + QStringLiteral(" octets");
            QString formatted = QString::number(n, 'f', 1);
            formatted.replace(u'.', u',');
            return formatted + u' ' + UNITS[i].toString();
        }
        n /= 1000.0;
    }
    return {};
}

QString Planner::abbreviatePath(const QString& path, const QString& homeDir) {
    const QString clean = QDir::cleanPath(path);
    const QString cleanHome = QDir::cleanPath(homeDir);
    if (clean == cleanHome) return QStringLiteral("~");
    if (!cleanHome.isEmpty() && clean.startsWith(cleanHome + u'/')) return u'~' + clean.mid(cleanHome.size());
    return clean;
}

} // namespace hello::uninstall
