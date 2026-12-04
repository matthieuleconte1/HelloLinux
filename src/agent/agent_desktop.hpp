#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <vector>

#include "agent/agent_mode.hpp"
#include "agent/agent_run.hpp"

namespace hello {
class DesktopActions;
class LauncherModel;
class Notifications;
} // namespace hello

namespace hello::agent {

// Relie l'agent au service de bureau unique (`DesktopActions`) et au presse-papiers du lanceur.
class CoreDesktop : public AgentDesktop {
public:
    CoreDesktop(DesktopActions& desktop, LauncherModel& launcher);

    void runInTerminal(const QString& command, const QString& directory) override;
    QString terminalName() const override;
    void openPath(const QString& path) override;
    void copy(const QString& text) override;

private:
    DesktopActions& m_desktop;
    LauncherModel& m_launcher;
};

// Relie l'agent au service de notifications système (`hello::Notifications`).
class SystemNotifier : public Notifier {
public:
    explicit SystemNotifier(Notifications& notifications);

    void notify(const QString& title, const QString& body, std::function<void()> activated) override;

private:
    Notifications& m_notifications;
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
