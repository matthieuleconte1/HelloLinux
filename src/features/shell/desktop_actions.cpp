#include "features/shell/desktop_actions.hpp"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTextStream>
#include <QUrl>
#include <array>

#include "core/settings.hpp"
#include "features/shell/shell_utils.hpp"
#include "search/launch_env.hpp"

namespace hello {

namespace {

struct TerminalTableEntry {
    const char* cmd;
    const char* name;
    std::array<const char*, 6> args;
    std::size_t argCount;
};

constexpr auto TERMINALS = std::to_array<TerminalTableEntry>({
    {"ghostty", "Ghostty", {"ghostty", "--working-directory={dir}", "-e", "{argv}", nullptr, nullptr}, 4},
    {"kitty", "kitty", {"kitty", "--directory", "{dir}", "{argv}", nullptr, nullptr}, 4},
    {"wezterm", "WezTerm", {"wezterm", "start", "--cwd", "{dir}", "--", "{argv}"}, 6},
    {"alacritty",
     "Alacritty",
     {"alacritty", "--working-directory={dir}", "-e", "{argv}", nullptr, nullptr},
     4},
    {"foot", "foot", {"foot", "-D", "{dir}", "{argv}", nullptr, nullptr}, 4},
    {"konsole", "Konsole", {"konsole", "--workdir", "{dir}", "-e", "{argv}", nullptr}, 5},
    {"gnome-terminal",
     "Terminal GNOME",
     {"gnome-terminal", "--working-directory={dir}", "--", "{argv}", nullptr, nullptr},
     4},
    {"ptyxis", "Ptyxis", {"ptyxis", "--new-window", "--working-directory={dir}", "--", "{argv}", nullptr}, 5},
    {"xfce4-terminal",
     "Terminal Xfce",
     {"xfce4-terminal", "--working-directory={dir}", "-x", "{argv}", nullptr, nullptr},
     4},
    {"xterm", "XTerm", {"xterm", "-e", "{argv}", nullptr, nullptr, nullptr}, 3},
});

struct EditorTableEntry {
    const char* cmd;
    const char* name;
};

constexpr auto EDITORS = std::to_array<EditorTableEntry>({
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

bool spawnDetached(const QString& program, const QStringList& args, const QString& cwd = {}) {
    QProcess proc;
    proc.setProgram(program);
    proc.setArguments(args);
    proc.setWorkingDirectory(cwd.isEmpty() ? QDir::homePath() : cwd);
    proc.setProcessEnvironment(launch_env::cleaned(QProcessEnvironment::systemEnvironment()));
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.setStandardOutputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    return proc.startDetached();
}

QString desktopDisplayName(const QString& desktopId) {
    const QStringList dataDirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString& dir : dataDirs) {
        const QString filePath = dir + QStringLiteral("/applications/") + desktopId;
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        QTextStream in(&f);
        bool inEntry = false;
        QString fallbackName;
        QString frName;
        while (!in.atEnd()) {
            const QString line = in.readLine().trimmed();
            if (line.startsWith(u'[')) {
                inEntry = (line == QLatin1String("[Desktop Entry]"));
                continue;
            }
            if (!inEntry) continue;
            if (line.startsWith(QLatin1String("Name=")))
                fallbackName = line.mid(5).trimmed();
            else if (line.startsWith(QLatin1String("Name[fr]=")))
                frName = line.mid(9).trimmed();
        }
        if (!frName.isEmpty()) return frName;
        if (!fallbackName.isEmpty()) return fallbackName;
    }
    return {};
}

} // namespace

DefaultDesktopActions::DefaultDesktopActions(Settings& settings) : m_settings(settings) {}

QString DefaultDesktopActions::userShell() const {
    const QString envShell = qEnvironmentVariable("SHELL");
    if (!envShell.isEmpty()) return envShell;
    const QString zsh = QStandardPaths::findExecutable(QStringLiteral("zsh"));
    if (!zsh.isEmpty()) return zsh;
    return QStringLiteral("/bin/bash");
}

DefaultDesktopActions::TerminalSpec DefaultDesktopActions::resolveTerminal() const {
    const auto makeSpec = [](const TerminalTableEntry& e) {
        TerminalSpec spec;
        spec.command = QString::fromLatin1(e.cmd);
        spec.name = QString::fromUtf8(e.name);
        for (std::size_t i = 0; i < e.argCount; ++i)
            spec.argsTemplate.append(QString::fromLatin1(e.args[i]));
        return spec;
    };

    const QString preferred = m_settings.value(QStringLiteral("terminal")).toString().trimmed();
    const QString envTerm = QFileInfo(qEnvironmentVariable("TERMINAL")).fileName();

    std::optional<TerminalSpec> envMatch;
    std::optional<TerminalSpec> firstInstalled;
    for (const TerminalTableEntry& entry : TERMINALS) {
        const QString cmd = QString::fromLatin1(entry.cmd);
        if (QStandardPaths::findExecutable(cmd).isEmpty()) continue;
        if (!preferred.isEmpty() && cmd == preferred) return makeSpec(entry);
        if (!envTerm.isEmpty() && cmd == envTerm && !envMatch) envMatch = makeSpec(entry);
        if (!firstInstalled) firstInstalled = makeSpec(entry);
    }

    if (!preferred.isEmpty() && !QStandardPaths::findExecutable(preferred).isEmpty()) {
        return TerminalSpec{preferred,
                            QFileInfo(preferred).fileName(),
                            {preferred, QStringLiteral("-e"), QStringLiteral("{argv}")}};
    }
    if (envMatch) return *envMatch;
    if (!envTerm.isEmpty() && !QStandardPaths::findExecutable(envTerm).isEmpty()) {
        return TerminalSpec{envTerm, envTerm, {envTerm, QStringLiteral("-e"), QStringLiteral("{argv}")}};
    }
    if (firstInstalled) return *firstInstalled;
    return makeSpec(TERMINALS.back());
}

QString DefaultDesktopActions::terminalName() const {
    return resolveTerminal().name;
}

std::optional<EditorInfo> DefaultDesktopActions::editor() const {
    const QString preferred = m_settings.value(QStringLiteral("editor")).toString().trimmed();
    if (preferred == QLatin1String("none")) return std::nullopt;

    std::optional<EditorInfo> firstInstalled;
    for (const EditorTableEntry& entry : EDITORS) {
        const QString cmd = QString::fromLatin1(entry.cmd);
        if (QStandardPaths::findExecutable(cmd).isEmpty()) continue;
        const EditorInfo info{cmd, QString::fromUtf8(entry.name)};
        if (cmd == preferred) return info;
        if (!firstInstalled) firstInstalled = info;
    }
    return firstInstalled;
}

QString DefaultDesktopActions::resolveFileManagerName() const {
    if (!QStandardPaths::findExecutable(QStringLiteral("xdg-mime")).isEmpty()) {
        QProcess proc;
        proc.start(QStringLiteral("xdg-mime"),
                   {QStringLiteral("query"), QStringLiteral("default"), QStringLiteral("inode/directory")});
        if (proc.waitForFinished(1000) && proc.exitCode() == 0) {
            const QString desktopId = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
            if (!desktopId.isEmpty()) {
                const QString name = desktopDisplayName(desktopId);
                if (!name.isEmpty()) return name;
            }
        }
    }
    return QStringLiteral("le gestionnaire de fichiers");
}

QString DefaultDesktopActions::fileManagerName() const {
    if (!m_fileManagerName) m_fileManagerName = resolveFileManagerName();
    return *m_fileManagerName;
}

void DefaultDesktopActions::openPath(const QString& path) {
    spawnDetached(QStringLiteral("xdg-open"), {path});
}

void DefaultDesktopActions::openUri(const QString& uri) {
    spawnDetached(QStringLiteral("xdg-open"), {uri});
}

void DefaultDesktopActions::reveal(const QStringList& paths) {
    if (paths.isEmpty()) return;
    QStringList uris;
    uris.reserve(paths.size());
    for (const QString& p : paths)
        uris.append(QUrl::fromLocalFile(p).toString());

    QDBusInterface iface(QStringLiteral("org.freedesktop.FileManager1"),
                         QStringLiteral("/org/freedesktop/FileManager1"),
                         QStringLiteral("org.freedesktop.FileManager1"), QDBusConnection::sessionBus());
    if (iface.isValid()) {
        iface.setTimeout(2000);
        const QDBusMessage reply = iface.call(QStringLiteral("ShowItems"), uris, QString());
        if (reply.type() != QDBusMessage::ErrorMessage) return;
    }
    openPath(QFileInfo(paths.first()).absolutePath());
}

void DefaultDesktopActions::runInTerminal(const std::optional<QString>& command, const QString& directory) {
    const QString cwd = directory.isEmpty() ? QDir::homePath() : directory;
    const QString sh = userShell();
    QStringList argv;
    if (command && !command->isEmpty()) {
        argv = {sh, QStringLiteral("-lic"),
                QStringLiteral("%1; exec %2 -l").arg(*command, shell_utils::shellQuote(sh))};
    } else {
        argv = {sh, QStringLiteral("-l")};
    }

    const TerminalSpec spec = resolveTerminal();
    QStringList full;
    for (const QString& part : spec.argsTemplate) {
        if (part == QLatin1String("{argv}")) {
            full.append(argv);
        } else {
            QString replaced = part;
            replaced.replace(QLatin1String("{dir}"), cwd);
            full.append(replaced);
        }
    }
    if (!full.isEmpty() && spawnDetached(full.first(), full.mid(1), cwd)) return;
    spawnDetached(QStringLiteral("xdg-terminal-exec"), argv, cwd);
}

void DefaultDesktopActions::openWithEditor(const QString& path) {
    if (const auto ed = editor()) spawnDetached(ed->command, {path});
}

} // namespace hello
