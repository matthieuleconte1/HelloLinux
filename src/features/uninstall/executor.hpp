#pragma once

#include <QString>
#include <QStringList>
#include <chrono>
#include <cstdint>
#include <optional>
#include <set>

#include "features/uninstall/planner.hpp"

namespace hello::uninstall {

// Deux pressions distinctes pour la même action dans une fenêtre courte (miroir de confirm.py).
class DoubleConfirmation {
public:
    static constexpr auto WINDOW = std::chrono::milliseconds(2500);
    using Clock = std::chrono::steady_clock;

    bool press(const QString& action, Clock::time_point now = Clock::now());
    bool isPending(const QString& action, Clock::time_point now = Clock::now()) const;
    void reset();

private:
    std::optional<QString> m_action;
    Clock::time_point m_deadline{};
};

// Interface de mise à la corbeille (injectée pour ne jamais supprimer de vrais fichiers en test).
class FileTrasher {
public:
    virtual ~FileTrasher() = default;
    virtual bool trash(const QString& path) = 0;
};

class SystemFileTrasher : public FileTrasher {
public:
    bool trash(const QString& path) override;
};

struct ExecutionResult {
    int done = 0;
    QStringList failedPaths;
    bool commandSucceeded = true;
    std::uint64_t totalBytes = 0;
    QStringList terminalCommand; // à lancer dans le terminal une fois Hello masqué (paquet du système)

    int failureCount() const { return static_cast<int>(failedPaths.size()) + (commandSucceeded ? 0 : 1); }
    bool ok() const { return failureCount() == 0; }
};

class Executor {
public:
    static constexpr int COMMAND_TIMEOUT_MS = 600'000;

    Executor(CommandRunner& runner, FileTrasher& trasher);

    ExecutionResult execute(const Plan& plan, const std::set<QString>& selectedPaths) const;

private:
    CommandRunner& m_runner;
    FileTrasher& m_trasher;
};

} // namespace hello::uninstall
