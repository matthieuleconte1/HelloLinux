#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include <memory>

class QMenu;
class QSystemTrayIcon;

namespace hello {

class Autostart;
class Hotkey;
class Registries;
class WindowController;

// Icône de la zone de notification (hello/tray.py) via QSystemTrayIcon (StatusNotifierItem sous Plasma,
// GNOME avec l'extension AppIndicator). Clic : ouvre ou ferme le panneau. Clic droit : le menu, reconstruit à
// chaque ouverture.
class Tray : public QObject {
    Q_OBJECT

public:
    Tray(WindowController& window, Hotkey& hotkey, Autostart& autostart, Registries& registries,
         std::function<void()> quit, QObject* parent = nullptr);
    ~Tray() override;

    void start();
    void stop();
    // Raccourci changé : nouvelle bulle.
    void refresh();

private:
    void rebuild();
    void runCommand(const QString& id);

    WindowController& m_window;
    Hotkey& m_hotkey;
    Autostart& m_autostart;
    Registries& m_registries;
    std::function<void()> m_quit;
    std::unique_ptr<QMenu> m_menu;
    std::unique_ptr<QSystemTrayIcon> m_icon;
};

} // namespace hello
