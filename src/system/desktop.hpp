#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <optional>

namespace hello {

class Settings;

struct TerminalInfo {
    QString command;
    QString name;
    // Gabarit de la ligne de commande : {dir} et {argv} remplacés.
    QStringList argv;
};

struct EditorInfo {
    QString command;
    QString name;
};

// Intégration au bureau (hello/desktop.py) : ouvrir, afficher dans le gestionnaire de fichiers, nom de
// celui-ci, terminal et éditeur choisis dans les réglages. Ses méthodes reprennent celles de DesktopActions
// (tâche 5) pour pouvoir l'implémenter à la fusion.
class Desktop : public QObject {
    Q_OBJECT

public:
    static constexpr int SHOW_ITEMS_TIMEOUT_MS = 2000;

    explicit Desktop(Settings& settings, QObject* parent = nullptr);

    // Lance un programme détaché (il survit à Hello), dans `directory` (dossier personnel par défaut).
    static bool spawn(const QStringList& argv, const QString& directory = {});
    // Ouvre un fichier ou un dossier avec l'application par défaut, une URI (https:, mailto:…).
    void openPath(const QString& path);
    void openUri(const QString& uri);
    // Afficher dans le gestionnaire de fichiers (Dolphin, Nautilus…), fichiers sélectionnés ; sans
    // org.freedesktop.FileManager1, ouvre le dossier du premier.
    void reveal(const QStringList& paths);
    // Nom du gestionnaire de fichiers par défaut (« Dolphin »), sinon « le gestionnaire de fichiers ».
    QString fileManagerName() const;
    // Terminal choisi dans les réglages s'il est installé, sinon le premier installé, sinon XTerm.
    TerminalInfo terminal() const;
    QString terminalName() const { return terminal().name; }
    // Éditeur choisi (« none » : désactivé), sinon le premier installé.
    std::optional<EditorInfo> editor() const;
    void openWithEditor(const QString& path);
    // Lance `command` dans le terminal choisi, dans `directory`, puis laisse un shell ouvert ; sans commande,
    // un shell seul. Repli : xdg-terminal-exec.
    void runInTerminal(const std::optional<QString>& command = std::nullopt, const QString& directory = {});

    // $SHELL, sinon zsh, sinon /bin/bash.
    static QString userShell();
    // Ligne de commande du terminal (desktop.run_in_terminal) : {dir} et {argv} du gabarit remplacés.
    static QStringList terminalArgv(const TerminalInfo& terminal, const QString& shell,
                                    const std::optional<QString>& command, const QString& directory);
    // shlex.quote et shlex.join.
    static QString shellQuote(const QString& word);
    static QString shellJoin(const QStringList& words);

    // Nom affiché d'une application d'après son .desktop (Name[fr_FR], Name[fr], Name).
    static std::optional<QString> applicationName(const QString& desktopId);
    static QList<TerminalInfo> installedTerminals();
    static QList<EditorInfo> installedEditors();

private:
    Settings& m_settings;
    mutable std::optional<QString> m_fileManagerName;
};

} // namespace hello
