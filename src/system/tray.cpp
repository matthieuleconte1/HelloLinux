#include "system/tray.hpp"

#include <QIcon>
#include <QMenu>
#include <QSystemTrayIcon>
#include <algorithm>

#include "core/registries.hpp"
#include "system/autostart.hpp"
#include "system/hotkey.hpp"
#include "system/window_controller.hpp"

namespace hello {

namespace {

const QString FALLBACK_ICON = QStringLiteral(":/data/icons/hello-apps-symbolic.svg");

QIcon themed(const char* name) {
    return QIcon::fromTheme(QString::fromLatin1(name));
}

} // namespace

Tray::Tray(WindowController& window, Hotkey& hotkey, Autostart& autostart, Registries& registries,
           std::function<void()> quit, QObject* parent)
    : QObject(parent), m_window(window), m_hotkey(hotkey), m_autostart(autostart), m_registries(registries),
      m_quit(std::move(quit)) {}

Tray::~Tray() = default;

void Tray::start() {
    if (m_icon) return;
    m_menu = std::make_unique<QMenu>();
    connect(m_menu.get(), &QMenu::aboutToShow, this, &Tray::rebuild);
    m_icon =
        std::make_unique<QSystemTrayIcon>(QIcon::fromTheme(QStringLiteral(APP_ID), QIcon(FALLBACK_ICON)));
    m_icon->setContextMenu(m_menu.get());
    connect(m_icon.get(), &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::MiddleClick)
                    m_window.toggle();
            });
    rebuild();
    refresh();
    m_icon->show();
}

void Tray::stop() {
    m_icon.reset();
    m_menu.reset();
}

void Tray::refresh() {
    if (m_icon) m_icon->setToolTip(QStringLiteral("Raccourci : %1").arg(m_hotkey.description()));
}

void Tray::runCommand(const QString& id) {
    const auto& commands = m_registries.commands();
    const auto it = std::ranges::find_if(commands, [&id](const Command& c) { return c.id == id; });
    if (it != commands.end() && it->action) it->action();
}

// Menu de tray.py ; une entrée dont le mode ou la commande n'existe pas (lot pas encore livré) est omise.
void Tray::rebuild() {
    m_menu->clear();
    m_menu->addAction(QIcon::fromTheme(QStringLiteral(APP_ID)), QStringLiteral("Ouvrir Hello"), this,
                      [this] { m_window.show(); });
    if (!m_hotkey.active()) {
        QAction* warning = m_menu->addAction(QStringLiteral("⚠ Raccourci : %1").arg(m_hotkey.description()));
        warning->setEnabled(false);
    }
    m_menu->addSeparator();
    const auto addMode = [this](const char* icon, const QString& title, const QString& mode) {
        if (m_registries.mode(mode))
            m_menu->addAction(themed(icon), title, this, [this, mode] { m_window.show(mode); });
    };
    const auto addCommand = [this](const char* icon, const QString& title, const QString& id) {
        const auto& commands = m_registries.commands();
        if (std::ranges::any_of(commands, [&id](const Command& c) { return c.id == id; }))
            m_menu->addAction(themed(icon), title, this, [this, id] { runCommand(id); });
    };
    addMode("face-smile-symbolic", QStringLiteral("Emoji & Symboles"), QStringLiteral("emoji"));
    addMode("edit-paste-symbolic", QStringLiteral("Presse-papiers"), QStringLiteral("clipboard"));
    addCommand("color-select-symbolic", QStringLiteral("Pipette de couleur"), QStringLiteral("cmd.pick"));
    m_menu->addSeparator();
    addMode("power-profile-performance-symbolic", QStringLiteral("Statistiques d'utilisation"),
            QStringLiteral("stats"));
    addCommand("preferences-system-symbolic", QStringLiteral("Réglages…"), QStringLiteral("cmd.settings"));
    QAction* login = m_menu->addAction(QStringLiteral("Lancer à l'ouverture de session"), this,
                                       [this] { m_autostart.toggle(); });
    login->setCheckable(true);
    login->setChecked(m_autostart.enabled());
    m_menu->addAction(themed("application-exit-symbolic"), QStringLiteral("Quitter Hello"), this,
                      [this] { m_quit(); });
}

} // namespace hello
