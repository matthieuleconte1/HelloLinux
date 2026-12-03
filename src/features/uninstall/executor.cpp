#include "features/uninstall/executor.hpp"

#include <QDir>
#include <QFile>
#include <sys/stat.h>

namespace hello::uninstall {

namespace {

bool pathLexists(const QString& path) {
    struct stat st{};
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0;
}

} // namespace

bool DoubleConfirmation::press(const QString& action, Clock::time_point now) {
    if (m_action && *m_action == action && now < m_deadline) {
        reset();
        return true;
    }
    m_action = action;
    m_deadline = now + WINDOW;
    return false;
}

bool DoubleConfirmation::isPending(const QString& action, Clock::time_point now) const {
    return m_action && *m_action == action && now < m_deadline;
}

void DoubleConfirmation::reset() {
    m_action.reset();
    m_deadline = {};
}

bool SystemFileTrasher::trash(const QString& path) {
    return QFile::moveToTrash(path);
}

Executor::Executor(CommandRunner& runner, FileTrasher& trasher) : m_runner(runner), m_trasher(trasher) {}

ExecutionResult Executor::execute(const Plan& plan, const std::set<QString>& selectedPaths) const {
    ExecutionResult result;
    const QString cleanAppPath = QDir::cleanPath(plan.app.path);
    const bool managedByCommand = !plan.removeCommand.isEmpty() || !plan.terminalCommand.isEmpty();

    bool removeApp = false;
    std::vector<const Leftover*> selected;
    selected.reserve(plan.files.size());
    for (const Leftover& f : plan.files) {
        if (!selectedPaths.contains(f.path)) continue;
        selected.emplace_back(&f);
        result.totalBytes += f.size.value_or(0);
        if (QDir::cleanPath(f.path) == cleanAppPath) removeApp = true;
    }

    for (const Leftover* f : selected) {
        if (QDir::cleanPath(f->path) == cleanAppPath && managedByCommand) {
            continue; // retiré par Flatpak ou le gestionnaire de paquets
        }
        if (pathLexists(f->path) && !m_trasher.trash(f->path)) {
            result.failedPaths.append(f->path);
        } else {
            ++result.done;
        }
    }

    if (removeApp && !plan.terminalCommand.isEmpty()) result.terminalCommand = plan.terminalCommand;

    if (removeApp && !plan.removeCommand.isEmpty()) {
        const QString program = plan.removeCommand.first();
        const QStringList args = plan.removeCommand.mid(1);
        const CommandResult out = m_runner.run(program, args, COMMAND_TIMEOUT_MS);
        result.commandSucceeded = (out.exitCode == 0);
        if (result.commandSucceeded) ++result.done;
    }

    return result;
}

} // namespace hello::uninstall
