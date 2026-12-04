#pragma once

#include <QString>
#include <optional>
#include <vector>

#include "core/item.hpp"

namespace hello {

class DesktopActions;
class LauncherModel;
class Usage;

// Construction des items de fichiers et dossiers (cd, chemins, liens file://).
class FilesService {
public:
    FilesService(LauncherModel& launcher, Usage& usage, DesktopActions& desktop, QString homeDir = {});

    Item pathItem(const QString& path, const std::optional<QString>& completion,
                  const QString& learn = {}) const;
    std::vector<Item> pathItems(const QString& raw, const QString& prefix, bool foldersOnly,
                                const QString& learn) const;

    QString homeDir() const;

private:
    LauncherModel& m_launcher;
    Usage& m_usage;
    DesktopActions& m_desktop;
    QString m_homeDir;
};

} // namespace hello
