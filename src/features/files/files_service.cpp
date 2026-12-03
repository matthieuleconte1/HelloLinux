#include "features/files/files_service.hpp"

#include <QDir>
#include <QFileInfo>

#include "core/launcher_model.hpp"
#include "features/files/paths_utils.hpp"
#include "features/shell/desktop_actions.hpp"
#include "search/usage.hpp"

namespace hello {

FilesService::FilesService(LauncherModel& launcher, Usage& usage, DesktopActions& desktop, QString homeDir)
    : m_launcher(launcher), m_usage(usage), m_desktop(desktop), m_homeDir(std::move(homeDir)) {}

QString FilesService::homeDir() const {
    return m_homeDir.isEmpty() ? QDir::homePath() : m_homeDir;
}

Item FilesService::pathItem(const QString& path, const std::optional<QString>& completion,
                            const QString& learn) const {
    const QString home = homeDir();
    const bool folder = files::isFolder(path);
    const QString base = QFileInfo(path).fileName();
    const QString name = path == home ? QStringLiteral("Dossier personnel") : (base.isEmpty() ? path : base);
    const std::optional<QString> branch = folder ? files::gitBranch(path) : std::nullopt;
    const QString termName = m_desktop.terminalName();
    const std::optional<EditorInfo> ed = m_desktop.editor();

    auto remember = [folder, path, learn, &usage = m_usage] {
        if (folder) usage.record(QStringLiteral("path:") + path, learn);
    };

    Item item;
    item.id = QStringLiteral("path:") + path;
    item.title = name;
    item.subtitle = files::abbreviatePath(path, home);
    item.icon = Icon{Icon::File, path, {}};
    item.kind = folder ? ItemKind::Folder : ItemKind::File;
    item.accessory = branch ? QStringLiteral("⎇ %1").arg(*branch)
                            : (folder ? QStringLiteral("Dossier") : QStringLiteral("Fichier"));

    item.primary = Action{folder ? QStringLiteral("Ouvrir dans %1").arg(m_desktop.fileManagerName())
                                 : QStringLiteral("Ouvrir"),
                          [remember, path, &launcher = m_launcher, &desktop = m_desktop] {
                              remember();
                              emit launcher.requestHide(false);
                              desktop.openPath(path);
                          }};

    if (folder) {
        item.secondary = Action{QStringLiteral("Ouvrir dans %1").arg(termName),
                                [remember, path, &launcher = m_launcher, &desktop = m_desktop] {
                                    remember();
                                    emit launcher.requestHide(false);
                                    desktop.runInTerminal(std::nullopt, path);
                                }};
    } else {
        item.secondary = Action{QStringLiteral("Afficher dans le dossier"),
                                [path, &launcher = m_launcher, &desktop = m_desktop] {
                                    emit launcher.requestHide(false);
                                    desktop.reveal({path});
                                }};
    }

    if (ed) {
        item.tertiary = Action{QStringLiteral("Ouvrir dans %1").arg(ed->name),
                               [remember, path, &launcher = m_launcher, &desktop = m_desktop] {
                                   remember();
                                   emit launcher.requestHide(false);
                                   desktop.openWithEditor(path);
                               }};
    }

    item.completion = completion;
    item.copyText = path;
    return item;
}

std::vector<Item> FilesService::pathItems(const QString& raw, const QString& prefix, bool foldersOnly,
                                          const QString& learn) const {
    const QString home = homeDir();
    const QString path = files::expandPath(raw, home);
    std::vector<Item> out;
    const bool folder = files::isFolder(path);

    if (QFileInfo::exists(path) && (!foldersOnly || folder)) {
        const QString comp = prefix + files::abbreviatePath(path, home) +
                             ((folder && path != QLatin1String("/")) ? QStringLiteral("/") : QString());
        out.emplace_back(pathItem(path, comp, learn));
    }

    const QString lowerPath = path.toLower();
    for (const QString& candidate : files::completions(raw, foldersOnly, 8, home)) {
        if (candidate.toLower() == lowerPath) continue;
        const QString comp = prefix + files::abbreviatePath(candidate, home) +
                             (files::isFolder(candidate) ? QStringLiteral("/") : QString());
        out.emplace_back(pathItem(candidate, comp, learn));
    }
    return out;
}

} // namespace hello
