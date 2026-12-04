#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <functional>

class QQmlEngine;

namespace hello {

class Autostart;
class ClipboardStore;
class DataControl;
class DesktopActions;
class Hotkey;
class Settings;
class ShellHistory;
class Updater;
class Usage;
class WindowController;

namespace agent {
class AgentService;
}

// Dépendances injectées dans SettingsHost ; toutes les intégrations système sont facultatives pour les tests.
struct SettingsDeps {
    Settings& settings;
    QQmlEngine& engine;
    DesktopActions* desktop = nullptr;
    Hotkey* hotkey = nullptr;
    Autostart* autostart = nullptr;
    Updater* updater = nullptr;
    WindowController* window = nullptr;
    Usage* usage = nullptr;
    ClipboardStore* clipboard = nullptr;
    DataControl* dataControl = nullptr;
    ShellHistory* shellHistory = nullptr;
    agent::AgentService* agent = nullptr;
    std::function<void(const QString& trigger, bool force)> bindHotkey;
};

// View host C++ de la fenêtre des réglages (hello/prefs.py).
// Crée la fenêtre via QQmlComponent afin que WindowController (branché sur
// QQmlApplicationEngine::objectCreated) ne s'attache jamais à la fenêtre des réglages.
class SettingsHost : public QObject {
    Q_OBJECT
    Q_PROPERTY(
        QString currentSection READ currentSection WRITE setCurrentSection NOTIFY currentSectionChanged)
    Q_PROPERTY(QString currentSectionTitle READ currentSectionTitle NOTIFY currentSectionChanged)
    Q_PROPERTY(QVariantList sections READ sections CONSTANT)
    Q_PROPERTY(bool visible READ isOpen NOTIFY openChanged)
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

    // Couleurs sémantiques (statuts, boutons destructeurs), pour éviter toute couleur en dur côté QML.
    Q_PROPERTY(QString successTint READ successTint CONSTANT)
    Q_PROPERTY(QString warningTint READ warningTint CONSTANT)
    Q_PROPERTY(QString destructiveTint READ destructiveTint CONSTANT)

    // Général
    Q_PROPERTY(QVariantList hotkeyChoices READ hotkeyChoices CONSTANT)
    Q_PROPERTY(bool hotkeyActive READ hotkeyActive NOTIFY hotkeyChanged)
    Q_PROPERTY(QString hotkeyStatusDetail READ hotkeyStatusDetail NOTIFY hotkeyChanged)
    Q_PROPERTY(bool autostartEnabled READ autostartEnabled NOTIFY autostartChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString repo READ repo CONSTANT)
    Q_PROPERTY(QString updateStatusText READ updateStatusText NOTIFY updaterChanged)
    Q_PROPERTY(QString updateButtonLabel READ updateButtonLabel NOTIFY updaterChanged)
    Q_PROPERTY(bool updateBusy READ updateBusy NOTIFY updaterChanged)
    Q_PROPERTY(bool updateHasPending READ updateHasPending NOTIFY updaterChanged)
    Q_PROPERTY(QVariantList diagnostics READ diagnostics NOTIFY diagnosticsChanged)

    // Apparence
    Q_PROPERTY(QVariantList panelSizeChoices READ panelSizeChoices CONSTANT)
    Q_PROPERTY(QVariantList panelPositionChoices READ panelPositionChoices CONSTANT)
    Q_PROPERTY(QVariantList rowDensityChoices READ rowDensityChoices CONSTANT)
    Q_PROPERTY(QVariantList motionIntensityChoices READ motionIntensityChoices CONSTANT)

    // Recherche
    Q_PROPERTY(QVariantList terminalChoices READ terminalChoices CONSTANT)
    Q_PROPERTY(QVariantList editorChoices READ editorChoices CONSTANT)
    Q_PROPERTY(QVariantList customCommandModeChoices READ customCommandModeChoices CONSTANT)
    Q_PROPERTY(QVariantList customCommands READ customCommands NOTIFY customCommandsChanged)
    Q_PROPERTY(QAbstractListModel* customCommandsModel READ customCommandsModel CONSTANT)

    // Presse-papiers
    Q_PROPERTY(int clipboardCount READ clipboardCount NOTIFY clipboardChanged)

    // IA
    Q_PROPERTY(QVariantList agentStrategyChoices READ agentStrategyChoices CONSTANT)
    Q_PROPERTY(QVariantList agentEngines READ agentEngines NOTIFY agentStateChanged)
    Q_PROPERTY(QVariantList agentLevels READ agentLevels NOTIFY agentLevelsChanged)
    Q_PROPERTY(int chatCount READ chatCount NOTIFY chatCountChanged)

public:
    Q_INVOKABLE void open(const QString& section = {});
    Q_INVOKABLE void close();
    Q_INVOKABLE QVariant value(const QString& key) const;
    Q_INVOKABLE void setValue(const QString& key, const QVariant& value);

    // Actions Général
    Q_INVOKABLE void configureHotkey();
    Q_INVOKABLE void setAutostartEnabled(bool enabled);
    Q_INVOKABLE void triggerUpdateAction();
    Q_INVOKABLE void openUpdateNotes();

    // Actions Apparence
    Q_INVOKABLE void resetAppearance();
    Q_INVOKABLE void previewLauncher();

    // Actions Recherche
    Q_INVOKABLE void resetUsage();
    Q_INVOKABLE void clearShellHistory();
    Q_INVOKABLE QString addCustomCommand();
    Q_INVOKABLE void updateCustomCommand(const QString& id, const QString& field, const QString& value);
    Q_INVOKABLE void removeCustomCommand(const QString& id);

    // Actions Presse-papiers
    Q_INVOKABLE void clearClipboard();

    // Actions IA
    Q_INVOKABLE void setAgentLevelEngine(int level, const QString& engine);
    Q_INVOKABLE void setAgentLevelModel(int level, const QString& encoded);
    Q_INVOKABLE void setAgentLevelReasoning(int level, const QString& reasoning);
    Q_INVOKABLE void recheckEngines();
    Q_INVOKABLE void installEngine(const QString& engine);
    Q_INVOKABLE void clearChats();

signals:
    void currentSectionChanged();
    void openChanged();
    void revisionChanged();
    void settingChanged(const QString& key);
    void hotkeyChanged();
    void autostartChanged();
    void updaterChanged();
    void diagnosticsChanged();
    void customCommandsChanged();
    void clipboardChanged();
    void agentStateChanged();
    void agentLevelsChanged();
    void chatCountChanged();

public:
    explicit SettingsHost(SettingsDeps deps, QObject* parent = nullptr);
    ~SettingsHost() override;

    QString currentSection() const { return m_currentSection; }
    void setCurrentSection(const QString& section);
    QString currentSectionTitle() const;
    QVariantList sections() const;
    bool isOpen() const;
    int revision() const { return m_revision; }
    QQuickWindow* window() const { return m_window; }
    // Détruit la fenêtre tout de suite, sans signal : appelé à aboutToQuit, tant que le moteur QML vit.
    void releaseWindow();

    QString successTint() const;
    QString warningTint() const;
    QString destructiveTint() const;

    QVariantList hotkeyChoices() const;
    bool hotkeyActive() const;
    QString hotkeyStatusDetail() const;
    bool autostartEnabled() const;
    QString version() const;
    QString repo() const;
    QString updateStatusText() const;
    QString updateButtonLabel() const;
    bool updateBusy() const;
    bool updateHasPending() const;
    QVariantList diagnostics() const;

    QVariantList panelSizeChoices() const;
    QVariantList panelPositionChoices() const;
    QVariantList rowDensityChoices() const;
    QVariantList motionIntensityChoices() const;

    QVariantList terminalChoices() const;
    QVariantList editorChoices() const;
    QVariantList customCommandModeChoices() const;
    QVariantList customCommands() const;
    QAbstractListModel* customCommandsModel() const;

    int clipboardCount() const;

    QVariantList agentStrategyChoices() const;
    QVariantList agentEngines() const;
    QVariantList agentLevels() const;
    int chatCount() const;

private:
    class CustomCommandsModel;

    QQuickWindow* ensureWindow();
    void onSettingChanged(const QString& key);

    SettingsDeps m_deps;
    QPointer<QQuickWindow> m_window;
    CustomCommandsModel* m_customModel = nullptr;
    QString m_currentSection = QStringLiteral("general");
    int m_revision = 0;
};

} // namespace hello
