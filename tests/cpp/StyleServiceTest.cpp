#include <QColor>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <array>
#include <cmath>
#include <memory>

#include "core/settings.hpp"
#include "style/desktop_motion.hpp"
#include "style/motion.hpp"
#include "style/style_service.hpp"

using namespace hello;

class StyleServiceTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;

    QString path() const { return m_dir->filePath("settings.json"); }

    static QColor color(const QVariantMap& tokens, const char* key) {
        return tokens.value(key).value<QColor>();
    }

    static int ms(const QVariantMap& tokens, const char* key) { return tokens.value(key).toInt(); }

private slots:
    void init() {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        qputenv("XDG_CONFIG_HOME", m_dir->filePath("config").toUtf8());
        qputenv("XDG_DATA_HOME", m_dir->filePath("data").toUtf8());
    }

    void defaultStyle() {
        Settings settings(path());
        StyleService style(settings);
        QCOMPARE(style.style(), QStringLiteral("default"));
    }

    void defaultColors() {
        Settings settings(path());
        StyleService style(settings);
        const QVariantMap t = style.tokens();
        QCOMPARE(color(t, "background"), QColor("#181818"));
        QCOMPARE(color(t, "surface"), QColor("#262626"));
        QCOMPARE(color(t, "separator"), QColor("#303030"));
        QCOMPARE(color(t, "text"), QColor("#FFFFFF"));
        QCOMPARE(color(t, "textDim"), QColor::fromRgbF(1, 1, 1, 0.6f));
        QCOMPARE(color(t, "placeholder"), QColor::fromRgbF(1, 1, 1, 0.2f));
        QCOMPARE(color(t, "accent"), QColor("#CBA6F7"));
        QCOMPARE(t.value("radius").toReal(), 20.0);
        for (const char* key : {"tileBackground", "gradientTop", "gradientBottom", "hover", "shadow"})
            QVERIFY2(color(t, key).isValid(), key);
    }

    void embeddedFonts() {
        Settings settings(path());
        StyleService style(settings);
        const QVariantMap t = style.tokens();
        QCOMPARE(t.value("serifFamily").toString(), QStringLiteral("Newsreader"));
        QCOMPARE(t.value("fontFamily").toString(), QStringLiteral("Onest"));
    }

    void densityAndPanelSizeFollowSettings() {
        Settings settings(path());
        StyleService style(settings);
        QCOMPARE(style.tokens().value("rowHeight").toInt(), 44);
        QCOMPARE(style.tokens().value("iconSize").toInt(), 26);
        QCOMPARE(style.tokens().value("panelWidth").toInt(), 760);
        QCOMPARE(style.tokens().value("panelHeight").toInt(), 480);

        QSignalSpy spy(&style, &StyleService::tokensChanged);
        settings.setValue("rowDensity", "compact");
        settings.setValue("panelSize", "large");
        QVERIFY(spy.count() >= 2);
        QCOMPARE(style.tokens().value("rowHeight").toInt(), 36);
        QCOMPARE(style.tokens().value("iconSize").toInt(), 22);
        QCOMPARE(style.tokens().value("panelWidth").toInt(), 880);
        QCOMPARE(style.tokens().value("panelHeight").toInt(), 560);
    }

    void unknownValuesFallBackToStandard() {
        Settings settings(path());
        settings.setValue("rowDensity", "énorme");
        settings.setValue("panelSize", "géant");
        StyleService style(settings);
        QCOMPARE(style.tokens().value("rowHeight").toInt(), 44);
        QCOMPARE(style.tokens().value("panelWidth").toInt(), 760);
    }

    void textScaleAndAnimations() {
        Settings settings(path());
        StyleService style(settings);
        QCOMPARE(style.tokens().value("textScale").toReal(), 1.0);
        QCOMPARE(style.tokens().value("animations").toBool(), true);
        settings.setValue("textScale", 1.2);
        settings.setValue("animations", false);
        QCOMPARE(style.tokens().value("textScale").toReal(), 1.2);
        QCOMPARE(style.tokens().value("animations").toBool(), false);
    }

    void typeScaleTokens() {
        Settings settings(path());
        StyleService style(settings);
        const QVariantMap t = style.tokens();
        const std::array<std::pair<const char*, double>, 11> sizes{{
            {"microFontSize", 9.5},
            {"captionFontSize", 11},
            {"smallFontSize", 12},
            {"tableFontSize", 12.5},
            {"bodyFontSize", 13},
            {"proseFontSize", 13.5},
            {"rowFontSize", 14},
            {"subtitleFontSize", 15},
            {"headingFontSize", 16},
            {"titleFontSize", 17},
            {"displayFontSize", 22},
        }};
        for (const auto& [key, size] : sizes)
            QCOMPARE(t.value(key).toReal(), size);
        QCOMPARE(t.value("quoteBarRadius").toReal(), 1.0);
        QCOMPARE(t.value("codeRadius").toReal(), 8.0);
    }

    // Ressorts et cascade du style « kde » de la 2.1 (styles.py:reveal_css, SELECTION_SPRINGS, ARRIVALS).
    void motionTokensFollowThePythonDefaults() {
        Settings settings(path());
        StyleService style(settings);
        const QVariantMap t = style.tokens();
        QCOMPARE(t.value("animations").toBool(), true);
        QCOMPARE(ms(t, "animationMs"), 150);
        QCOMPARE(ms(t, "openMs"), qRound(motion::settling({0.38, 0.86}) * 1000));
        QCOMPARE(t.value("openDistance").toReal(), -10.0);
        QCOMPARE(ms(t, "arriveMs"), qRound(motion::settling({0.3, 0.88}) * 1000));
        QCOMPARE(t.value("arriveDistance").toReal(), -4.0);
        QCOMPARE(ms(t, "arriveFirstMs"), 40);
        QCOMPARE(ms(t, "arriveStepMs"), 18);
        QCOMPARE(t.value("arriveRows").toInt(), 14);
        QCOMPARE(t.value("footerArriveOrder").toInt(), 6);
        QCOMPARE(ms(t, "enterMs"), qRound(motion::settling({0.3, 0.9}) * 1000));
        QCOMPARE(t.value("enterDistance").toReal(), 24.0);
        QCOMPARE(ms(t, "launchMs"), 220);
        QCOMPARE(ms(t, "closeMs"), 150);
        QCOMPARE(ms(t, "hoverMs"), qRound(motion::settling({0.16, 0.85}) * 600));
        QVERIFY(ms(t, "menuMs") > 0);
        QVERIFY(t.value("menuDistance").toReal() > 0);
        for (const char* key : {"openCurve", "arriveCurve", "enterCurve", "menuCurve"}) {
            const QVariantList curve = t.value(key).toList();
            QVERIFY2(!curve.isEmpty() && curve.size() % 6 == 0, key);
            QCOMPARE(curve.last().toReal(), 1.0);
        }
        const motion::QtSpring fit = motion::toQt({0.3, 0.88});
        QVERIFY(std::abs(t.value("fitSpring").toReal() - fit.spring) < 1e-9);
        QVERIFY(std::abs(t.value("fitDamping").toReal() - fit.damping) < 1e-9);
        for (const char* key : {"glideSpring", "glideDamping", "morphSpring", "morphDamping", "scrollSpring",
                                "scrollDamping", "pageSpring", "pageDamping", "springEpsilon"})
            QVERIFY2(t.value(key).toReal() > 0, key);
    }

    void speedDividesDurations() {
        Settings settings(path());
        StyleService style(settings);
        QSignalSpy spy(&style, &StyleService::tokensChanged);
        settings.setValue("animationSpeed", 2.0);
        QCOMPARE(spy.count(), 1);
        QVariantMap t = style.tokens();
        QCOMPARE(ms(t, "animationMs"), 75);
        QCOMPARE(ms(t, "arriveStepMs"), 9);
        QCOMPARE(ms(t, "launchMs"), 110);
        QCOMPARE(ms(t, "openMs"), qRound(motion::settling({0.19, 0.86}) * 1000));
        QVERIFY(t.value("glideSpring").toReal() > motion::toQt({0.16, 0.85}).spring);
        // Bornée à 0,5–2 comme settings.py:motion_speed.
        settings.setValue("animationSpeed", 10.0);
        QCOMPARE(ms(style.tokens(), "animationMs"), 75);
        settings.setValue("animationSpeed", 0.1);
        QCOMPARE(ms(style.tokens(), "animationMs"), 300);
        settings.setValue("animationSpeed", "vite");
        QCOMPARE(ms(style.tokens(), "animationMs"), 150);
    }

    void intensitySetsAmplitude() {
        Settings settings(path());
        StyleService style(settings);
        settings.setValue("motionIntensity", "subtle");
        QVariantMap t = style.tokens();
        QVERIFY(std::abs(t.value("openDistance").toReal() + 4.5) < 1e-9);
        QVERIFY(std::abs(t.value("enterDistance").toReal() - 24 * 0.45) < 1e-9);
        const double subtleDamping = t.value("fitDamping").toReal();
        settings.setValue("motionIntensity", "expressive");
        t = style.tokens();
        QVERIFY(std::abs(t.value("arriveDistance").toReal() + 4 * 1.6) < 1e-9);
        QVERIFY(t.value("fitDamping").toReal() < subtleDamping);
        settings.setValue("motionIntensity", "énorme");
        QCOMPARE(style.tokens().value("enterDistance").toReal(), 24.0);
    }

    void animationsOffMeansImmediate() {
        Settings settings(path());
        settings.setValue("animations", false);
        StyleService style(settings);
        const QVariantMap t = style.tokens();
        QCOMPARE(t.value("animations").toBool(), false);
        for (const char* key : {"animationMs", "openMs", "closeMs", "launchMs", "arriveMs", "arriveFirstMs",
                                "arriveStepMs", "enterMs", "menuMs", "hoverMs"})
            QVERIFY2(ms(t, key) == 0, key);
    }

    void desktopFactorScalesAndCanDisable() {
        QTemporaryDir dir;
        const QString kdeglobals = dir.filePath("kdeglobals");
        auto write = [&](const QByteArray& value) {
            QFile file(kdeglobals);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write("[KDE]\nAnimationDurationFactor=" + value + "\n");
        };
        write("0.5");
        DesktopMotion desktop(kdeglobals);
        Settings settings(path());
        StyleService style(settings, &desktop);
        QCOMPARE(ms(style.tokens(), "animationMs"), 75);
        QCOMPARE(style.tokens().value("animations").toBool(), true);

        QSignalSpy spy(&style, &StyleService::tokensChanged);
        write("0");
        desktop.reload();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(style.tokens().value("animations").toBool(), false);
        QCOMPARE(ms(style.tokens(), "openMs"), 0);
    }

    void unrelatedSettingDoesNotNotify() {
        Settings settings(path());
        StyleService style(settings);
        QSignalSpy spy(&style, &StyleService::tokensChanged);
        settings.setValue("hotkey", "META+space");
        QCOMPARE(spy.count(), 0);
    }

    // Avec le flou de KWin, la carte laisse voir le bureau (2.1 : surface à 80 %) ; sans lui, presque opaque.
    void blurBehindMakesCardTranslucent() {
        Settings settings(path());
        StyleService style(settings);
        QCOMPARE(style.tokens().value("blurBehind").toBool(), false);
        QVERIFY(color(style.tokens(), "gradientTop").alphaF() >= 0.94);
        QVERIFY(color(style.tokens(), "gradientBottom").alphaF() >= 0.94);
        QSignalSpy spy(&style, &StyleService::tokensChanged);

        style.setBlurBehind(true);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(style.tokens().value("blurBehind").toBool(), true);
        QVERIFY(std::abs(color(style.tokens(), "gradientTop").alphaF() - 0.80) < 0.01);
        QVERIFY(std::abs(color(style.tokens(), "gradientBottom").alphaF() - 0.80) < 0.01);

        style.setBlurBehind(true);
        QCOMPARE(spy.count(), 1);
        style.setBlurBehind(false);
        QCOMPARE(spy.count(), 2);
        QVERIFY(color(style.tokens(), "gradientTop").alphaF() >= 0.94);
    }

    void motionDisabledForcesImmediateWithoutChangingSettings() {
        Settings settings(path());
        StyleService style(settings);
        QCOMPARE(style.tokens().value("animations").toBool(), true);
        QSignalSpy spy(&style, &StyleService::tokensChanged);

        style.setMotionDisabled(true);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(style.tokens().value("animations").toBool(), false);
        QCOMPARE(ms(style.tokens(), "openMs"), 0);
        QCOMPARE(ms(style.tokens(), "hoverMs"), 0);
        QCOMPARE(settings.value("animations").toBool(), true);

        style.setMotionDisabled(false);
        QCOMPARE(spy.count(), 2);
        QCOMPARE(style.tokens().value("animations").toBool(), true);
        QVERIFY(ms(style.tokens(), "openMs") > 0);
    }
};

QTEST_MAIN(StyleServiceTest)
#include "StyleServiceTest.moc"
