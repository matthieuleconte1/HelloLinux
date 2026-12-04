#include "system/desktop.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <array>

#include "core/settings.hpp"
#include "search/launch_env.hpp"

namespace hello {

namespace {

struct TerminalSpec {
    const char* command;
    const char* name;
    const char* argv; // séparé par des espaces
};

// desktop.py:TERMINALS, dans le même ordre.
constexpr auto TERMINALS = std::to_array<TerminalSpec>({
    {"ghostty", "Ghostty", "ghostty --working-directory={dir} -e {argv}"},
    {"kitty", "kitty", "kitty --directory {dir} {argv}"},
    {"wezterm", "WezTerm", "wezterm start --cwd {dir} -- {argv}"},
    {"alacritty", "Alacritty", "alacritty --working-directory {dir} -e {argv}"},
    {"foot", "foot", "foot -D {dir} {argv}"},
    {"konsole", "Konsole", "konsole --workdir {dir} -e {argv}"},
    {"gnome-terminal", "Terminal GNOME", "gnome-terminal --working-directory={dir} -- {argv}"},
    {"ptyxis", "Ptyxis", "ptyxis --new-window --working-directory={dir} -- {argv}"},
    {"xfce4-terminal", "Terminal Xfce", "xfce4-terminal --working-directory={dir} -x {argv}"},
    {"xterm", "XTerm", "xterm -e {argv}"},
});

struct EditorSpec {
    const char* command;
    const char* name;
};

// desktop.py:EDITORS.
constexpr auto EDITORS = std::to_array<EditorSpec>({
    {"cursor", "Cursor"},
    {"code", "Visual Studio Code"},
    {"codium", "VSCodium"},
    {"zed", "Zed"},
    {"zeditor", "Zed"},
    {"subl", "Sublime Text"},
    {"kate", "Kate"},
    {"gnome-text-editor", "Éditeur de texte"},
    {"idea", "IntelliJ IDEA"},
});

constexpr int XDG_MIME_TIMEOUT_MS = 1000;

TerminalInfo toInfo(const TerminalSpec& spec) {
    return TerminalInfo{QString::fromLatin1(spec.command), QString::fromUtf8(spec.name),
                        QString::fromLatin1(spec.argv).split(u' ', Qt::SkipEmptyParts)};
}

bool installed(const char* command) {
    return !QStandardPaths::findExecutable(QString::fromLatin1(command)).isEmpty();
}

void openFolder(const QString& path) {
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}

} // namespace

Desktop::Desktop(Settings& settings, QObject* parent) : QObject(parent), m_settings(settings) {}

bool Desktop::spawn(const QStringList& argv, const QString& directory) {
    if (argv.isEmpty()) return false;
    QProcess process;
    process.setProgram(argv.first());
    process.setArguments(argv.mid(1));
    process.setWorkingDirectory(directory.isEmpty() ? QDir::homePath() : directory);
    process.setProcessEnvironment(launch_env::cleaned(QProcessEnvironment::systemEnvironment()));
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    return process.startDetached();
}

void Desktop::openPath(const QString& path) {
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) spawn({QStringLiteral("xdg-open"), path});
}

void Desktop::openUri(const QString& uri) {
    if (!QDesktopServices::openUrl(QUrl(uri))) spawn({QStringLiteral("xdg-open"), uri});
}

QString Desktop::userShell() {
    const QString shell = qEnvironmentVariable("SHELL");
    if (!shell.isEmpty()) return shell;
    const QString zsh = QStandardPaths::findExecutable(QStringLiteral("zsh"));
    return zsh.isEmpty() ? QStringLiteral("/bin/bash") : zsh;
}

QString Desktop::shellQuote(const QString& word) {
    // Comme shlex (re.ASCII) : tout caractère non ASCII est cité.
    static const QRegularExpression UNSAFE(QStringLiteral(R"([^\w@%+=:,./-])"));
    if (word.isEmpty()) return QStringLiteral("''");
    if (!UNSAFE.match(word).hasMatch()) return word;
    QString quoted = word;
    quoted.replace(u'\'', QStringLiteral("'\"'\"'"));
    return u'\'' + quoted + u'\'';
}

QString Desktop::shellJoin(const QStringList& words) {
    QStringList quoted;
    quoted.reserve(words.size());
    for (const QString& word : words)
        quoted.append(shellQuote(word));
    return quoted.join(u' ');
}

QStringList Desktop::terminalArgv(const TerminalInfo& terminal, const QString& shell,
                                  const std::optional<QString>& command, const QString& directory) {
    const QStringList inner =
        command ? QStringList{shell, QStringLiteral("-lic"),
                              QStringLiteral("%1; exec %2 -l").arg(*command, shellQuote(shell))}
                : QStringList{shell, QStringLiteral("-l")};
    QStringList out;
    out.reserve(terminal.argv.size() + inner.size());
    for (const QString& part : terminal.argv) {
        if (part == QLatin1String("{argv}"))
            out.append(inner);
        else
            out.append(QString(part).replace(QLatin1String("{dir}"), directory));
    }
    return out;
}

void Desktop::runInTerminal(const std::optional<QString>& command, const QString& directory) {
    const QString dir = directory.isEmpty() ? QDir::homePath() : directory;
    const QString shell = userShell();
    if (spawn(terminalArgv(terminal(), shell, command, dir), dir)) return;
    // Dernier recours : xdg-terminal-exec (standard en cours d'adoption).
    spawn(terminalArgv(TerminalInfo{{}, {}, {QStringLiteral("xdg-terminal-exec"), QStringLiteral("{argv}")}},
                       shell, command, dir),
          dir);
}

void Desktop::openWithEditor(const QString& path) {
    if (const auto e = editor()) spawn({e->command, path});
}

QList<TerminalInfo> Desktop::installedTerminals() {
    QList<TerminalInfo> out;
    for (const TerminalSpec& spec : TERMINALS)
        if (installed(spec.command)) out.append(toInfo(spec));
    return out;
}

QList<EditorInfo> Desktop::installedEditors() {
    QList<EditorInfo> out;
    for (const EditorSpec& spec : EDITORS)
        if (installed(spec.command))
            out.append({QString::fromLatin1(spec.command), QString::fromUtf8(spec.name)});
    return out;
}

TerminalInfo Desktop::terminal() const {
    const QList<TerminalInfo> found = installedTerminals();
    const QString chosen = m_settings.value(QStringLiteral("terminal")).toString();
    for (const TerminalInfo& t : found)
        if (t.command == chosen) return t;
    return found.isEmpty() ? toInfo(TERMINALS.back()) : found.first();
}

std::optional<EditorInfo> Desktop::editor() const {
    const QString chosen = m_settings.value(QStringLiteral("editor")).toString();
    if (chosen == QLatin1String("none")) return std::nullopt;
    const QList<EditorInfo> found = installedEditors();
    for (const EditorInfo& e : found)
        if (e.command == chosen) return e;
    if (found.isEmpty()) return std::nullopt;
    return found.first();
}

std::optional<QString> Desktop::applicationName(const QString& desktopId) {
    const QString path = QStandardPaths::locate(QStandardPaths::ApplicationsLocation, desktopId);
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly | QIODevice::Text)) return std::nullopt;
    const QString locale = QLocale().name();
    const QString language = locale.section(u'_', 0, 0);
    QString plain, byLanguage, byLocale;
    bool inEntry = false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith(u'[')) {
            inEntry = line == QLatin1String("[Desktop Entry]");
            continue;
        }
        if (!inEntry) continue;
        const qsizetype eq = line.indexOf(u'=');
        if (eq < 0) continue;
        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        if (key == QLatin1String("Name"))
            plain = value;
        else if (key == QStringLiteral("Name[%1]").arg(locale))
            byLocale = value;
        else if (key == QStringLiteral("Name[%1]").arg(language))
            byLanguage = value;
    }
    for (const QString& name : {byLocale, byLanguage, plain})
        if (!name.isEmpty()) return name;
    return std::nullopt;
}

QString Desktop::fileManagerName() const {
    if (!m_fileManagerName) {
        QProcess mime;
        mime.start(QStringLiteral("xdg-mime"),
                   {QStringLiteral("query"), QStringLiteral("default"), QStringLiteral("inode/directory")});
        std::optional<QString> name;
        if (mime.waitForFinished(XDG_MIME_TIMEOUT_MS) && mime.exitCode() == 0) {
            const QString id = QString::fromUtf8(mime.readAllStandardOutput()).trimmed().section(u';', 0, 0);
            if (!id.isEmpty()) name = applicationName(id);
        }
        m_fileManagerName = name.value_or(QStringLiteral("le gestionnaire de fichiers"));
    }
    return *m_fileManagerName;
}

void Desktop::reveal(const QStringList& paths) {
    if (paths.isEmpty()) return;
    QStringList uris;
    uris.reserve(paths.size());
    for (const QString& path : paths)
        uris.append(QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded));
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("/org/freedesktop/FileManager1"),
        QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("ShowItems"));
    call << uris << QString();
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        openFolder(paths.first());
        return;
    }
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, SHOW_ITEMS_TIMEOUT_MS), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, first = paths.first()] {
        watcher->deleteLater();
        if (watcher->isError()) openFolder(first);
    });
}

} // namespace hello
