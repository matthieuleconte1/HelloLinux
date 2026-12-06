#include "style/style_service.hpp"

#include <QColor>
#include <QFontDatabase>
#include <QStandardPaths>
#include <QtQml>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

#include "core/application_context.hpp"
#include "core/settings.hpp"
#include "style/desktop_motion.hpp"
#include "style/motion.hpp"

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

constexpr auto WATCHED_KEYS = std::to_array<const char*>(
    {"rowDensity", "panelSize", "textScale", "animations", "animationSpeed", "motionIntensity"});

struct Intensity {
    const char* key;
    double amplitude;
};

// styles.py:_amplitude ; la deuxième entrée est la valeur par défaut.
constexpr auto INTENSITIES = std::to_array<Intensity>({
    {"subtle", 0.45},
    {"normal", 1.0},
    {"expressive", 1.6},
});

// Mouvement du style « kde » de la 2.1 (styles.py:reveal_css, SELECTION_SPRINGS, FIT/MORPH/SCROLL_SPRING).
// Opacité de la carte : presque opaque sans flou (lisible sur tout fond), 80 % avec le flou de KWin (2.1).
constexpr double CARD_ALPHA = 0.95;
constexpr double CARD_ALPHA_BLUR = 0.80;

// Curseur du champ : trait de 2 px qui clignote toutes les 530 ms (rythme de macOS), même sans animations.
constexpr double CARET_WIDTH = 2.0;
constexpr int CARET_BLINK_MS = 530;

constexpr motion::Spring OPEN_SPRING{0.38, 0.86};
constexpr motion::Spring ARRIVE_SPRING{0.3, 0.88};
constexpr motion::Spring ENTER_SPRING{0.3, 0.9};
constexpr motion::Spring GLIDE_SPRING{0.16, 0.85}; // snappy(0.16)
constexpr motion::Spring FIT_SPRING{0.3, 0.88};
constexpr motion::Spring MORPH_SPRING{0.44, 0.84};
constexpr motion::Spring SCROLL_SPRING{0.3, 1.0}; // smooth(0.3)
// Pages de la grille : ressort par défaut d'AdwCarousel (raideur 500, masse 0,5, amortissement 1).
constexpr motion::Spring PAGE_SPRING{0.2, 1.0};
// Menu d'actions : un popover GTK en 2.1 ; ressort vif, à peine rebondi, comme snappy(0.2).
constexpr motion::Spring MENU_SPRING{0.2, 0.85};

constexpr double OPEN_DISTANCE = -10; // descend en se posant
constexpr double ARRIVE_DISTANCE = -4;
constexpr double ENTER_DISTANCE = 24; // depuis la droite en avançant, la gauche en revenant
constexpr double MENU_DISTANCE = 6;   // monte depuis le pied de page
constexpr int ARRIVE_FIRST_MS = 40;   // ARRIVALS["kde"]
constexpr int ARRIVE_STEP_MS = 18;
constexpr int ARRIVE_ROWS = 14; // ARRIVAL_ROWS
constexpr int FOOTER_ARRIVE_ORDER = 6;
constexpr int FADE_MS = 150;            // ouverture/fermeture d'avant, interrupteurs, points de page
constexpr int LAUNCH_MS = 220;          // close_duration
constexpr double HOVER_SHARE = 0.6;     // select_transition : 0,6 × le temps de pose du ressort
constexpr double SPRING_EPSILON = 0.25; // px : arrêt d'un SpringAnimation
constexpr double MIN_SPEED = 0.5;
constexpr double MAX_SPEED = 2.0;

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

// settings.py:motion_speed : bornée à 0,5–2, 1 si illisible.
double speed(const QVariant& raw) {
    bool ok = false;
    const double value = raw.toDouble(&ok);
    if (!ok || std::isnan(value)) return 1.0;
    return std::clamp(value, MIN_SPEED, MAX_SPEED);
}

QVariantList toList(const std::vector<double>& values) {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(values.size()));
    for (const double value : values)
        list.append(value);
    return list;
}

QColor withAlpha(QColor color, double alpha) {
    color.setAlphaF(static_cast<float>(alpha));
    return color;
}

QColor white(float alpha) {
    return QColor::fromRgbF(1, 1, 1, alpha);
}

} // namespace

StyleService::StyleService(Settings& settings, DesktopMotion* desktop, QObject* parent)
    : QObject(parent), m_settings(settings), m_desktop(desktop),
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
    if (m_desktop)
        connect(m_desktop, &DesktopMotion::changed, this, [this] {
            rebuild();
            emit tokensChanged();
        });
}

void StyleService::setBlurBehind(bool blur) {
    if (m_blurBehind == blur) return;
    m_blurBehind = blur;
    rebuild();
    emit tokensChanged();
}

void StyleService::setMotionDisabled(bool disabled) {
    if (m_motionDisabled == disabled) return;
    m_motionDisabled = disabled;
    rebuild();
    emit tokensChanged();
}

void StyleService::rebuild() {
    const Density density = pick(DENSITIES, m_settings.value(QStringLiteral("rowDensity")).toString());
    const PanelSize panel = pick(PANEL_SIZES, m_settings.value(QStringLiteral("panelSize")).toString());
    const double textScale = m_settings.value(QStringLiteral("textScale")).toDouble();
    const double cardAlpha = m_blurBehind ? CARD_ALPHA_BLUR : CARD_ALPHA;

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
        {QStringLiteral("gradientTop"), withAlpha(QColor(0x1C, 0x1B, 0x19), cardAlpha)},
        {QStringLiteral("gradientBottom"), withAlpha(QColor(0x2A, 0x25, 0x1E), cardAlpha)},
        {QStringLiteral("blurBehind"), m_blurBehind},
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
        {QStringLiteral("caretWidth"), CARET_WIDTH},
        {QStringLiteral("caretBlinkMs"), CARET_BLINK_MS},
        {QStringLiteral("shadowMargin"), 28},
        {QStringLiteral("rowHeight"), density.rowHeight},
        {QStringLiteral("iconSize"), density.iconSize},
        {QStringLiteral("panelWidth"), panel.width},
        {QStringLiteral("panelHeight"), panel.height},
        // Place de la carte dans l'écran (layer-shell) : tiers supérieur, jamais collée au bord.
        {QStringLiteral("panelMinTop"), 24},
        {QStringLiteral("panelUpperFraction"), 0.18},
        // Décalage de l'ombre sous la carte.
        {QStringLiteral("slide"), 8},
        // Échelle typographique (px avant textScale) des vues des modes.
        {QStringLiteral("microFontSize"), 9.5},
        {QStringLiteral("captionFontSize"), 11},
        {QStringLiteral("tableFontSize"), 12.5},
        {QStringLiteral("bodyFontSize"), 13},
        {QStringLiteral("proseFontSize"), 13.5},
        {QStringLiteral("subtitleFontSize"), 15},
        {QStringLiteral("headingFontSize"), 16},
        {QStringLiteral("titleFontSize"), 17},
        {QStringLiteral("displayFontSize"), 22},
        {QStringLiteral("quoteBarRadius"), 1},
        {QStringLiteral("codeRadius"), 8},
    };
    insertMotion();
}

// Durées (ms, 0 si coupées), courbes de ressort pour les animateurs, ressorts de SpringAnimation et
// amplitudes : tout ce qui bouge passe par ici.
void StyleService::insertMotion() {
    const double desktop = m_desktop ? m_desktop->factor() : 1.0;
    const bool enabled =
        !m_motionDisabled && m_settings.value(QStringLiteral("animations")).toBool() && desktop > 0;
    // Multiplicateur des durées : vitesse réglée et facteur du bureau.
    const double scale = enabled ? desktop / speed(m_settings.value(QStringLiteral("animationSpeed"))) : 0.0;
    const double amplitude =
        pick(INTENSITIES, m_settings.value(QStringLiteral("motionIntensity")).toString()).amplitude;

    auto ms = [scale](double base) { return static_cast<int>(std::lround(base * scale)); };
    auto spring = [amplitude](motion::Spring base) { return motion::withIntensity(base, amplitude); };
    auto settle = [&](motion::Spring base) { return ms(motion::settling(spring(base)) * 1000); };
    auto insertCurve = [&](const char* name, motion::Spring base) {
        m_tokens.insert(QLatin1String(name) + QLatin1String("Ms"), settle(base));
        m_tokens.insert(QLatin1String(name) + QLatin1String("Curve"),
                        toList(motion::bezierCurve(spring(base))));
    };
    auto insertSpring = [&](const char* name, motion::Spring base) {
        // Ressort au repos si les animations sont coupées : les Behavior sont alors désactivés.
        const motion::QtSpring qt = motion::toQt(motion::scaled(spring(base), enabled ? scale : 1.0));
        m_tokens.insert(QLatin1String(name) + QLatin1String("Spring"), qt.spring);
        m_tokens.insert(QLatin1String(name) + QLatin1String("Damping"), qt.damping);
    };

    m_tokens.insert(QStringLiteral("animations"), enabled);
    m_tokens.insert(QStringLiteral("motionScale"), scale);
    m_tokens.insert(QStringLiteral("amplitude"), amplitude);
    m_tokens.insert(QStringLiteral("animationMs"), ms(FADE_MS));
    m_tokens.insert(QStringLiteral("closeMs"), ms(FADE_MS));
    m_tokens.insert(QStringLiteral("launchMs"), ms(LAUNCH_MS));
    m_tokens.insert(QStringLiteral("hoverMs"),
                    ms(motion::settling(spring(GLIDE_SPRING)) * 1000 * HOVER_SHARE));
    insertCurve("open", OPEN_SPRING);
    insertCurve("arrive", ARRIVE_SPRING);
    insertCurve("enter", ENTER_SPRING);
    insertCurve("menu", MENU_SPRING);
    m_tokens.insert(QStringLiteral("openDistance"), OPEN_DISTANCE * amplitude);
    m_tokens.insert(QStringLiteral("arriveDistance"), ARRIVE_DISTANCE * amplitude);
    m_tokens.insert(QStringLiteral("enterDistance"), ENTER_DISTANCE * amplitude);
    m_tokens.insert(QStringLiteral("menuDistance"), MENU_DISTANCE * amplitude);
    m_tokens.insert(QStringLiteral("arriveFirstMs"), ms(ARRIVE_FIRST_MS));
    m_tokens.insert(QStringLiteral("arriveStepMs"), ms(ARRIVE_STEP_MS));
    m_tokens.insert(QStringLiteral("arriveRows"), ARRIVE_ROWS);
    m_tokens.insert(QStringLiteral("footerArriveOrder"), FOOTER_ARRIVE_ORDER);
    insertSpring("glide", GLIDE_SPRING);
    insertSpring("fit", FIT_SPRING);
    insertSpring("morph", MORPH_SPRING);
    insertSpring("scroll", SCROLL_SPRING);
    insertSpring("page", PAGE_SPRING);
    m_tokens.insert(QStringLiteral("springEpsilon"), SPRING_EPSILON);
}

void registerStyle(ApplicationContext& ctx) {
    const QString kdeglobals = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
                               QStringLiteral("/kdeglobals");
    auto& desktop = ctx.addService(std::make_unique<DesktopMotion>(kdeglobals));
    desktop.watchPortal();
    auto& style = ctx.addService(std::make_unique<StyleService>(ctx.settings(), &desktop));
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "HelloStyle", &style);
}

} // namespace hello
