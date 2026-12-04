#include "features/shell/shell_run.hpp"

#include <QDir>
#include <QProcessEnvironment>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <pty.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "search/launch_env.hpp"

namespace hello {

namespace {

constexpr int RENDER_INTERVAL_MS = 50;
constexpr int REAP_POLL_MS = 20;
constexpr int FORCE_KILL_DELAY_MS = 800;

int waitStatusToExitCode(int wstatus) {
    if (WIFEXITED(wstatus)) return WEXITSTATUS(wstatus);
    if (WIFSIGNALED(wstatus)) return -WTERMSIG(wstatus);
    return wstatus;
}

// Jamais de repli sur kill(pid) : si le groupe n'existe plus, il n'y a plus rien à tuer, et ce numéro
// a pu être recyclé par un processus sans rapport.
void killProcessGroup(pid_t pgid, int sig) {
    if (pgid <= 0 || pgid == ::getpgrp()) return;
    ::kill(-pgid, sig);
}

} // namespace

ShellRun::ShellRun(QString command, QString userShell, QString userPath, bool interactive, int columns,
                   QObject* parent)
    : QObject(parent), m_command(std::move(command)), m_userShell(std::move(userShell)),
      m_userPath(std::move(userPath)), m_interactive(interactive), m_columns(columns) {
    m_renderTimer.setSingleShot(true);
    m_renderTimer.setInterval(RENDER_INTERVAL_MS);
    connect(&m_renderTimer, &QTimer::timeout, this, &ShellRun::updated);

    m_reapTimer.setInterval(REAP_POLL_MS);
    connect(&m_reapTimer, &QTimer::timeout, this, &ShellRun::pollExit);

    m_forceKillTimer.setSingleShot(true);
    m_forceKillTimer.setInterval(FORCE_KILL_DELAY_MS);
    connect(&m_forceKillTimer, &QTimer::timeout, this, [this] {
        if (m_running && m_pgid > 0) killProcessGroup(m_pgid, SIGTERM);
    });
}

ShellRun::~ShellRun() {
    m_renderTimer.stop();
    m_reapTimer.stop();
    m_forceKillTimer.stop();
    closeFd();
    // Le chef n'est pas encore récolté : son groupe existe encore et ne peut pas avoir été recyclé.
    if (m_pid > 0) {
        if (m_pgid > 0) killProcessGroup(m_pgid, SIGKILL);
        int wstatus = 0;
        ::waitpid(m_pid, &wstatus, 0);
        m_pid = -1;
    }
    m_pgid = -1;
}

QString ShellRun::elapsed() const {
    const auto end = m_finishedAt.value_or(std::chrono::steady_clock::now());
    const double seconds = std::max(0.0, std::chrono::duration<double>(end - m_startedAt).count());
    if (seconds < 60.0) {
        return QString::number(seconds, 'f', 1).replace(u'.', u',') + QStringLiteral(" s");
    }
    const int total = static_cast<int>(seconds);
    return QStringLiteral("%1 min %2 s").arg(total / 60).arg(total % 60, 2, 10, QChar(u'0'));
}

void ShellRun::start() {
    if (m_running) return;
    m_startedAt = std::chrono::steady_clock::now();
    m_finishedAt.reset();
    m_status.reset();
    m_received = 0;
    m_decoder.resetState();

    // Préparation avant forkpty pour que l'enfant n'appelle que des fonctions async-signal-safe.
    const QString sh = m_userShell.isEmpty() ? QStringLiteral("/bin/sh") : m_userShell;
    std::vector<std::string> argStorage;
    argStorage.emplace_back(sh.toStdString());
    argStorage.emplace_back("-l");
    if (m_interactive) argStorage.emplace_back("-i");
    argStorage.emplace_back("-c");
    argStorage.emplace_back(m_command.toStdString());

    std::vector<char*> argv;
    argv.reserve(argStorage.size() + 1);
    for (std::string& s : argStorage)
        argv.push_back(s.data());
    argv.push_back(nullptr);

    QProcessEnvironment env = launch_env::cleaned(QProcessEnvironment::systemEnvironment());
    env.remove(QStringLiteral("NO_COLOR"));
    env.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
    env.insert(QStringLiteral("COLORTERM"), QStringLiteral("truecolor"));
    env.insert(QStringLiteral("CLICOLOR"), QStringLiteral("1"));
    env.insert(QStringLiteral("FORCE_COLOR"), QStringLiteral("1"));
    env.insert(QStringLiteral("COLUMNS"), QString::number(m_columns));
    env.insert(QStringLiteral("PAGER"), QStringLiteral("cat"));
    env.insert(QStringLiteral("GIT_PAGER"), QStringLiteral("cat"));
    if (!m_userPath.isEmpty()) env.insert(QStringLiteral("PATH"), m_userPath);

    const QStringList envList = env.toStringList();
    std::vector<std::string> envStorage;
    envStorage.reserve(static_cast<std::size_t>(envList.size()));
    for (const QString& entry : envList)
        envStorage.emplace_back(entry.toStdString());
    std::vector<char*> envp;
    envp.reserve(envStorage.size() + 1);
    for (std::string& s : envStorage)
        envp.push_back(s.data());
    envp.push_back(nullptr);

    const std::string home = QDir::homePath().toStdString();

    struct winsize ws{};
    ws.ws_row = 40;
    ws.ws_col = static_cast<unsigned short>(std::clamp(m_columns, 20, 500));

    int masterFd = -1;
    const pid_t pid = ::forkpty(&masterFd, nullptr, nullptr, &ws);
    if (pid < 0) {
        m_buffer.feed(QString::fromLocal8Bit(std::strerror(errno)));
        m_status = -1;
        m_finishedAt = std::chrono::steady_clock::now();
        emit updated();
        emit finished(-1);
        return;
    }

    if (pid == 0) {
        if (::chdir(home.c_str()) != 0) {
            // Repli sur le répertoire courant si HOME est indisponible.
        }
        ::execve(argv[0], argv.data(), envp.data());
        ::_exit(127);
    }

    m_pid = pid;
    // forkpty appelle setsid() dans l'enfant : le PGID de la session créée vaut toujours m_pid.
    m_pgid = m_pid;
    m_cancelled = false;
    m_fd = masterFd;
    const int flags = ::fcntl(m_fd, F_GETFL, 0);
    if (flags >= 0) ::fcntl(m_fd, F_SETFL, flags | O_NONBLOCK);

    m_running = true;
    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &ShellRun::onReadable);
}

void ShellRun::closeFd() {
    if (m_notifier) {
        m_notifier->setEnabled(false);
        m_notifier->deleteLater();
        m_notifier = nullptr;
    }
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
}

void ShellRun::onReadable() {
    std::array<char, 65536> buf{};
    for (;;) {
        const ssize_t n = ::read(m_fd, buf.data(), buf.size());
        if (n > 0) {
            if (m_received < MAX_OUTPUT) {
                m_received += static_cast<std::size_t>(n);
                const QString decoded = m_decoder.decode(QByteArrayView(buf.data(), n));
                m_buffer.feed(decoded);
                scheduleRender();
            }
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
        // EOF ou EIO (fin de l'esclave PTY sous Linux)
        break;
    }

    const QString tail = m_decoder.decode(QByteArrayView{});
    if (!tail.isEmpty()) m_buffer.feed(tail);
    closeFd();
    pollExit();
    if (m_running) m_reapTimer.start();
}

void ShellRun::pollExit() {
    if (m_pid <= 0) return;
    int wstatus = 0;
    const pid_t res = ::waitpid(m_pid, &wstatus, WNOHANG);
    if (res == m_pid) {
        finishWithStatus(wstatus);
    } else if (res < 0 && errno == ECHILD) {
        finishWithStatus(0);
    }
}

void ShellRun::finishWithStatus(int wstatus) {
    m_reapTimer.stop();
    m_forceKillTimer.stop();
    m_renderTimer.stop();
    m_running = false;
    m_pid = -1;
    // Juste après la récolte, les restes du groupe (enfants en arrière-plan) sont encore visés par ce PGID.
    if (m_cancelled && m_pgid > 0) killProcessGroup(m_pgid, SIGTERM);
    m_pgid = -1;
    m_cancelled = false;
    m_finishedAt = std::chrono::steady_clock::now();
    m_status = waitStatusToExitCode(wstatus);
    emit updated();
    emit finished(*m_status);
}

void ShellRun::scheduleRender() {
    if (!m_renderTimer.isActive()) m_renderTimer.start();
}

void ShellRun::cancel() {
    if (!m_running || m_pid <= 0) return;
    m_cancelled = true;
    killProcessGroup(m_pid, SIGINT);
    if (!m_forceKillTimer.isActive()) m_forceKillTimer.start();
    if (!m_reapTimer.isActive()) m_reapTimer.start();
}

} // namespace hello
