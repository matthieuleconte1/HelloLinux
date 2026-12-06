#include "system/window_controller.hpp"

#include <QCursor>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QQuickWindow>
#include <QRegion>
#include <QScreen>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <memory>
#include <ranges>
#include <string>
#include <vector>

#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "core/settings.hpp"

#ifdef HELLO_HAVE_LAYER_SHELL
#include <LayerShellQt/Window>
#include <wayland-client.h>
#endif

#ifdef HELLO_HAVE_KWINDOWSYSTEM
#include <KWaylandExtras>
#include <KWindowEffects>
#endif

Q_LOGGING_CATEGORY(lcWindow, "hello.window", QtInfoMsg)

namespace hello {

namespace {

const QString ROOT = QStringLiteral("root");
const QString CENTER = QStringLiteral("center");
constexpr double UPPER_FRACTION = 0.18;
constexpr int MIN_TOP = 24;

bool isWayland() {
    return QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
}

#ifdef HELLO_HAVE_LAYER_SHELL
// Le compositeur annonce-t-il zwlr_layer_shell_v1 ? (GNOME non : on garde alors une fenêtre normale.)
// Interrogé sur une file d'événements à part pour ne pas déranger celle de Qt.
bool compositorHasLayerShell() {
    auto* wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    wl_display* display = wayland ? wayland->display() : nullptr;
    if (!display) return false;

    struct Found {
        bool layerShell = false;
    } found;
    static const wl_registry_listener LISTENER{
        .global =
            [](void* data, wl_registry*, uint32_t, const char* interface, uint32_t) {
                if (std::string_view(interface) == "zwlr_layer_shell_v1")
                    static_cast<Found*>(data)->layerShell = true;
            },
        .global_remove = [](void*, wl_registry*, uint32_t) {},
    };
    wl_event_queue* queue = wl_display_create_queue(display);
    auto* wrapper = static_cast<wl_display*>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper), queue);
    wl_registry* registry = wl_display_get_registry(wrapper);
    wl_registry_add_listener(registry, &LISTENER, &found);
    wl_display_roundtrip_queue(display, queue);
    wl_registry_destroy(registry);
    wl_proxy_wrapper_destroy(wrapper);
    wl_event_queue_destroy(queue);
    return found.layerShell;
}
#endif

// Zone floutée : la carte, coins arrondis compris (bandes d'un pixel dans les coins).
[[maybe_unused]] QRegion roundedRegion(const QRect& rect, int radius) {
    radius = std::min({radius, rect.width() / 2, rect.height() / 2});
    if (radius <= 0) return QRegion(rect);
    QRegion region(rect.adjusted(0, radius, 0, -radius));
    for (int i = 0; i < radius; ++i) {
        const double dy = radius - i - 0.5;
        const int inset = radius - static_cast<int>(std::lround(std::sqrt(radius * radius - dy * dy)));
        region += QRect(rect.left() + inset, rect.top() + i, rect.width() - 2 * inset, 1);
        region += QRect(rect.left() + inset, rect.bottom() - i, rect.width() - 2 * inset, 1);
    }
    return region;
}

} // namespace

WindowController::WindowController(LauncherModel& launcher, Registries& registries, Settings& settings,
                                   QObject* parent)
    : QObject(parent), m_launcher(launcher), m_registries(registries), m_settings(settings) {
#ifdef HELLO_HAVE_LAYER_SHELL
    m_layerShell = isWayland() && compositorHasLayerShell();
#endif
    connect(&m_settings, &Settings::changed, this, [this](const QString& key) {
        if (key == QLatin1String("panelPosition")) emit positionChanged();
    });
    connect(&m_launcher, &LauncherModel::requestHide, this, [this](bool tint) { hide(tint); });
    connect(&m_launcher, &LauncherModel::requestShow, this, [this] { show(); });
    m_hideTimer.setSingleShot(true);
    connect(&m_hideTimer, &QTimer::timeout, this, [this] {
        if (m_window && !m_visible) m_window->hide();
    });
}

WindowController::~WindowController() = default;

QString WindowController::position() const {
    return m_settings.value(QStringLiteral("panelPosition")).toString();
}

void WindowController::attach(QQuickWindow* window) {
    m_window = window;
    if (!m_window) return;
    // Fenêtre masquée ou fermée par le QML lui-même (window.close()) : on suit, Hello reste en arrière-plan.
    connect(m_window, &QWindow::visibleChanged, this, [this](bool shown) {
        if (shown || !m_visible) return;
        m_visible = false;
        emit visibleChanged();
    });
    refreshBlurAvailable();
    if (m_layerShell) {
        configureLayerShell();
    } else {
        m_window->setFlags(Qt::Tool | Qt::FramelessWindowHint);
        // Hors layer-shell, rien n'intercepte le clic à côté : la perte du focus referme.
        connect(m_window, &QWindow::activeChanged, this, [this] {
            if (m_window && !m_window->isActive() && m_visible) hide(false, true);
        });
    }
}

void WindowController::configureLayerShell() {
#ifdef HELLO_HAVE_LAYER_SHELL
    auto* layer = LayerShellQt::Window::get(m_window);
    layer->setScope(QStringLiteral("hello"));
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
    // Plein écran sur l'écran actif : la carte est placée dedans par le QML, un clic à côté referme.
    layer->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
                      LayerShellQt::Window::AnchorBottom | LayerShellQt::Window::AnchorLeft |
                      LayerShellQt::Window::AnchorRight);
    layer->setExclusiveZone(-1);
    layer->setWantsToBeOnActiveScreen(true);
#endif
}

void WindowController::resetTo(const QString& mode) {
    while (m_launcher.back()) {}
    if (!mode.isEmpty() && mode != ROOT && m_registries.mode(mode)) m_launcher.enter(mode);
}

void WindowController::addResumeCheck(std::function<bool()> check) {
    if (check) m_resumeChecks.emplace_back(std::move(check));
}

void WindowController::show(const QString& mode) {
    if (!m_window) return;
    m_hideTimer.stop();
    const auto now = std::chrono::steady_clock::now();
    const bool shouldResume =
        (m_resumeUntil && now < *m_resumeUntil) ||
        std::ranges::any_of(m_resumeChecks, [](const auto& check) { return check && check(); });
    const bool resume = (mode.isEmpty() || mode == ROOT) && shouldResume;
    if (!resume) resetTo(mode);
    m_resumeUntil.reset();

    if (!m_layerShell && !m_window->isVisible()) {
        // Hors Wayland, le placement est permis : écran du pointeur, tiers supérieur ou centre.
        QScreen* screen = QGuiApplication::screenAt(QCursor::pos());
        if (!screen) screen = QGuiApplication::primaryScreen();
        if (screen) {
            const QRect area = screen->availableGeometry();
            const int top = position() == CENTER ? (area.height() - m_window->height()) / 2
                                                 : static_cast<int>(area.height() * UPPER_FRACTION);
            m_window->setPosition(area.x() + (area.width() - m_window->width()) / 2,
                                  area.y() + std::max(MIN_TOP, top));
        }
    }

    if (!m_visible) {
        m_visible = true;
        emit visibleChanged();
    }
    qCDebug(lcWindow, "show %s (layer-shell %d)", qPrintable(mode), m_layerShell);
    m_window->show();
    m_window->raise();
    m_window->requestActivate();
    updateBlur();
    emit shown();
}

void WindowController::hide(bool tint, bool away) {
    if (!m_visible) return;
    qCDebug(lcWindow, "hide (tint %d, away %d)", tint, away);
    m_visible = false;
    m_resumeUntil.reset();
    if (away) m_resumeUntil = std::chrono::steady_clock::now() + RESUME_FOR;
    emit visibleChanged();
    // Le flou part tout de suite : sinon il reste seul à l'écran pendant que la carte s'efface (hideDelay).
    clearBlur();
    emit hiding(tint);
    if (!m_window) return;
    if (m_hideDelay > 0)
        m_hideTimer.start(m_hideDelay);
    else
        m_window->hide();
}

void WindowController::toggle() {
    if (m_visible)
        hide();
    else
        show();
}

void WindowController::setPanelRect(const QRectF& rect) {
    if (rect == m_panelRect) return;
    m_panelRect = rect;
    emit panelRectChanged();
    updateBlur();
}

void WindowController::setHideDelay(int ms) {
    if (ms == m_hideDelay) return;
    m_hideDelay = ms;
    emit hideDelayChanged();
}

void WindowController::setPanelRadius(qreal radius) {
    if (qFuzzyCompare(radius, m_panelRadius)) return;
    m_panelRadius = radius;
    emit panelRectChanged();
    updateBlur();
}

void WindowController::clearBlur() {
#ifdef HELLO_HAVE_KWINDOWSYSTEM
    if (m_window && m_blurAvailable) KWindowEffects::enableBlurBehind(m_window, false);
#endif
}

void WindowController::refreshBlurAvailable() {
    bool available = false;
#ifdef HELLO_HAVE_KWINDOWSYSTEM
    available = m_window && KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind);
#endif
    if (available == m_blurAvailable) return;
    m_blurAvailable = available;
    emit blurAvailableChanged();
}

void WindowController::updateBlur() {
#ifdef HELLO_HAVE_KWINDOWSYSTEM
    if (!m_window || !m_visible || m_panelRect.isEmpty()) return;
    refreshBlurAvailable();
    if (!m_blurAvailable) return;
    KWindowEffects::enableBlurBehind(
        m_window, true, roundedRegion(m_panelRect.toAlignedRect(), static_cast<int>(m_panelRadius)));
#endif
}

void WindowController::requestActivationToken(const QString& appId,
                                              std::function<void(const QString&)> done) {
    // Un seul appel de `done`, que le jeton arrive ou non à temps.
    auto once = std::make_shared<std::function<void(const QString&)>>(std::move(done));
    const auto finish = [once](const QString& token) {
        if (!*once) return;
        auto callback = std::move(*once);
        *once = nullptr;
        callback(token);
    };
#ifdef HELLO_HAVE_KWINDOWSYSTEM
    if (m_window && m_window->isVisible() && isWayland()) {
        const quint32 serial = KWaylandExtras::lastInputSerial(m_window);
        KWaylandExtras::xdgActivationToken(m_window, serial, appId).then(this, finish);
        QTimer::singleShot(TOKEN_TIMEOUT, this, [finish] { finish(QString()); });
        return;
    }
#else
    Q_UNUSED(appId)
#endif
    finish(QString());
}

} // namespace hello
