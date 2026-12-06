#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QRectF>
#include <QString>
#include <QTimer>
#include <chrono>
#include <functional>
#include <optional>
#include <vector>

namespace hello {

class LauncherModel;
class Registries;
class Settings;

// Ouverture et fermeture du panneau (app.py:show/hide). Sous Wayland avec layer-shell : surface plein écran
// en couche overlay, clavier exclusif, la carte placée dedans (tiers supérieur ou centre) ; un clic à côté
// referme. Sinon : fenêtre Qt::Tool sans bordure à la taille de la carte, refermée quand elle perd le focus.
// Flou KWin derrière la carte quand il est disponible.
class WindowController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool layerShell READ layerShell CONSTANT)
    Q_PROPERTY(bool visible READ visible NOTIFY visibleChanged)
    Q_PROPERTY(QString position READ position NOTIFY positionChanged)
    Q_PROPERTY(QRectF panelRect READ panelRect WRITE setPanelRect NOTIFY panelRectChanged)
    Q_PROPERTY(qreal panelRadius READ panelRadius WRITE setPanelRadius NOTIFY panelRectChanged)
    // Durée de l'animation de fermeture du QML : la fenêtre n'est retirée qu'après.
    Q_PROPERTY(int hideDelay READ hideDelay WRITE setHideDelay NOTIFY hideDelayChanged)
    // Le compositeur floute derrière la carte (effet « blur » de KWin chargé).
    Q_PROPERTY(bool blurAvailable READ blurAvailable NOTIFY blurAvailableChanged)

public:
    // Fermé « à côté » (clic hors du panneau, perte du focus) : rouvert dans les 90 s, il reprend où il en
    // était.
    static constexpr std::chrono::seconds RESUME_FOR{90};
    static constexpr std::chrono::milliseconds TOKEN_TIMEOUT{400};

    WindowController(LauncherModel& launcher, Registries& registries, Settings& settings,
                     QObject* parent = nullptr);
    ~WindowController() override;

    Q_INVOKABLE void show(const QString& mode = {});
    Q_INVOKABLE void hide(bool tint = false, bool away = false);
    Q_INVOKABLE void toggle();

    // La fenêtre du panneau, créée par le QML (Main.qml) ; à appeler avant de l'afficher.
    void attach(QQuickWindow* window);
    QQuickWindow* window() const { return m_window; }

    // Jeton xdg-activation-v1 pour l'app lancée (vide si indisponible) ; `done` est toujours appelé, une
    // fois.
    void requestActivationToken(const QString& appId, std::function<void(const QString& token)> done);

    // Prédicat indiquant qu'un écran travaille ou attend en arrière-plan (ex. l'IA) : rouvrir Hello y
    // revient.
    void addResumeCheck(std::function<bool()> check);

    bool layerShell() const { return m_layerShell; }
    bool visible() const { return m_visible; }
    QString position() const;
    QRectF panelRect() const { return m_panelRect; }
    void setPanelRect(const QRectF& rect);
    qreal panelRadius() const { return m_panelRadius; }
    void setPanelRadius(qreal radius);
    int hideDelay() const { return m_hideDelay; }
    void setHideDelay(int ms);
    bool blurAvailable() const { return m_blurAvailable; }

signals:
    void visibleChanged();
    void positionChanged();
    void panelRectChanged();
    void hideDelayChanged();
    void blurAvailableChanged();
    // Le panneau se ferme : le QML joue son animation pendant `hideDelay` ms.
    void hiding(bool tint);
    // Le panneau vient de s'ouvrir (vérification des mises à jour…).
    void shown();

private:
    void configureLayerShell();
    void updateBlur();
    void refreshBlurAvailable();
    void clearBlur();
    void resetTo(const QString& mode);

    LauncherModel& m_launcher;
    Registries& m_registries;
    Settings& m_settings;
    QPointer<QQuickWindow> m_window;
    bool m_layerShell = false;
    bool m_visible = false;
    QRectF m_panelRect;
    qreal m_panelRadius = 0;
    int m_hideDelay = 0;
    bool m_blurAvailable = false;
    QTimer m_hideTimer;
    std::optional<std::chrono::steady_clock::time_point> m_resumeUntil;
    std::vector<std::function<bool()>> m_resumeChecks;
};

} // namespace hello
