#pragma once

#include <QObject>
#include <QString>
#include <array>
#include <functional>
#include <optional>
#include <vector>

#include "core/registries.hpp"

namespace hello {

class LauncherModel;

struct PlasmaPanelModeSpec {
    const char* value;
    const char* title;
    const char* detail;
    const char* icon;
};

// Table PANEL_MODES de hello/colors.py, à l'identique.
constexpr auto PLASMA_PANEL_MODES = std::to_array<PlasmaPanelModeSpec>({
    {"none", "Toujours visible", "Le panneau reste affiché, les fenêtres s'arrêtent à son bord",
     "hello-panel-symbolic"},
    {"autohide", "Masquage automatique", "Masqué, il apparaît quand la souris touche le bord de l'écran",
     "hello-panel-autohide-symbolic"},
    {"dodgewindows", "Esquiver les fenêtres", "Masqué seulement quand une fenêtre le recouvre",
     "hello-panel-dodge-symbolic"},
    {"windowsgobelow", "Fenêtres par-dessus", "Toujours visible, les fenêtres peuvent passer dessous",
     "hello-panel-below-symbolic"},
});

// Contrôle la visibilité du panneau Plasma via D-Bus org.kde.PlasmaShell.evaluateScript.
class PlasmaPanelService : public QObject {
    Q_OBJECT

signals:
    void modeChanged();

public:
    explicit PlasmaPanelService(LauncherModel& launcher, QObject* parent = nullptr);

    bool available() const;
    std::optional<QString> cachedMode() const { return m_cachedMode; }
    std::optional<QString> cachedTitle() const;
    // « Visibilité : <mode> », ou un libellé neutre tant que le mode est inconnu.
    QString commandSubtitle() const;
    std::optional<QString> queryMode();
    // Lecture au démarrage, sans bloquer ; n'écrase pas un mode connu entre-temps.
    void queryModeAsync();
    bool applyMode(const QString& value, const QString& title);
    void setScriptRunner(std::function<std::optional<QString>(const QString&)> runner);

private:
    std::optional<QString> evaluateScript(const QString& script) const;
    std::optional<QString> storeReply(const std::optional<QString>& reply);
    void setCachedMode(const QString& value);

    LauncherModel& m_launcher;
    std::optional<QString> m_cachedMode;
    std::function<std::optional<QString>(const QString&)> m_scriptRunner;
};

class PanelMode : public Mode {
    Q_OBJECT

public:
    explicit PanelMode(PlasmaPanelService& service, QObject* parent = nullptr);

    QString id() const override { return QStringLiteral("panel"); }
    QString title() const override { return QStringLiteral("Panneau"); }
    QString icon() const override { return QStringLiteral("hello-panel-symbolic"); }
    QString placeholder() const override { return QStringLiteral("Visibilité du panneau Plasma…"); }
    std::vector<Item> items(const QString& query) override;

private:
    PlasmaPanelService& m_service;
};

// Commandes « Panneau Plasma » et « Panneau : … » de la recherche racine.
void registerPlasmaPanelCommands(Registries& registries, LauncherModel& launcher,
                                 PlasmaPanelService& service);

} // namespace hello
