#include <QColor>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

#include "core/settings.hpp"
#include "style/style_service.hpp"

using namespace hello;

class StyleServiceTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;

    QString path() const { return m_dir->filePath("settings.json"); }

    static QColor color(const QVariantMap& tokens, const char* key) {
        return tokens.value(key).value<QColor>();
    }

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

    void unrelatedSettingDoesNotNotify() {
        Settings settings(path());
        StyleService style(settings);
        QSignalSpy spy(&style, &StyleService::tokensChanged);
        settings.setValue("hotkey", "META+space");
        QCOMPARE(spy.count(), 0);
    }
};

QTEST_MAIN(StyleServiceTest)
#include "StyleServiceTest.moc"
