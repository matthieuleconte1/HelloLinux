#include <QFile>
#include <QProcess>
#include <QQmlComponent>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QTest>
#include <array>
#include <cmath>
#include <memory>

#include "core/application_context.hpp"
#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "core/settings.hpp"
#include "features/clipboard/clipboard_mode.hpp"
#include "features/clipboard/clipboard_store.hpp"
#include "features/clipboard/data_control.hpp"
#include "features/colors/color_mode.hpp"
#include "features/colors/colors.hpp"
#include "register.hpp"
#include "style/style_service.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

using namespace hello;

namespace {

struct ColorSample {
    double r;
    double g;
    double b;
    const char* hex;
    const char* rgb;
    const char* hsl;
    const char* gdk;
    const char* qt;
    const char* tailwind;
};

constexpr auto TEN_SAMPLES = std::to_array<ColorSample>({
    {0.0, 0.0, 0.0, "#000000", "rgb(0, 0, 0)", "hsl(0, 0%, 0%)",
     "Gdk.RGBA(red=0.000, green=0.000, blue=0.000)", "QColor(0, 0, 0)", "[#000000]"},
    {1.0, 1.0, 1.0, "#FFFFFF", "rgb(255, 255, 255)", "hsl(0, 0%, 100%)",
     "Gdk.RGBA(red=1.000, green=1.000, blue=1.000)", "QColor(255, 255, 255)", "[#FFFFFF]"},
    {1.0, 0.0, 0.0, "#FF0000", "rgb(255, 0, 0)", "hsl(0, 100%, 50%)",
     "Gdk.RGBA(red=1.000, green=0.000, blue=0.000)", "QColor(255, 0, 0)", "[#FF0000]"},
    {0.0, 1.0, 0.0, "#00FF00", "rgb(0, 255, 0)", "hsl(120, 100%, 50%)",
     "Gdk.RGBA(red=0.000, green=1.000, blue=0.000)", "QColor(0, 255, 0)", "[#00FF00]"},
    {0.0, 0.0, 1.0, "#0000FF", "rgb(0, 0, 255)", "hsl(240, 100%, 50%)",
     "Gdk.RGBA(red=0.000, green=0.000, blue=1.000)", "QColor(0, 0, 255)", "[#0000FF]"},
    {1.0, 0.5, 0.0, "#FF8000", "rgb(255, 128, 0)", "hsl(30, 100%, 50%)",
     "Gdk.RGBA(red=1.000, green=0.500, blue=0.000)", "QColor(255, 128, 0)", "[#FF8000]"},
    {203.0 / 255.0, 166.0 / 255.0, 247.0 / 255.0, "#CBA6F7", "rgb(203, 166, 247)", "hsl(267, 84%, 81%)",
     "Gdk.RGBA(red=0.796, green=0.651, blue=0.969)", "QColor(203, 166, 247)", "[#CBA6F7]"},
    {0.5, 0.5, 0.5, "#808080", "rgb(128, 128, 128)", "hsl(0, 0%, 50%)",
     "Gdk.RGBA(red=0.500, green=0.500, blue=0.500)", "QColor(128, 128, 128)", "[#808080]"},
    {33.0 / 255.0, 144.0 / 255.0, 164.0 / 255.0, "#2190A4", "rgb(33, 144, 164)", "hsl(189, 66%, 39%)",
     "Gdk.RGBA(red=0.129, green=0.565, blue=0.643)", "QColor(33, 144, 164)", "[#2190A4]"},
    {224.0 / 255.0, 27.0 / 255.0, 122.0 / 255.0, "#E01B7A", "rgb(224, 27, 122)", "hsl(331, 78%, 49%)",
     "Gdk.RGBA(red=0.878, green=0.106, blue=0.478)", "QColor(224, 27, 122)", "[#E01B7A]"},
});

} // namespace

class ColorsTest : public QObject {
    Q_OBJECT

private slots:
    void tenValuesMatchPythonFormats() {
        for (const ColorSample& s : TEN_SAMPLES) {
            StoredColor c;
            c.r = s.r;
            c.g = s.g;
            c.b = s.b;
            QCOMPARE(c.hex(), QString::fromLatin1(s.hex));
            QCOMPARE(c.rgb(), QString::fromLatin1(s.rgb));
            QCOMPARE(c.hsl(), QString::fromLatin1(s.hsl));

            const auto fmts = c.formats();
            QCOMPARE(fmts.size(), std::size_t{6});
            QCOMPARE(fmts[0].name, QStringLiteral("HEX"));
            QCOMPARE(fmts[0].value, QString::fromLatin1(s.hex));
            QCOMPARE(fmts[1].name, QStringLiteral("RGB"));
            QCOMPARE(fmts[1].value, QString::fromLatin1(s.rgb));
            QCOMPARE(fmts[2].name, QStringLiteral("HSL"));
            QCOMPARE(fmts[2].value, QString::fromLatin1(s.hsl));
            QCOMPARE(fmts[3].name, QStringLiteral("GdkRGBA"));
            QCOMPARE(fmts[3].value, QString::fromLatin1(s.gdk));
            QCOMPARE(fmts[4].name, QStringLiteral("Qt"));
            QCOMPARE(fmts[4].value, QString::fromLatin1(s.qt));
            QCOMPARE(fmts[5].name, QStringLiteral("Tailwind"));
            QCOMPARE(fmts[5].value, QString::fromLatin1(s.tailwind));
        }
    }

    void roundTripHexRgbHsl() {
        for (const ColorSample& s : TEN_SAMPLES) {
            const auto fromHex = StoredColor::fromHex(QString::fromLatin1(s.hex));
            QVERIFY(fromHex.has_value());
            QCOMPARE(fromHex->hex(), QString::fromLatin1(s.hex));
            QCOMPARE(fromHex->rgb(), QString::fromLatin1(s.rgb));
            QCOMPARE(fromHex->hsl(), QString::fromLatin1(s.hsl));

            const auto fromRgb = StoredColor::parseRgb(QString::fromLatin1(s.rgb));
            QVERIFY(fromRgb.has_value());
            QCOMPARE(fromRgb->hex(), QString::fromLatin1(s.hex));

            const auto fromHsl = StoredColor::parseHsl(QString::fromLatin1(s.hsl));
            QVERIFY(fromHsl.has_value());
            // L'arrondi entier de H/S/L peut décaler chaque canal d'au plus 2/255.
            const auto origBytes = fromHex->bytes();
            const auto hslBytes = fromHsl->bytes();
            for (std::size_t i = 0; i < 3; ++i)
                QVERIFY(std::abs(origBytes[i] - hslBytes[i]) <= 3);
        }

        // Raccourci #RGB et entrées invalides (signe, préfixe 0x, caractères non-hex).
        const auto shortHex = StoredColor::fromHex(QStringLiteral("#f80"));
        QVERIFY(shortHex.has_value());
        QCOMPARE(shortHex->hex(), QStringLiteral("#FF8800"));
        QVERIFY(!StoredColor::parse(QStringLiteral("pas-une-couleur")).has_value());
        QVERIFY(!StoredColor::fromHex(QStringLiteral("+12345")).has_value());
        QVERIFY(!StoredColor::fromHex(QStringLiteral("-12345")).has_value());
        QVERIFY(!StoredColor::fromHex(QStringLiteral("0x1234")).has_value());
        QVERIFY(!StoredColor::fromHex(QStringLiteral("#+12")).has_value());
        QVERIFY(!StoredColor::fromHex(QStringLiteral("#12345G")).has_value());
    }

    void storeDeduplicatesCapsAndPersists() {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("colors.json"));
        double now = 1764000000.0;

        {
            ColorStore store(path, [&now] { return now; });
            const StoredColor first = store.add(1.0, 0.5, 0.0);
            QCOMPARE(first.hex(), QStringLiteral("#FF8000"));
            QCOMPARE(store.items().size(), std::size_t{1});

            // Ajout de 45 couleurs distinctes : plafonné à 40.
            for (int i = 0; i < 45; ++i) {
                now += 1.0;
                store.add(static_cast<double>(i) / 255.0, 0.2, 0.4);
            }
            QCOMPARE(store.items().size(), ColorStore::MAX_ITEMS);

            // Ré-ajout d'une couleur existante : dédoublonnée et remontée en tête.
            now += 1.0;
            const StoredColor dup = store.add(44.0 / 255.0, 0.2, 0.4);
            QCOMPARE(store.items().size(), ColorStore::MAX_ITEMS);
            QCOMPARE(store.items()[0].id, dup.id);
        }

        // Relisible par Python.
        QProcess py;
        py.start(QStringLiteral("python3"),
                 {QStringLiteral("-c"),
                  QStringLiteral("import json, sys; d = json.load(open(sys.argv[1], encoding='utf-8')); "
                                 "assert isinstance(d, list) and len(d) == 40; "
                                 "assert all({'id', 'r', 'g', 'b', 'date'} <= set(x) for x in d)"),
                  path});
        QVERIFY(py.waitForFinished(5000));
        QCOMPARE(py.exitCode(), 0);
    }

    void colorModeItemsAndLiveConversion() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        ClipboardStore clipStore(dir.filePath(QStringLiteral("clipboard.json")),
                                 dir.filePath(QStringLiteral("clipboard")), settings);
        DataControl dc(clipStore, settings);
        ColorStore colorStore(dir.filePath(QStringLiteral("colors.json")));
        ColorPicker picker;
        Registries registries;
        LauncherModel launcher(registries);
        auto* mode = new ColorMode(colorStore, picker, dc, launcher);
        registries.addMode(mode);

        colorStore.add(1.0, 0.5, 0.0);
        launcher.enter(QStringLiteral("colors"));
        QCOMPARE(launcher.placeholder(), QStringLiteral("Rechercher une couleur…"));
        QCOMPARE(launcher.items()->rowCount(), 2);
        QCOMPARE(launcher.items()->at(0)->id, QStringLiteral("pick"));
        QCOMPARE(launcher.items()->at(1)->kind, ItemKind::Color);
        QCOMPARE(launcher.items()->at(1)->title, QStringLiteral("#FF8000"));
        QVERIFY(!mode->hasSelectedColor());

        launcher.select(1);
        QVERIFY(mode->hasSelectedColor());
        QCOMPARE(mode->selectedHex(), QStringLiteral("#FF8000"));
        QCOMPARE(mode->selectedFormats().size(), 6);

        // Saisie directe d'un code couleur non encore enregistré : conversion immédiate.
        launcher.setQuery(QStringLiteral("#CBA6F7"));
        QCOMPARE(launcher.items()->rowCount(), 2);
        QCOMPARE(launcher.items()->at(1)->id, QStringLiteral("parsed"));
        QCOMPARE(launcher.items()->at(1)->kind, ItemKind::Color);
        launcher.select(1);
        QCOMPARE(mode->selectedHex(), QStringLiteral("#CBA6F7"));
    }

    void corruptColorsFileNotOverwrittenAndUnknownKeysPreserved() {
        QTemporaryDir dir;
        const QString corruptPath = dir.filePath(QStringLiteral("corrupt.json"));
        {
            QFile f(corruptPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("[invalide");
        }
        {
            ColorStore store(corruptPath);
            QVERIFY(store.items().empty());
        }
        {
            QFile f(corruptPath);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), QByteArray("[invalide"));
        }

        // Clés inconnues préservées lors d'une réécriture.
        const QString extraPath = dir.filePath(QStringLiteral("extra.json"));
        {
            QFile f(extraPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(R"([{"id":"c1","r":1.0,"g":0.0,"b":0.0,"date":1.0,"note":"garder"}])");
        }
        {
            ColorStore store(extraPath);
            QCOMPARE(store.items().size(), std::size_t{1});
            store.add(0.0, 1.0, 0.0);
        }
        {
            ColorStore reloaded(extraPath);
            QCOMPARE(reloaded.items().size(), std::size_t{2});
            QCOMPARE(reloaded.items()[1].extra.value(QStringLiteral("note")).toString(),
                     QStringLiteral("garder"));
        }
    }

    void colorViewQmlLoadsWithoutWarnings() {
        QTemporaryDir dir;
        qputenv("XDG_CONFIG_HOME", dir.filePath(QStringLiteral("cfg")).toUtf8());
        qputenv("XDG_DATA_HOME", dir.filePath(QStringLiteral("data")).toUtf8());

        ApplicationContext ctx;
        registerCore(ctx);
        registerStyle(ctx);
        registerClipboard(ctx);
        registerColors(ctx);

        ctx.service<ColorStore>().add(1.0, 0.5, 0.0);

        QList<QQmlError> warnings;
        connect(&ctx.engine(), &QQmlEngine::warnings, &ctx.engine(),
                [&warnings](const QList<QQmlError>& errs) { warnings.append(errs); });

        ctx.launcher().enter(QStringLiteral("colors"));
        ctx.launcher().select(1);
        QQmlComponent comp(&ctx.engine(), ctx.launcher().view());
        QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));
        std::unique_ptr<QObject> obj(comp.create());
        QVERIFY(obj != nullptr);
        auto* item = qobject_cast<QQuickItem*>(obj.get());
        QVERIFY(item != nullptr);
        item->setSize(QSizeF(680, 400));
        QCoreApplication::processEvents();
        QVERIFY2(warnings.isEmpty(), warnings.isEmpty() ? "" : qPrintable(warnings.first().toString()));
    }
};

QTEST_MAIN(ColorsTest)
#include "ColorsTest.moc"
