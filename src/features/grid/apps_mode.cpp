#include "features/grid/apps_mode.hpp"

#include <QVariantMap>
#include <QtQml>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "core/application_context.hpp"
#include "core/desktop_actions.hpp"
#include "core/item_model.hpp"
#include "core/kind_icons.hpp"
#include "core/launcher_model.hpp"
#include "core/settings.hpp"
#include "search/app_index.hpp"
#include "search/apps_source.hpp"
#include "search/fuzzy.hpp"
#include "search/usage.hpp"

namespace hello {

namespace {

struct PanelSpec {
    const char* key;
    int width;
    int height;
    int gridColumns;
};

// Table PANEL_SIZES de hello/settings.py (2.1.4) ; l'entrée d'indice 1 est la valeur par défaut.
constexpr auto PANEL_SPECS = std::to_array<PanelSpec>({
    {"compact", 680, 420, 10},
    {"standard", 760, 480, 11},
    {"large", 880, 560, 13},
});

// Constantes de hello/ui.py (target_size et _app_grid).
constexpr double APPS_WIDTH_FRACTION = 0.72;
constexpr double APPS_HEIGHT_FRACTION = 0.78;
constexpr int APPS_MAX_WIDTH = 1180;
constexpr int APPS_MAX_HEIGHT = 800;
constexpr int GRID_HORIZONTAL_MARGIN = 36;
constexpr int GRID_CELL_WIDTH = 128;
constexpr int GRID_MIN_COLUMNS = 5;
constexpr int GRID_MAX_COLUMNS = 9;
constexpr int GRID_VERTICAL_CHROME = 60 + 40 + 2 + 28 + 12;
constexpr int GRID_CELL_HEIGHT = 134;
constexpr int GRID_MIN_ROWS = 3;
constexpr int GRID_MAX_ROWS = 5;

constexpr double WHEEL_PIXEL_THRESHOLD = 48.0;
constexpr double WHEEL_ANGLE_THRESHOLD = 120.0;
constexpr qint64 WHEEL_COOLDOWN_MS = 240;
constexpr qint64 WHEEL_RESET_MS = 180;

const PanelSpec& findPanelSpec(const QString& panelSize) {
    for (const PanelSpec& spec : PANEL_SPECS)
        if (panelSize == QLatin1String(spec.key)) return spec;
    return PANEL_SPECS[1];
}

} // namespace

AppsMode::AppsMode(AppIndex& apps, Usage& usage, Settings& settings, LauncherModel& launcher,
                   DesktopActions& desktop, QObject* parent)
    : Mode(parent), m_apps(apps), m_usage(usage), m_settings(settings), m_launcher(launcher),
      m_desktop(desktop) {
    m_wheelClock.start();
    updateLayoutFromSettings();

    connect(&m_apps, &AppIndex::appsChanged, this, &Mode::itemsChanged);
    connect(&m_settings, &Settings::changed, this, [this](const QString& key) {
        if (key == QLatin1String("panelSize")) updateLayoutFromSettings();
    });
    connect(m_launcher.items(), &QAbstractItemModel::modelReset, this, &AppsMode::rebuildPages);
    connect(&m_launcher, &LauncherModel::modeChanged, this, [this] {
        if (!isActive()) rebuildPages();
    });
    connect(&m_launcher, &LauncherModel::selectedChanged, this, [this] {
        if (isActive()) emit stateChanged();
    });
}

QSize AppsMode::panelDimensions(const QString& panelSize) {
    const PanelSpec& spec = findPanelSpec(panelSize);
    return {spec.width, spec.height};
}

QSize AppsMode::expandedPanelSize(const QSize& base, const QSize& screenSize) {
    if (!screenSize.isValid() || screenSize.width() <= 0 || screenSize.height() <= 0) return base;
    const int width = std::min(
        std::max(static_cast<int>(screenSize.width() * APPS_WIDTH_FRACTION), base.width()), APPS_MAX_WIDTH);
    const int height =
        std::min(std::max(static_cast<int>(screenSize.height() * APPS_HEIGHT_FRACTION), base.height()),
                 APPS_MAX_HEIGHT);
    return {width, height};
}

int AppsMode::gridColumns(const QString& panelSize) {
    return findPanelSpec(panelSize).gridColumns;
}

QSize AppsMode::gridDimensions(int width, int height) {
    const int cols =
        std::clamp((width - GRID_HORIZONTAL_MARGIN) / GRID_CELL_WIDTH, GRID_MIN_COLUMNS, GRID_MAX_COLUMNS);
    const int rows =
        std::clamp((height - GRID_VERTICAL_CHROME) / GRID_CELL_HEIGHT, GRID_MIN_ROWS, GRID_MAX_ROWS);
    return {cols, rows};
}

void AppsMode::setViewportSize(int width, int height) {
    const QSize dims = gridDimensions(width, height);
    applyGridDimensions(dims.width(), dims.height());
}

void AppsMode::setScreenSize(int width, int height) {
    const QSize next = (width > 0 && height > 0) ? QSize(width, height) : QSize();
    if (next == m_screenSize) return;
    m_screenSize = next;
    updateLayoutFromSettings();
}

QUrl AppsMode::view() const {
    return QUrl(QStringLiteral("qrc:/qt/qml/Hello/features/AppGrid.qml"));
}

std::vector<Item> AppsMode::items(const QString& query) {
    const QString q = fuzzy::fold(query.trimmed());
    const QHash<QString, QList<int>> running = m_apps.running();
    const std::vector<App>& all = m_apps.apps();

    std::vector<const App*> found;
    found.reserve(all.size());
    if (q.isEmpty()) {
        for (const App& app : all)
            found.emplace_back(&app);
    } else {
        std::vector<std::pair<int, const App*>> scored;
        scored.reserve(all.size());
        for (const App& app : all) {
            if (const std::optional<int> s = app.score(q)) scored.emplace_back(*s, &app);
        }
        std::ranges::stable_sort(scored, std::greater{}, &std::pair<int, const App*>::first);
        for (const auto& [score, app] : scored)
            found.emplace_back(app);
    }

    std::vector<Item> out;
    out.reserve(found.size());
    for (const App* app : found) {
        out.emplace_back(makeAppItem(*app, running.value(app->desktopId), query, m_apps, m_usage, m_settings,
                                     m_launcher, m_desktop));
    }
    return out;
}

bool AppsMode::isActive() const {
    return m_launcher.mode() == QLatin1String("apps");
}

int AppsMode::itemCount() const {
    return isActive() ? m_launcher.items()->rowCount() : 0;
}

int AppsMode::pageCount() const {
    const int count = itemCount();
    const int per = appsPerPage();
    return std::max(1, (count + per - 1) / per);
}

int AppsMode::currentPage() const {
    if (itemCount() == 0) return 0;
    return m_launcher.selected() / appsPerPage();
}

bool AppsMode::turnPage(int delta) {
    const int count = itemCount();
    const int per = appsPerPage();
    const int page = currentPage() + delta;
    if (count > 0 && page >= 0 && page * per < count) {
        m_launcher.select(page * per);
        return true;
    }
    return false;
}

void AppsMode::goToPage(int page) {
    const int count = itemCount();
    if (count <= 0) return;
    const int target = std::clamp(page, 0, pageCount() - 1);
    if (target == currentPage()) return;
    m_launcher.select(std::min(target * appsPerPage(), count - 1));
}

void AppsMode::moveHorizontal(int delta) {
    if (isActive()) m_launcher.move(delta);
}

void AppsMode::moveVertical(int delta) {
    if (isActive()) m_launcher.move(delta * m_columns);
}

void AppsMode::activateAt(int index) {
    if (!isActive()) return;
    m_launcher.select(index);
    m_launcher.activate(QStringLiteral("primary"));
}

bool AppsMode::handleWheel(double dx, double dy, bool isPixel) {
    return handleWheelAt(dx, dy, isPixel, m_wheelClock.elapsed());
}

bool AppsMode::handleWheelAt(double dx, double dy, bool isPixel, qint64 nowMs) {
    if (!isActive() || pageCount() <= 1) return false;

    const double raw = std::abs(dx) >= std::abs(dy) ? dx : dy;
    if (raw == 0.0) return false;
    if (!isPixel && m_wheelCooldownUntilMs >= 0 && nowMs < m_wheelCooldownUntilMs) return false;

    if (m_lastWheelMs >= 0 && nowMs - m_lastWheelMs > WHEEL_RESET_MS) {
        m_wheelAccum = 0.0;
        m_spentGesture.reset();
    }
    m_lastWheelMs = nowMs;

    // Pavé tactile : le geste qui a déjà tourné une page est ignoré jusqu'à un silence ou une inversion.
    const int direction = raw < 0.0 ? 1 : -1;
    if (isPixel && m_spentGesture == direction) {
        m_wheelAccum = 0.0;
        return false;
    }
    if ((m_wheelAccum > 0.0 && raw < 0.0) || (m_wheelAccum < 0.0 && raw > 0.0)) m_wheelAccum = 0.0;
    m_wheelAccum += raw;

    const double threshold = isPixel ? WHEEL_PIXEL_THRESHOLD : WHEEL_ANGLE_THRESHOLD;
    if (std::abs(m_wheelAccum) < threshold) return false;

    m_wheelAccum = 0.0;
    if (isPixel)
        m_spentGesture = direction;
    else
        m_wheelCooldownUntilMs = nowMs + WHEEL_COOLDOWN_MS;
    return turnPage(direction);
}

void AppsMode::resetWheelState() {
    m_wheelAccum = 0.0;
    m_lastWheelMs = -1;
    m_wheelCooldownUntilMs = -1;
    m_spentGesture.reset();
}

void AppsMode::updateLayoutFromSettings() {
    const QSize base = panelDimensions(m_settings.value(QStringLiteral("panelSize")).toString());
    const QSize target = m_screenSize.isValid() ? expandedPanelSize(base, m_screenSize) : base;
    const bool sizeChanged = target.width() != m_targetWidth || target.height() != m_targetHeight;
    m_targetWidth = target.width();
    m_targetHeight = target.height();

    const QSize dims = gridDimensions(target.width(), target.height());
    const bool gridChanged = dims.width() != m_columns || dims.height() != m_rows;
    m_columns = dims.width();
    m_rows = dims.height();
    if (sizeChanged || gridChanged) {
        emit layoutChanged();
        if (gridChanged) rebuildPages();
    }
}

void AppsMode::applyGridDimensions(int columns, int rows) {
    if (columns == m_columns && rows == m_rows) return;
    m_columns = columns;
    m_rows = rows;
    emit layoutChanged();
    rebuildPages();
}

void AppsMode::rebuildPages() {
    resetWheelState();
    if (!isActive()) {
        if (!m_pages.isEmpty()) {
            m_pages.clear();
            emit pagesChanged();
        }
        emit stateChanged();
        return;
    }

    const ItemModel& model = *m_launcher.items();
    const int count = model.rowCount();
    const int per = appsPerPage();
    QVariantList pages;
    if (count > 0) {
        pages.reserve((count + per - 1) / per);
        for (int start = 0; start < count; start += per) {
            const int end = std::min(start + per, count);
            QVariantList page;
            page.reserve(end - start);
            for (int i = start; i < end; ++i) {
                const Item* item = model.at(i);
                if (!item) continue;
                page.append(QVariantMap{
                    {QStringLiteral("index"), i},
                    {QStringLiteral("itemId"), item->id},
                    {QStringLiteral("title"), item->title},
                    {QStringLiteral("iconKind"), Icon::kindName(item->icon.kind)},
                    {QStringLiteral("iconName"), item->icon.name},
                    {QStringLiteral("glyph"), rowGlyph(*item)},
                    {QStringLiteral("running"), item->accessory.has_value() && !item->accessory->isEmpty()},
                });
            }
            pages.append(QVariant(page));
        }
    }
    m_pages = std::move(pages);
    emit pagesChanged();
    emit stateChanged();
}

void registerAppsGrid(ApplicationContext& ctx) {
    auto& apps = ctx.service<AppIndex>();
    auto& usage = ctx.service<Usage>();
    auto& desktop = ctx.service<DesktopActions>();
    auto& launcher = ctx.launcher();
    auto& registries = ctx.registries();

    auto* mode = new AppsMode(apps, usage, ctx.settings(), launcher, desktop);
    registries.addMode(mode);
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "AppsGrid", mode);

    registries.addCommand(Command{
        .id = QStringLiteral("cmd.apps"),
        .title = QStringLiteral("Toutes les applications"),
        .subtitle = QStringLiteral("Grille de grandes icônes, page par page"),
        .keywords = QStringLiteral("applications apps launchpad grille toutes icones"),
        .icon = Icon::symbol(QStringLiteral("hello-apps-symbolic"), QStringLiteral("#9141AC")),
        .action = [&launcher] { launcher.enter(QStringLiteral("apps")); },
        .suggested = true,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });
}

} // namespace hello
