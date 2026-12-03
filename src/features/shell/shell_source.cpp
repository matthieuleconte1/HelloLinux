#include "features/shell/shell_source.hpp"

#include <QFileInfo>
#include <algorithm>
#include <ranges>
#include <set>

#include "core/launcher_model.hpp"
#include "core/settings.hpp"
#include "features/files/files_service.hpp"
#include "features/files/folder_jump.hpp"
#include "features/files/paths_utils.hpp"
#include "features/process/network_info.hpp"
#include "features/process/ports_service.hpp"
#include "features/process/process_service.hpp"
#include "features/shell/desktop_actions.hpp"
#include "features/shell/output_host.hpp"
#include "features/shell/shell_history.hpp"
#include "features/shell/shell_utils.hpp"

namespace hello {

namespace {

bool isAllDigits(QStringView s) {
    return !s.isEmpty() && std::ranges::all_of(s, [](QChar c) { return c.isDigit(); });
}

} // namespace

Item makeRunItem(const QString& command, bool history, LauncherModel& launcher, DesktopActions& desktop,
                 ShellHistory& shellHistory, OutputHost& outputHost) {
    const QString sh = QFileInfo(desktop.userShell()).fileName();
    Item item;
    item.id = (history ? QStringLiteral("hist:") : QStringLiteral("run:")) + command;
    item.title = command;
    if (!history) item.subtitle = QStringLiteral("Exécuter dans %1 depuis ~").arg(sh);
    item.icon = Icon::symbol(history ? QStringLiteral("hello-history-symbolic")
                                     : QStringLiteral("hello-terminal-symbolic"),
                             QStringLiteral("#5E5C64"));
    item.kind = ItemKind::Terminal;
    item.accessory = history ? QStringLiteral("Historique") : QStringLiteral("Shell");
    item.primary =
        Action{QStringLiteral("Exécuter"), [command, &outputHost] { outputHost.startRun(command); }};
    item.secondary =
        Action{QStringLiteral("Dans le terminal"), [command, &launcher, &desktop, &shellHistory] {
                   shellHistory.record(command);
                   emit launcher.requestHide(false);
                   desktop.runInTerminal(command);
               }};
    item.completion = QStringLiteral("> ") + command;
    item.copyText = command;
    return item;
}

TerminalRootSource::TerminalRootSource(Settings& settings, LauncherModel& launcher, DesktopActions& desktop,
                                       ShellHistory& history, OutputHost& outputHost, FilesService& files,
                                       FolderJump& folderJump, ProcessService& processes, PortsService& ports)
    : m_settings(settings), m_launcher(launcher), m_desktop(desktop), m_history(history),
      m_outputHost(outputHost), m_files(files), m_folderJump(folderJump), m_processes(processes),
      m_ports(ports) {}

std::vector<Item> TerminalRootSource::items(const RootQuery& query, const std::vector<Item>&) {
    if (!m_settings.value(QStringLiteral("shellCommands")).toBool()) return {};
    const QString& q = query.trimmed;
    const auto [word, rest] = shell_utils::splitFirst(q);

    if (q.startsWith(u'>') || q.startsWith(u'$')) {
        const QString command = q.mid(1).trimmed();
        std::vector<Item> out;
        if (!command.isEmpty())
            out.emplace_back(makeRunItem(command, false, m_launcher, m_desktop, m_history, m_outputHost));
        const QStringList pastList = m_history.search(command, 10);
        for (qsizetype i = 0; i < pastList.size(); ++i) {
            const QString& past = pastList[i];
            if (past == command) continue;
            Item item = makeRunItem(past, true, m_launcher, m_desktop, m_history, m_outputHost);
            item.section = QStringLiteral("Historique");
            out.emplace_back(std::move(item));
        }
        return out;
    }

    const QString w = word.toLower();
    if (w == QLatin1String("kill") || w == QLatin1String("killall") || w == QLatin1String("pkill"))
        return m_processes.processItems(rest);
    if (w == QLatin1String("port") || w == QLatin1String("ports")) return m_ports.portItems(rest);
    if (w == QLatin1String("ip") && rest.isEmpty()) return network_info::ipItems(m_launcher);
    if (w == QLatin1String("z")) {
        std::vector<Item> out;
        const QStringList candidates = m_folderJump.candidates(rest, 8);
        out.reserve(static_cast<std::size_t>(candidates.size()));
        const QString home = m_files.homeDir();
        for (const QString& p : candidates) {
            const QString comp = QStringLiteral("cd ") + files::abbreviatePath(p, home) + u'/';
            out.emplace_back(m_files.pathItem(p, comp, rest));
        }
        return out;
    }
    if (q.startsWith(u':') && isAllDigits(QStringView(q).mid(1))) return m_ports.portItems(q.mid(1));
    if (shell_utils::hasOperators(q)) return {};

    if (word == QLatin1String("cd")) {
        std::vector<Item> out =
            m_files.pathItems(rest.isEmpty() ? QStringLiteral("~") : rest, QStringLiteral("cd "), true, rest);
        if (!rest.isEmpty() && !rest.contains(u'/') && !rest.startsWith(u'~') && !rest.startsWith(u'.')) {
            std::set<QString> known;
            for (const Item& item : out)
                known.insert(item.id);
            const QString home = m_files.homeDir();
            for (const QString& path : m_folderJump.candidates(rest, 6)) {
                if (known.contains(QStringLiteral("path:") + path)) continue;
                const QString comp = QStringLiteral("cd ") + files::abbreviatePath(path, home) + u'/';
                Item item = m_files.pathItem(path, comp, rest);
                item.section = QStringLiteral("Dossiers fréquents");
                out.emplace_back(std::move(item));
            }
        }
        return out;
    }

    if ((word == QLatin1String("open") || word == QLatin1String("xdg-open")) && !rest.isEmpty() &&
        !rest.startsWith(u'-')) {
        return m_files.pathItems(rest, word + u' ', false, rest);
    }

    if (q.startsWith(u'~') || q.startsWith(u'/') || q.startsWith(QLatin1String("./")) ||
        q.startsWith(QLatin1String("../"))) {
        return m_files.pathItems(q, QString(), false, q);
    }
    return {};
}

ShellHistoryFallbackSource::ShellHistoryFallbackSource(Settings& settings, LauncherModel& launcher,
                                                       DesktopActions& desktop, ShellHistory& history,
                                                       ShellPathCache& pathCache, OutputHost& outputHost)
    : m_settings(settings), m_launcher(launcher), m_desktop(desktop), m_history(history),
      m_pathCache(pathCache), m_outputHost(outputHost) {}

std::vector<Item> ShellHistoryFallbackSource::items(const RootQuery& query, const std::vector<Item>& soFar) {
    if (!m_settings.value(QStringLiteral("shellCommands")).toBool()) return {};
    const bool hasTerminalAlready = std::ranges::any_of(soFar, [](const Item& item) {
        return item.id.startsWith(QLatin1String("run:")) || item.id.startsWith(QLatin1String("proc:")) ||
               item.id.startsWith(QLatin1String("port"));
    });
    if (hasTerminalAlready) return {};

    const auto [word, _] = shell_utils::splitFirst(query.trimmed);
    if (!m_pathCache.isCommand(word)) return {};

    std::vector<Item> out;
    out.emplace_back(makeRunItem(query.trimmed, false, m_launcher, m_desktop, m_history, m_outputHost));
    for (const QString& past : m_history.search(query.trimmed, 4)) {
        if (past != query.trimmed)
            out.emplace_back(makeRunItem(past, true, m_launcher, m_desktop, m_history, m_outputHost));
    }
    return out;
}

} // namespace hello
