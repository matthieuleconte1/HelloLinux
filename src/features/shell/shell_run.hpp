#pragma once

#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QStringDecoder>
#include <QTimer>
#include <chrono>
#include <cstddef>
#include <optional>
#include <sys/types.h>

#include "features/shell/terminal_buffer.hpp"

namespace hello {

// Commande shell exécutée dans un pseudo-terminal (PTY) pour conserver les couleurs ANSI.
class ShellRun : public QObject {
    Q_OBJECT

public:
    static constexpr std::size_t MAX_OUTPUT = 2'000'000;

    ShellRun(QString command, QString userShell, QString userPath, bool interactive, int columns = 100,
             QObject* parent = nullptr);
    ~ShellRun() override;

    void start();
    void cancel();

    const QString& command() const { return m_command; }
    const TerminalBuffer& buffer() const { return m_buffer; }
    QString output() const { return m_buffer.plainText(); }
    bool running() const { return m_running; }
    std::optional<int> status() const { return m_status; }
    QString elapsed() const;
    pid_t pid() const { return m_pid; }
    pid_t processGroup() const { return m_pgid; }

signals:
    void updated();
    void finished(int status);

private:
    void onReadable();
    void pollExit();
    void finishWithStatus(int wstatus);
    void scheduleRender();
    void closeFd();

    QString m_command;
    QString m_userShell;
    QString m_userPath;
    bool m_interactive = false;
    int m_columns = 100;

    TerminalBuffer m_buffer;
    QStringDecoder m_decoder{QStringDecoder::Utf8};
    bool m_running = false;
    std::optional<int> m_status;
    std::chrono::steady_clock::time_point m_startedAt{};
    std::optional<std::chrono::steady_clock::time_point> m_finishedAt;

    pid_t m_pid = -1;
    pid_t m_pgid = -1;
    int m_fd = -1;
    bool m_cancelled = false;
    std::size_t m_received = 0;
    QSocketNotifier* m_notifier = nullptr;
    QTimer m_renderTimer;
    QTimer m_reapTimer;
    QTimer m_forceKillTimer;
};

} // namespace hello
