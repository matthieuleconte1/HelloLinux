#include "style/style_service.hpp"

#include <QColor>
#include <QFontDatabase>
#include <QPainterPath>
#include <QQuickWindow>
#include <QRegion>
#include <QtQml>
#include <array>
#include <memory>

#include "core/application_context.hpp"
#include "core/settings.hpp"

#ifdef HELLO_HAVE_KWINDOWSYSTEM
#include <KWindowEffects>
#endif

namespace hello {

namespace {

struct Density {
    const char* key;
    int rowHeight;
    int iconSize;
};

struct PanelSize {
    const char* key;
    int width;
    int height;
};

// Valeurs de settings.py (ROW_DENSITY, PANEL_SIZES) ; la deuxième entrée est la valeur par défaut.
constexpr auto DENSITIES = std::to_array<Density>({
    {"compact", 36, 22},
    {"standard", 44, 26},
    {"comfortable", 52, 30},
});

constexpr auto PANEL_SIZES = std::to_array<PanelSize>({
    {"compact", 680, 420},
    {"standard", 760, 480},
    {"large", 880, 560},
});

constexpr auto WATCHED_KEYS =
    std::to_array<const char*>({"rowDensity", "panelSize", "textScale", "animations"});

template <class T, std::size_t N> T pick(const std::array<T, N>& table, const QString& key) {
    for (const T& entry : table)
        if (key == QLatin1String(entry.key)) return entry;
    return table[1];
}

QString loadFont(const QString& resource, const QString& fallback) {
    const int id = QFontDatabase::addApplicationFont(resource);
    const QStringList families = QFontDatabase::applicationFontFamilies(id);
    return families.isEmpty() ? fallback : families.first();
}

QColor white(float alpha) {
    return QColor::fromRgbF(1, 1, 1, alpha);
}

} // namespace

StyleService::StyleService(Settings& settings, QObject* parent)
    : QObject(parent), m_settings(settings),
      m_serifFamily(loadFont(QStringLiteral(":/data/fonts/Newsreader.ttf"), QStringLiteral("serif"))),
      m_fontFamily(loadFont(QStringLiteral(":/data/fonts/Onest.ttf"), QStringLiteral("sans-serif"))) {
    rebuild();
    connect(&m_settings, &Settings::changed, this, [this](const QString& key) {
        for (const char* watched : WATCHED_KEYS)
            if (key == QLatin1String(watched)) {
                rebuild();
                emit tokensChanged();
                return;
            }
    });
}

void StyleService::rebuild() {
    const Density density = pick(DENSITIES, m_settings.value(QStringLiteral("rowDensity")).toString());
    const PanelSize panel = pick(PANEL_SIZES, m_settings.value(QStringLiteral("panelSize")).toString());
    const double textScale = m_settings.value(QStringLiteral("textScale")).toDouble();

    m_tokens = {
        // Couleurs (thème « Default » de Pond).
        {QStringLiteral("background"), QColor(0x18, 0x18, 0x18)},
        {QStringLiteral("surface"), QColor(0x26, 0x26, 0x26)},
        {QStringLiteral("separator"), QColor(0x30, 0x30, 0x30)},
        {QStringLiteral("text"), QColor(0xFF, 0xFF, 0xFF)},
        {QStringLiteral("textDim"), white(0.6f)},
        {QStringLiteral("placeholder"), white(0.2f)},
        {QStringLiteral("accent"), QColor(0xCB, 0xA6, 0xF7)},
        {QStringLiteral("hover"), white(0.05f)},
        {QStringLiteral("selection"), white(0.08f)},
        {QStringLiteral("tileBackground"), white(0.06f)},
        {QStringLiteral("tileSelection"), white(0.13f)},
        {QStringLiteral("badgeBorder"), white(0.35f)},
        {QStringLiteral("badgeBackground"), white(0.08f)},
        {QStringLiteral("cardBorder"), white(0.08f)},
        {QStringLiteral("gradientTop"), QColor(0x1C, 0x1B, 0x19, 0xF2)},
        {QStringLiteral("gradientBottom"), QColor(0x2A, 0x25, 0x1E, 0xF2)},
        {QStringLiteral("shadow"), QColor::fromRgbF(0, 0, 0, 0.55f)},
        // Polices embarquées.
        {QStringLiteral("serifFamily"), m_serifFamily},
        {QStringLiteral("fontFamily"), m_fontFamily},
        {QStringLiteral("monoFamily"), QStringLiteral("monospace")},
        {QStringLiteral("textScale"), textScale > 0 ? textScale : 1.0},
        {QStringLiteral("fieldFontSize"), 26},
        {QStringLiteral("tileFontSize"), 18},
        {QStringLiteral("rowFontSize"), 14},
        {QStringLiteral("smallFontSize"), 12},
        {QStringLiteral("footerFontSize"), 13},
        // Rayons et mesures.
        {QStringLiteral("radius"), 20},
        {QStringLiteral("rowRadius"), 10},
        {QStringLiteral("tileRadius"), 12},
        {QStringLiteral("iconRadius"), 6},
        {QStringLiteral("padding"), 20},
        {QStringLiteral("spacing"), 10},
        {QStringLiteral("fieldHeight"), 68},
        {QStringLiteral("footerHeight"), 44},
        {QStringLiteral("sectionHeight"), 30},
        {QStringLiteral("tileHeight"), 100},
        {QStringLiteral("glyphSize"), 18},
        {QStringLiteral("badgeSize"), 22},
        {QStringLiteral("strokeWidth"), 1},
        {QStringLiteral("shadowMargin"), 28},
        {QStringLiteral("rowHeight"), density.rowHeight},
        {QStringLiteral("iconSize"), density.iconSize},
        {QStringLiteral("panelWidth"), panel.width},
        {QStringLiteral("panelHeight"), panel.height},
        // Mouvement.
        {QStringLiteral("animations"), m_settings.value(QStringLiteral("animations")).toBool()},
        {QStringLiteral("animationMs"), 150},
        {QStringLiteral("slide"), 8},
    };
}

void StyleService::blurBehind(QQuickWindow* window) {
#ifdef HELLO_HAVE_KWINDOWSYSTEM
    const auto update = [this, window] {
        const qreal margin = m_tokens.value(QStringLiteral("shadowMargin")).toReal();
        const qreal radius = m_tokens.value(QStringLiteral("radius")).toReal();
        QPainterPath card;
        card.addRoundedRect(QRectF(QPointF(0, 0), window->size()).adjusted(margin, margin, -margin, -margin),
                            radius, radius);
        KWindowEffects::enableBlurBehind(window, true, QRegion(card.toFillPolygon().toPolygon()));
    };
    connect(window, &QWindow::widthChanged, this, update);
    connect(window, &QWindow::heightChanged, this, update);
    connect(this, &StyleService::tokensChanged, window, update);
    update();
#else
    Q_UNUSED(window);
#endif
}

void registerStyle(ApplicationContext& ctx) {
    auto& style = ctx.addService(std::make_unique<StyleService>(ctx.settings()));
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "HelloStyle", &style);
    QObject::connect(&ctx.engine(), &QQmlApplicationEngine::objectCreated, &style,
                     [&style](QObject* object, const QUrl&) {
                         if (auto* window = qobject_cast<QQuickWindow*>(object)) style.blurBehind(window);
                     });
}

} // namespace hello
