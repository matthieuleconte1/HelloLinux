#pragma once

#include <QString>
#include <QStringList>
#include <optional>

namespace hello {

class Settings;

struct EditorInfo {
    QString command;
    QString name;
};

// Interface des actions bureau (remplaçable par src/system/desktop de la tâche 2).
class DesktopActions {
public:
    virtual ~DesktopActions() = default;

    virtual QString userShell() const = 0;
    virtual QString terminalName() const = 0;
    virtual std::optional<EditorInfo> editor() const = 0;
    virtual QString fileManagerName() const = 0;
    virtual void openPath(const QString& path) = 0;
    virtual void openUri(const QString& uri) = 0;
    virtual void reveal(const QStringList& paths) = 0;
    virtual void runInTerminal(const std::optional<QString>& command = std::nullopt,
                               const QString& directory = {}) = 0;
    virtual void openWithEditor(const QString& path) = 0;
};

// Implémentation par défaut (xdg-open, $TERMINAL, réglages terminal/editor, D-Bus FileManager1).
class DefaultDesktopActions : public DesktopActions {
public:
    explicit DefaultDesktopActions(Settings& settings);

    QString userShell() const override;
    QString terminalName() const override;
    std::optional<EditorInfo> editor() const override;
    QString fileManagerName() const override;
    void openPath(const QString& path) override;
    void openUri(const QString& uri) override;
    void reveal(const QStringList& paths) override;
    void runInTerminal(const std::optional<QString>& command = std::nullopt,
                       const QString& directory = {}) override;
    void openWithEditor(const QString& path) override;

private:
    struct TerminalSpec {
        QString command;
        QString name;
        QStringList argsTemplate;
    };

    TerminalSpec resolveTerminal() const;
    QString resolveFileManagerName() const;

    Settings& m_settings;
    mutable std::optional<QString> m_fileManagerName;
};

} // namespace hello
