#include "features/files/file_url_source.hpp"

#include <QFileInfo>

#include "core/launcher_model.hpp"
#include "features/files/files_service.hpp"
#include "features/files/paths_utils.hpp"
#include "features/shell/desktop_actions.hpp"

namespace hello {

FileUrlRootSource::FileUrlRootSource(FilesService& files, LauncherModel& launcher, DesktopActions& desktop)
    : m_files(files), m_launcher(launcher), m_desktop(desktop) {}

std::optional<std::vector<Item>> FileUrlRootSource::intercept(const RootQuery& query) {
    const std::optional<QString> path = files::fileUrlPath(query.trimmed);
    if (!path) return std::nullopt;

    if (QFileInfo::exists(*path)) {
        Item item = m_files.pathItem(*path, std::nullopt);
        item.section = QStringLiteral("Lien vers un fichier");
        return std::vector<Item>{std::move(item)};
    }

    const QString folder = QFileInfo(*path).path();
    Item missing;
    missing.id = QStringLiteral("missing:") + *path;
    missing.title = QStringLiteral("Fichier introuvable");
    missing.subtitle = files::abbreviatePath(*path, m_files.homeDir());
    missing.icon = Icon::symbol(QStringLiteral("hello-folder-symbolic"));
    missing.kind = ItemKind::File;
    missing.primary = Action{QStringLiteral("Ouvrir le dossier"), [folder, this] {
                                 if (!files::isFolder(folder)) {
                                     m_launcher.showFlash(QStringLiteral("Le dossier n'existe pas non plus"));
                                     return;
                                 }
                                 emit m_launcher.requestHide(false);
                                 m_desktop.openPath(folder);
                             }};
    return std::vector<Item>{std::move(missing)};
}

} // namespace hello
