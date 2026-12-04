#include "search/app_index.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <algorithm>
#include <array>
#include <csignal>
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

#include "search/fuzzy.hpp"
#include "search/launch_env.hpp"

namespace hello {

namespace {

constexpr int WATCH_DEBOUNCE_MS = 1000;
constexpr auto RUNNING_CACHE_TTL = std::chrono::seconds(3);

struct TerminalSpec {
    const char* binary;
    const char* flag;
};

constexpr auto TERMINALS = std::to_array<TerminalSpec>({
    {"ghostty", "-e"},
    {"kitty", nullptr},
    {"wezterm", "--"},
    {"alacritty", "-e"},
    {"foot", nullptr},
    {"konsole", "-e"},
    {"gnome-terminal", "--"},
    {"ptyxis", "--"},
    {"xfce4-terminal", "-x"},
    {"xterm", "-e"},
});

QString userDataDir() {
    const QString env = qEnvironmentVariable("XDG_DATA_HOME");
    return env.isEmpty() ? QDir::homePath() + QStringLiteral("/.local/share") : env;
}

QStringList applicationDirs() {
    QStringList raw;
    raw.append(userDataDir() + QStringLiteral("/applications"));

    QString xdgDirs = qEnvironmentVariable("XDG_DATA_DIRS");
    if (xdgDirs.isEmpty()) xdgDirs = QStringLiteral("/usr/local/share:/usr/share");
    for (const QString& dir : xdgDirs.split(u':', Qt::SkipEmptyParts))
        raw.append(QDir::cleanPath(dir) + QStringLiteral("/applications"));

    QStringList unique;
    std::set<QString> seen;
    for (const QString& dir : raw) {
        const QString clean = QDir::cleanPath(dir);
        if (seen.insert(clean).second) unique.append(clean);
    }
    return unique;
}

void expandLocale(const QString& raw, QStringList& out) {
    if (raw.isEmpty() || raw == QLatin1String("C") || raw == QLatin1String("POSIX")) return;
    QString loc = raw;
    QString modifier;
    if (const qsizetype at = loc.indexOf(u'@'); at >= 0) {
        modifier = loc.mid(at);
        loc = loc.left(at);
    }
    if (const qsizetype dot = loc.indexOf(u'.'); dot >= 0) loc = loc.left(dot);

    QString lang = loc;
    QString country;
    if (const qsizetype us = loc.indexOf(u'_'); us >= 0) {
        lang = loc.left(us);
        country = loc.mid(us);
    }

    const auto add = [&out](const QString& candidate) {
        if (!candidate.isEmpty() && !out.contains(candidate)) out.append(candidate);
    };
    if (!country.isEmpty() && !modifier.isEmpty()) add(lang + country + modifier);
    if (!country.isEmpty()) add(lang + country);
    if (!modifier.isEmpty()) add(lang + modifier);
    add(lang);
}

QStringList activeLocales() {
    const QString lcAll = qEnvironmentVariable("LC_ALL");
    if (lcAll == QLatin1String("C") || lcAll == QLatin1String("POSIX")) return {};

    QStringList locales;
    const QString language = qEnvironmentVariable("LANGUAGE");
    if (!language.isEmpty()) {
        for (const QString& part : language.split(u':', Qt::SkipEmptyParts)) {
            if (part == QLatin1String("C") || part == QLatin1String("POSIX")) break;
            expandLocale(part, locales);
        }
    }
    if (!lcAll.isEmpty()) {
        expandLocale(lcAll, locales);
    } else if (const QString lcMessages = qEnvironmentVariable("LC_MESSAGES"); !lcMessages.isEmpty()) {
        expandLocale(lcMessages, locales);
    } else if (const QString lang = qEnvironmentVariable("LANG"); !lang.isEmpty()) {
        expandLocale(lang, locales);
    }
    return locales;
}

QStringList currentDesktops() {
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(u':', Qt::SkipEmptyParts);
}

QString unescapeDesktopString(const QString& s) {
    QString out;
    out.reserve(s.size());
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (s[i] == u'\\' && i + 1 < s.size()) {
            const QChar next = s[i + 1];
            switch (next.unicode()) {
            case u's':
                out += u' ';
                ++i;
                continue;
            case u'n':
                out += u'\n';
                ++i;
                continue;
            case u't':
                out += u'\t';
                ++i;
                continue;
            case u'r':
                out += u'\r';
                ++i;
                continue;
            case u'\\':
                out += u'\\';
                ++i;
                continue;
            default:
                break;
            }
        }
        out += s[i];
    }
    return out;
}

QStringList parseDesktopList(const QString& s) {
    QStringList out;
    QString current;
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (s[i] == u'\\' && i + 1 < s.size()) {
            const QChar next = s[i + 1];
            if (next == u';') {
                current += u';';
                ++i;
                continue;
            }
            if (next == u's') {
                current += u' ';
                ++i;
                continue;
            }
            if (next == u'n') {
                current += u'\n';
                ++i;
                continue;
            }
            if (next == u't') {
                current += u'\t';
                ++i;
                continue;
            }
            if (next == u'r') {
                current += u'\r';
                ++i;
                continue;
            }
            if (next == u'\\') {
                current += u'\\';
                ++i;
                continue;
            }
        }
        if (s[i] == u';') {
            if (!current.isEmpty()) out.append(current);
            current.clear();
        } else {
            current += s[i];
        }
    }
    if (!current.isEmpty()) out.append(current);
    return out;
}

bool tryExecFound(const QString& tryExec) {
    if (tryExec.isEmpty()) return true;
    if (tryExec.contains(u'/')) {
        const QFileInfo info(tryExec);
        if (!info.exists() || info.isDir()) return false;
        return ::access(QFile::encodeName(tryExec).constData(), X_OK) == 0;
    }
    return !QStandardPaths::findExecutable(tryExec).isEmpty();
}

void collectDesktopFiles(const QString& rootDir, const QString& currentDir, const QString& prefix,
                         std::set<QString>& visitedDirs, std::vector<std::pair<QString, QString>>& out) {
    const QDir dir(currentDir);
    if (!dir.exists()) return;
    const QString canonical = dir.canonicalPath();
    if (!visitedDirs.insert(canonical).second) return;

    const QFileInfoList entries =
        dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo& fi : entries) {
        if (fi.isDir()) {
            collectDesktopFiles(rootDir, fi.filePath(), prefix + fi.fileName() + u'-', visitedDirs, out);
        } else if (fi.fileName().endsWith(QLatin1String(".desktop"))) {
            out.emplace_back(prefix + fi.fileName(), fi.absoluteFilePath());
        }
    }
}

struct DesktopEntry {
    bool valid = false;
    bool shouldShow = false;
    App app;
};

DesktopEntry parseDesktopFile(const QString& filePath, const QString& desktopId, const QStringList& locales,
                              const QStringList& desktops) {
    DesktopEntry result;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) return result;

    bool inDesktopEntry = false;
    bool foundDesktopEntry = false;
    std::map<QString, QString> raw;

    while (!file.atEnd()) {
        const QByteArray lineBytes = file.readLine();
        QString line = QString::fromUtf8(lineBytes);
        while (!line.isEmpty() && (line.endsWith(u'\n') || line.endsWith(u'\r')))
            line.chop(1);
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(u'#')) continue;
        if (trimmed.startsWith(u'[') && trimmed.endsWith(u']')) {
            if (inDesktopEntry) break;
            inDesktopEntry = (trimmed == QLatin1String("[Desktop Entry]"));
            if (inDesktopEntry) foundDesktopEntry = true;
            continue;
        }
        if (!inDesktopEntry) continue;
        const qsizetype eq = line.indexOf(u'=');
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed();
        raw[key] = line.mid(eq + 1).trimmed();
    }

    if (!foundDesktopEntry) return result;

    const auto getRaw = [&raw](const QString& key) -> QString {
        const auto it = raw.find(key);
        return it == raw.end() ? QString() : it->second;
    };
    const auto getLocalized = [&raw, &locales](const QString& key) -> QString {
        for (const QString& loc : locales) {
            if (const auto it = raw.find(key + u'[' + loc + u']'); it != raw.end()) return it->second;
        }
        const auto it = raw.find(key);
        return it == raw.end() ? QString() : it->second;
    };

    const QString type = getRaw(QStringLiteral("Type")).trimmed();
    if (type != QLatin1String("Application")) return result;

    result.valid = true;

    const bool hidden = getRaw(QStringLiteral("Hidden")).trimmed() == QLatin1String("true");
    const bool noDisplay = getRaw(QStringLiteral("NoDisplay")).trimmed() == QLatin1String("true");
    if (hidden || noDisplay) return result;

    // Comme g_app_info_get_display_name : X-GNOME-FullName passe devant Name.
    QString name = unescapeDesktopString(getLocalized(QStringLiteral("X-GNOME-FullName")));
    if (name.isEmpty()) name = unescapeDesktopString(getLocalized(QStringLiteral("Name")));
    const QString exec = unescapeDesktopString(getRaw(QStringLiteral("Exec")));
    if (name.isEmpty() || exec.isEmpty()) return result;

    if (!tryExecFound(unescapeDesktopString(getRaw(QStringLiteral("TryExec"))).trimmed())) return result;
    // Comme Gio : le programme de Exec doit exister (restes d'apps désinstallées).
    const QStringList argv = launch_env::expandExec(exec);
    if (argv.isEmpty() || !tryExecFound(argv.first())) return result;

    const QStringList onlyShowIn = parseDesktopList(getRaw(QStringLiteral("OnlyShowIn")));
    const QStringList notShowIn = parseDesktopList(getRaw(QStringLiteral("NotShowIn")));
    if (!onlyShowIn.isEmpty() || !notShowIn.isEmpty()) {
        bool decided = false;
        bool allowed = onlyShowIn.isEmpty();
        for (const QString& d : desktops) {
            if (onlyShowIn.contains(d)) {
                allowed = true;
                decided = true;
                break;
            }
            if (notShowIn.contains(d)) {
                allowed = false;
                decided = true;
                break;
            }
        }
        if (!decided && !onlyShowIn.isEmpty()) allowed = false;
        if (!allowed) return result;
    }

    result.shouldShow = true;
    App& app = result.app;
    app.desktopId = desktopId;
    app.id = QStringLiteral("app:") + desktopId;
    app.name = name;
    app.genericName = unescapeDesktopString(getLocalized(QStringLiteral("GenericName")));
    app.icon = unescapeDesktopString(getLocalized(QStringLiteral("Icon")));
    app.path = filePath;
    app.exec = exec;
    app.keywords = parseDesktopList(getLocalized(QStringLiteral("Keywords")));
    app.flatpak = filePath.contains(QLatin1String("/flatpak/exports/"));
    app.workingDir = unescapeDesktopString(getRaw(QStringLiteral("Path")));
    app.terminal = getRaw(QStringLiteral("Terminal")).trimmed() == QLatin1String("true");

    app.foldedName = fuzzy::fold(app.name);
    QString altSource = app.genericName;
    if (altSource.isEmpty()) {
        QString stem = desktopId;
        if (stem.endsWith(QLatin1String(".desktop"))) stem.chop(8);
        const qsizetype dot = stem.lastIndexOf(u'.');
        altSource = dot >= 0 ? stem.mid(dot + 1) : stem;
    }
    app.foldedAlt = fuzzy::fold(altSource);
    app.foldedKeywords = fuzzy::fold(app.keywords.join(u' '));

    return result;
}

QString unescapeSystemdUnit(const QString& unit) {
    static const QRegularExpression ESCAPE(QStringLiteral(R"(\\x([0-9a-fA-F]{2}))"));
    QString out;
    qsizetype last = 0;
    auto it = ESCAPE.globalMatch(unit);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += unit.mid(last, m.capturedStart() - last);
        bool ok = false;
        const int ch = m.captured(1).toInt(&ok, 16);
        if (ok) out += QChar(ch);
        last = m.capturedEnd();
    }
    out += unit.mid(last);
    return out;
}

std::vector<std::pair<int, QString>> readSystemdAppUnits() {
    std::vector<std::pair<int, QString>> out;
    const uid_t uid = ::getuid();
    const QDir procDir(QStringLiteral("/proc"));
    const QStringList entries = procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);

    for (const QString& name : entries) {
        bool ok = false;
        const int pid = name.toInt(&ok);
        if (!ok || pid <= 0) continue;

        const QString procPath = QStringLiteral("/proc/") + name;
        struct stat st{};
        if (::stat(QFile::encodeName(procPath).constData(), &st) != 0 || st.st_uid != uid) continue;

        QFile cgFile(procPath + QStringLiteral("/cgroup"));
        if (!cgFile.open(QIODevice::ReadOnly)) continue;
        const QString cg = QString::fromUtf8(cgFile.readAll()).trimmed();
        const qsizetype slash = cg.lastIndexOf(u'/');
        const QString unit = slash >= 0 ? cg.mid(slash + 1) : cg;
        if (unit.startsWith(QLatin1String("app-"))) out.emplace_back(pid, unescapeSystemdUnit(unit));
    }
    return out;
}

} // namespace

std::optional<int> App::score(const QString& folded) const {
    const QString key = foldedName.isEmpty() ? fuzzy::fold(name) : foldedName;
    QString alt = foldedAlt;
    if (alt.isEmpty()) {
        QString src = genericName;
        if (src.isEmpty()) {
            QString stem = desktopId;
            if (stem.endsWith(QLatin1String(".desktop"))) stem.chop(8);
            const qsizetype dot = stem.lastIndexOf(u'.');
            src = dot >= 0 ? stem.mid(dot + 1) : stem;
        }
        alt = fuzzy::fold(src);
    }

    const std::optional<int> a = fuzzy::score(folded, key);
    const std::optional<int> b = fuzzy::score(folded, alt);

    std::optional<int> best;
    if (a) best = *a;
    if (b) {
        const int adjusted = *b - 5;
        if (!best || adjusted > *best) best = adjusted;
    }
    if (!best && folded.size() >= 3) {
        const QString kw = foldedKeywords.isEmpty() && !keywords.isEmpty() ? fuzzy::fold(keywords.join(u' '))
                                                                           : foldedKeywords;
        if (kw.contains(folded)) best = 500;
    }
    return best;
}

AppIndex::AppIndex(QObject* parent) : QObject(parent) {
    m_reloadTimer.setSingleShot(true);
    m_reloadTimer.setInterval(WATCH_DEBOUNCE_MS);
    connect(&m_reloadTimer, &QTimer::timeout, this, &AppIndex::refresh);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this,
            [this](const QString&) { m_reloadTimer.start(); });
    scan();
}

void AppIndex::refresh() {
    m_reloadTimer.stop();
    scan();
    emit appsChanged();
}

void AppIndex::syncWatcher(const QStringList& dirs) {
    QStringList existing;
    for (const QString& d : dirs) {
        if (QDir(d).exists()) existing.append(d);
    }
    const QStringList current = m_watcher.directories();
    for (const QString& old : current) {
        if (!existing.contains(old)) m_watcher.removePath(old);
    }
    for (const QString& d : existing) {
        if (!current.contains(d)) m_watcher.addPath(d);
    }
}

void AppIndex::scan() {
    const QStringList dirs = applicationDirs();
    syncWatcher(dirs);

    const QStringList locales = activeLocales();
    const QStringList desktops = currentDesktops();
    const QString userAppsDir = QDir::cleanPath(userDataDir() + QStringLiteral("/applications"));

    std::set<QString> seen;
    std::vector<App> out;

    for (const QString& dir : dirs) {
        if (!QDir(dir).exists()) continue;
        std::set<QString> visitedDirs;
        std::vector<std::pair<QString, QString>> files;
        collectDesktopFiles(dir, dir, QString(), visitedDirs, files);

        for (const auto& [desktopId, filePath] : files) {
            if (seen.contains(desktopId)) continue;
            DesktopEntry parsed = parseDesktopFile(filePath, desktopId, locales, desktops);
            if (!parsed.valid) continue;
            // Une entrée valide dans un dossier prioritaire masque les suivants, même Hidden/NoDisplay.
            seen.insert(desktopId);
            if (!parsed.shouldShow) continue;
            if (desktopId.startsWith(QLatin1String(APP_ID))) continue;
            out.emplace_back(std::move(parsed.app));
        }
    }

    // Plusieurs apps du même nom : afficher l'origine de chacune (Flatpak / Local / Système).
    std::map<QString, int> nameCounts;
    for (const App& a : out)
        nameCounts[a.foldedName] += 1;

    for (App& a : out) {
        if (nameCounts[a.foldedName] > 1) {
            const bool isLocal = a.path.startsWith(userAppsDir + u'/');
            const QString origin = a.flatpak
                                       ? QStringLiteral("Flatpak")
                                       : (isLocal ? QStringLiteral("Local") : QStringLiteral("Système"));
            a.detail = origin + QStringLiteral(" · ") + a.desktopId;
        }
    }

    std::ranges::stable_sort(out, [](const App& a, const App& b) {
        if (a.foldedName != b.foldedName) return a.foldedName < b.foldedName;
        return a.desktopId < b.desktopId;
    });

    m_apps = std::move(out);
    invalidateRunning();
}

bool AppIndex::launch(const App& app) {
    const QStringList argv =
        launch_env::expandExec(app.exec, launch_env::ExecContext{app.name, app.icon, app.path, {}});
    if (argv.isEmpty()) return false;

    QString program = argv.first();
    QStringList args = argv.mid(1);

    if (app.terminal) {
        bool wrapped = false;
        for (const TerminalSpec& term : TERMINALS) {
            const QString bin = QString::fromLatin1(term.binary);
            if (!QStandardPaths::findExecutable(bin).isEmpty()) {
                QStringList termArgs;
                if (term.flag) termArgs.append(QString::fromLatin1(term.flag));
                termArgs.append(program);
                termArgs.append(args);
                program = bin;
                args = std::move(termArgs);
                wrapped = true;
                break;
            }
        }
        if (!wrapped && !QStandardPaths::findExecutable(QStringLiteral("xdg-terminal-exec")).isEmpty()) {
            QStringList termArgs;
            termArgs.append(program);
            termArgs.append(args);
            program = QStringLiteral("xdg-terminal-exec");
            args = std::move(termArgs);
        }
    }

    const QString workingDir = !app.workingDir.isEmpty() ? app.workingDir : QDir::homePath();
    const auto start = [program, args, workingDir](const QString& token) {
        QProcessEnvironment env = launch_env::cleaned(QProcessEnvironment::systemEnvironment());
        env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
        env.remove(QStringLiteral("DESKTOP_STARTUP_ID"));
        // Jeton xdg-activation : l'app lancée prend le focus (KWin, GNOME…), comme avec GdkAppLaunchContext.
        if (!token.isEmpty()) {
            env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), token);
            env.insert(QStringLiteral("DESKTOP_STARTUP_ID"), token);
        }
        QProcess proc;
        proc.setProgram(program);
        proc.setArguments(args);
        proc.setProcessEnvironment(env);
        proc.setWorkingDirectory(workingDir);
        proc.setStandardInputFile(QProcess::nullDevice());
        proc.setStandardOutputFile(QProcess::nullDevice());
        proc.setStandardErrorFile(QProcess::nullDevice());
        return proc.startDetached();
    };
    if (!m_activation) return start(QString());
    if (QStandardPaths::findExecutable(program).isEmpty() && !QFileInfo(program).isExecutable()) return false;
    QString appId = app.desktopId;
    if (appId.endsWith(QLatin1String(".desktop"))) appId.chop(8);
    m_activation(appId, [start](const QString& token) { start(token); });
    return true;
}

void AppIndex::setActivationProvider(ActivationProvider provider) {
    m_activation = std::move(provider);
}

QHash<QString, QList<int>> AppIndex::running() const {
    const auto now = std::chrono::steady_clock::now();
    if (m_runningAt != std::chrono::steady_clock::time_point{} && (now - m_runningAt) < RUNNING_CACHE_TTL)
        return m_runningCache;

    const auto units = readSystemdAppUnits();
    QHash<QString, QList<int>> result;
    for (const App& app : m_apps) {
        if (!app.desktopId.endsWith(QLatin1String(".desktop"))) continue;
        const QString stem = app.desktopId.left(app.desktopId.size() - 8);
        if (stem.isEmpty()) continue;

        const QString midAt = u'-' + stem + u'@';
        const QString midDash = u'-' + stem + u'-';
        const QString endScope = u'-' + stem + QStringLiteral(".scope");
        const QString endService = u'-' + stem + QStringLiteral(".service");

        for (const auto& [pid, unit] : units) {
            if (unit.contains(midAt) || unit.contains(midDash) || unit.endsWith(endScope) ||
                unit.endsWith(endService)) {
                result[app.desktopId].append(pid);
            }
        }
    }

    m_runningAt = now;
    m_runningCache = result;
    return result;
}

void AppIndex::invalidateRunning() {
    m_runningAt = {};
    m_runningCache.clear();
}

void AppIndex::quit(const QList<int>& pids) {
    for (const int pid : pids) {
        if (pid > 0) ::kill(static_cast<pid_t>(pid), SIGTERM);
    }
    invalidateRunning();
}

} // namespace hello
