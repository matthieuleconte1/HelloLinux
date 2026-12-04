#pragma once

#include <QString>
#include <QStringList>
#include <optional>

namespace hello {

struct EditorInfo {
    QString command;
    QString name;
};

// Actions de bureau dont dépendent la recherche et les lots (ouvrir, afficher, terminal, éditeur). Unique
// implémentation : hello::Desktop (src/system/desktop), enregistrée par registerDesktop ; les tests en
// fournissent des doublures.
class DesktopActions {
public:
    virtual ~DesktopActions() = default;

    // $SHELL, sinon zsh, sinon /bin/bash.
    virtual QString userShell() const = 0;
    virtual QString terminalName() const = 0;
    // Éditeur choisi (« none » : désactivé), sinon le premier installé.
    virtual std::optional<EditorInfo> editor() const = 0;
    // Nom du gestionnaire de fichiers par défaut (« Dolphin »), sinon « le gestionnaire de fichiers ».
    virtual QString fileManagerName() const = 0;
    virtual void openPath(const QString& path) = 0;
    virtual void openUri(const QString& uri) = 0;
    // Afficher dans le gestionnaire de fichiers, fichiers sélectionnés.
    virtual void reveal(const QStringList& paths) = 0;
    // Lance `command` dans le terminal choisi, dans `directory`, puis laisse un shell ouvert ; sans commande,
    // un shell seul.
    virtual void runInTerminal(const std::optional<QString>& command = std::nullopt,
                               const QString& directory = {}) = 0;
    virtual void openWithEditor(const QString& path) = 0;
};

} // namespace hello
