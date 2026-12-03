#pragma once

#include <QString>
#include <QStringList>
#include <cstdint>
#include <optional>
#include <vector>

#include "search/app_index.hpp"

namespace hello::uninstall {

struct CommandResult {
    int exitCode = -1;
    QString stdOut;
    QString stdErr;
};

// Interface d'exécution de commandes système (injectée pour ne jamais rien désinstaller en test).
class CommandRunner {
public:
    virtual ~CommandRunner() = default;
    virtual QString findExecutable(const QString& name) const = 0;
    virtual CommandResult run(const QString& program, const QStringList& args, int timeoutMs = 5000) = 0;
};

class SystemCommandRunner : public CommandRunner {
public:
    QString findExecutable(const QString& name) const override;
    CommandResult run(const QString& program, const QStringList& args, int timeoutMs = 5000) override;
};

enum class Origin {
    Flatpak,
    Package,
    Local,
    Unknown,
};

enum class PackageManager {
    None,
    Pacman,
    Apt,
    Dnf,
    Zypper,
};

struct Leftover {
    QString path;
    std::optional<std::uint64_t> size;
    QString kind;
    bool keepByDefault = false;
};

struct Plan {
    App app;
    Origin origin = Origin::Unknown;
    PackageManager packageManager = PackageManager::None;
    QString packageName;
    QStringList removeCommand; // lancée en arrière-plan (Flatpak seulement)
    QStringList
        terminalCommand; // paquet du système : lancée dans le terminal, qui montre ce qui part (comme la 2.1)
    QString displayCommand;
    std::vector<Leftover> files;

    QString sourceLabel() const;
};

// Répertoires XDG et HOME utilisés par le planificateur.
struct PlannerEnvironment {
    QString homeDir;
    QString configHome;
    QString dataHome;
    QString stateHome;
    QString cacheHome;

    static PlannerEnvironment fromProcessEnvironment();
};

class Planner {
public:
    explicit Planner(CommandRunner& runner,
                     PlannerEnvironment env = PlannerEnvironment::fromProcessEnvironment());

    Plan plan(const App& app, bool computeSizes = true) const;
    std::vector<Leftover> findLeftovers(const App& app, bool computeSizes = true) const;

    const PlannerEnvironment& environment() const { return m_env; }

    static std::uint64_t measureSize(const QString& path);
    static QString formatSize(std::optional<std::uint64_t> bytes);
    static QString abbreviatePath(const QString& path, const QString& homeDir);

private:
    CommandRunner& m_runner;
    PlannerEnvironment m_env;
};

} // namespace hello::uninstall
