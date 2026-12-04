#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <optional>
#include <vector>

#include "core/desktop_actions.hpp"

namespace hello {

class Settings;

struct TerminalInfo {
    QString command;
    QString name;
    // Gabarit de la ligne de commande : {dir} et {argv} remplacés.
    QStringList argv;
};

// Intégration au bureau (hello/desktop.py) : ouvrir, afficher dans le gestionnaire de fichiers, nom de
// celui-ci, terminal et éditeur choisis dans les réglages. Seule implémentation de DesktopActions.
class Desktop : public QObject, public DesktopActions {
    Q_OBJECT

public:
    static constexpr int SHOW_ITEMS_TIMEOUT_MS = 2000;

    explicit Desktop(Settings& settings, QObject* parent = nullptr);

    // Lance un programme détaché (il survit à Hello), dans `directory` (dossier personnel par défaut).
    static bool spawn(const QStringList& argv, const QString& directory = {});
    // Ouvre un fichier ou un dossier avec l'application par défaut, une URI (https:, mailto:…).
    void openPath(const QString& path) override;
    void openUri(const QString& uri) override;
    // Sans org.freedesktop.FileManager1, ouvre le dossier du premier.
    void reveal(const QStringList& paths) override;
    QString fileManagerName() const override;
    // Terminal choisi dans les réglages s'il est installé, sinon le premier installé, sinon XTerm.
    TerminalInfo terminal() const;
    QString terminalName() const override { return terminal().name; }
    std::optional<EditorInfo> editor() const override;
    void openWithEditor(const QString& path) override;
    // Repli : xdg-terminal-exec.
    void runInTerminal(const std::optional<QString>& command = std::nullopt,
                       const QString& directory = {}) override;
    QString userShell() const override;

    // Ligne de commande du terminal (desktop.run_in_terminal) : {dir} et {argv} du gabarit remplacés.
    static QStringList terminalArgv(const TerminalInfo& terminal, const QString& shell,
                                    const std::optional<QString>& command, const QString& directory);

    // Nom affiché d'une application d'après son .desktop (Name[fr_FR], Name[fr], Name).
    static std::optional<QString> applicationName(const QString& desktopId);
    static std::vector<TerminalInfo> installedTerminals();
    static std::vector<EditorInfo> installedEditors();

private:
    Settings& m_settings;
    mutable std::optional<QString> m_fileManagerName;
};

} // namespace hello
