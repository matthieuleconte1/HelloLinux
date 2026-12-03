#pragma once

#include <QString>
#include <vector>

#include "core/registries.hpp"

namespace hello {

class DesktopActions;
class FilesService;
class FolderJump;
class LauncherModel;
class OutputHost;
class PortsService;
class ProcessService;
class Settings;
class ShellHistory;
class ShellPathCache;

Item makeRunItem(const QString& command, bool history, LauncherModel& launcher, DesktopActions& desktop,
                 ShellHistory& shellHistory, OutputHost& outputHost);

// Source racine Leading : >, $, cd, z, kill, port, ip, open/xdg-open, chemins ~/ / ./ ../
class TerminalRootSource : public RootSource {
public:
    TerminalRootSource(Settings& settings, LauncherModel& launcher, DesktopActions& desktop,
                       ShellHistory& history, OutputHost& outputHost, FilesService& files,
                       FolderJump& folderJump, ProcessService& processes, PortsService& ports);

    Placement placement() const override { return Placement::Leading; }
    std::vector<Item> items(const RootQuery& query, const std::vector<Item>& soFar) override;

private:
    Settings& m_settings;
    LauncherModel& m_launcher;
    DesktopActions& m_desktop;
    ShellHistory& m_history;
    OutputHost& m_outputHost;
    FilesService& m_files;
    FolderJump& m_folderJump;
    ProcessService& m_processes;
    PortsService& m_ports;
};

// Source racine Fallback : commande shell + historique si le premier mot est un exécutable.
class ShellHistoryFallbackSource : public RootSource {
public:
    ShellHistoryFallbackSource(Settings& settings, LauncherModel& launcher, DesktopActions& desktop,
                               ShellHistory& history, ShellPathCache& pathCache, OutputHost& outputHost);

    Placement placement() const override { return Placement::Fallback; }
    std::vector<Item> items(const RootQuery& query, const std::vector<Item>& soFar) override;

private:
    Settings& m_settings;
    LauncherModel& m_launcher;
    DesktopActions& m_desktop;
    ShellHistory& m_history;
    ShellPathCache& m_pathCache;
    OutputHost& m_outputHost;
};

} // namespace hello
