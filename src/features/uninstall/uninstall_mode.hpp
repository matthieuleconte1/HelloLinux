#pragma once

#include <QObject>
#include <QString>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <vector>

#include "core/registries.hpp"
#include "features/uninstall/executor.hpp"
#include "features/uninstall/planner.hpp"

namespace hello {

class AppIndex;
class ApplicationContext;
class LauncherModel;

namespace uninstall {

// Orchestre la planification, la sélection des restes, la double confirmation et l'exécution.
class UninstallController : public QObject {
    Q_OBJECT

signals:
    void planChanged();

public:
    using RevealHandler = std::function<void(const QString&)>;
    using TerminalHandler = std::function<void(const QStringList&)>;
    using QuitAppHandler = std::function<void(const App&)>;
    using ClockNow = std::function<DoubleConfirmation::Clock::time_point()>;

    UninstallController(AppIndex& apps, LauncherModel& launcher, std::shared_ptr<CommandRunner> runner,
                        std::shared_ptr<FileTrasher> trasher,
                        PlannerEnvironment env = PlannerEnvironment::fromProcessEnvironment(),
                        QObject* parent = nullptr);
    ~UninstallController() override;

    void setAsync(bool async) { m_async = async; }
    void setRevealHandler(RevealHandler handler) { m_revealHandler = std::move(handler); }
    void setTerminalHandler(TerminalHandler handler) { m_terminalHandler = std::move(handler); }
    void setQuitAppHandler(QuitAppHandler handler) { m_quitAppHandler = std::move(handler); }
    void setClockNow(ClockNow now) { m_now = std::move(now); }

    void startUninstall(const App& app);
    void togglePath(const QString& path);
    void toggleAll();
    void revealPath(const QString& path);
    void requestPerformUninstall();
    void resetConfirmation();

    const std::optional<Plan>& currentPlan() const { return m_plan; }
    const std::set<QString>& checkedPaths() const { return m_checked; }
    bool isUninstalling() const { return m_uninstalling; }
    const PlannerEnvironment& environment() const { return m_env; }

private:
    void showPlan(Plan plan, std::uint64_t requestId);
    void finishUninstall(const QString& appName, const ExecutionResult& result);
    void joinWorkers();
    void pruneFinishedWorkers();

    AppIndex& m_apps;
    LauncherModel& m_launcher;
    std::shared_ptr<CommandRunner> m_runner;
    std::shared_ptr<FileTrasher> m_trasher;
    PlannerEnvironment m_env;

    std::optional<Plan> m_plan;
    std::set<QString> m_checked;
    DoubleConfirmation m_confirm;
    bool m_uninstalling = false;
    bool m_async = true;
    std::uint64_t m_requestId = 0;

    RevealHandler m_revealHandler;
    TerminalHandler m_terminalHandler;
    QuitAppHandler m_quitAppHandler;
    ClockNow m_now;

    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };

    std::shared_ptr<std::atomic<bool>> m_alive;
    std::vector<Worker> m_workers;
};

// Mode « uninstall » : choisir l'application à désinstaller.
class UninstallPickerMode : public Mode {
    Q_OBJECT

public:
    UninstallPickerMode(AppIndex& apps, UninstallController& controller, QObject* parent = nullptr);

    QString id() const override { return QStringLiteral("uninstall"); }
    QString title() const override { return QStringLiteral("Désinstaller"); }
    QString icon() const override { return QStringLiteral("hello-trash-symbolic"); }
    QString placeholder() const override { return QStringLiteral("Quelle application désinstaller ?"); }
    std::vector<Item> items(const QString& query) override;

private:
    AppIndex& m_apps;
    UninstallController& m_controller;
};

// Mode « uninstallFiles » : choisir les fichiers à supprimer / garder et lancer la désinstallation.
class UninstallFilesMode : public Mode {
    Q_OBJECT

public:
    explicit UninstallFilesMode(UninstallController& controller, QObject* parent = nullptr);

    QString id() const override { return QStringLiteral("uninstallFiles"); }
    QString title() const override { return QStringLiteral("Désinstaller"); }
    QString icon() const override { return QStringLiteral("hello-trash-symbolic"); }
    QString placeholder() const override { return QStringLiteral("Filtrer les fichiers…"); }
    std::vector<Item> items(const QString& query) override;
    bool onComplete() override;

private:
    UninstallController& m_controller;
};

} // namespace uninstall

void registerUninstall(ApplicationContext& ctx);

} // namespace hello
