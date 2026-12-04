#pragma once

#include "core/registries.hpp"

namespace hello {

class DesktopActions;
class FilesService;
class LauncherModel;

// Source racine Intercept pour les liens file:// tapés ou collés.
class FileUrlRootSource : public RootSource {
public:
    FileUrlRootSource(FilesService& files, LauncherModel& launcher, DesktopActions& desktop);

    Placement placement() const override { return Placement::Intercept; }
    int priority() const override { return 10; }
    std::optional<std::vector<Item>> intercept(const RootQuery& query) override;

private:
    FilesService& m_files;
    LauncherModel& m_launcher;
    DesktopActions& m_desktop;
};

} // namespace hello
