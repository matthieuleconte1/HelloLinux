#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <functional>
#include <map>

#include "agent/agent_mode.hpp"
#include "agent/agent_run.hpp"

namespace hello {
class LauncherModel;
class Settings;
} // namespace hello

namespace hello::agent {

// Bureau par défaut, en attendant le service du bureau de la tâche 2 : terminal choisi dans les réglages (ou
// le premier installé), xdg-open, presse-papiers par LauncherModel::copyRequested.
class DefaultDesktop : public AgentDesktop {
public:
    DefaultDesktop(Settings& settings, LauncherModel& launcher);

    void runInTerminal(const QString& command, const QString& directory) override;
    QString terminalName() const override;
    void openPath(const QString& path) override;
    void copy(const QString& text) override;

private:
    Settings& m_settings;
    LauncherModel& m_launcher;
};

// org.freedesktop.Notifications ; un clic sur la notification appelle `activated`.
class DBusNotifier : public QObject, public Notifier {
    Q_OBJECT

public:
    explicit DBusNotifier(QObject* parent = nullptr);

    void notify(const QString& title, const QString& body, std::function<void()> activated) override;

private slots:
    void actionInvoked(uint id, const QString& key);
    void closed(uint id, uint reason);

private:
    std::map<uint, std::function<void()>> m_pending;
};

// Portails XDG (Screenshot, FileChooser) : une requête, puis le signal Response de son objet Request.
class PortalRequest : public QObject {
    Q_OBJECT

public:
    using Done = std::function<void(uint code, const QVariantMap& results)>;

    // `arguments` : ceux de la méthode avant le dictionnaire d'options (le jeton y est ajouté).
    static void call(const QString& interface, const QString& method, const QVariantList& arguments,
                     QVariantMap options, Done done);

private slots:
    void response(uint code, const QVariantMap& results);

private:
    explicit PortalRequest(Done done);

    Done m_done;
};

// Capture interactive du bureau ; `done` reçoit la pièce jointe, ou rien si l'utilisateur a annulé.
void captureScreen(std::function<void(std::vector<Attachment>)> done);
// Sélecteur de fichiers du bureau.
void pickFiles(const QString& title, std::function<void(std::vector<Attachment>)> done);

} // namespace hello::agent
