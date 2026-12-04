#include <QQmlComponent>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
#include <array>
#include <memory>
#include <ranges>

#include "core/application_context.hpp"
#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "core/settings.hpp"
#include "features/clipboard/clipboard_mode.hpp"
#include "features/clipboard/clipboard_store.hpp"
#include "features/clipboard/data_control.hpp"
#include "features/emoji/emoji_index.hpp"
#include "features/emoji/emoji_mode.hpp"
#include "register.hpp"
#include "style/style_service.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

using namespace hello;

namespace {

struct FrozenQuery {
    const char* query;
    GlyphFilter filter;
    std::vector<QString> expectedTopIds;
};

} // namespace

class EmojiIndexTest : public QObject {
    Q_OBJECT

private slots:
    void tenFrozenQueriesMatchPythonTopFive() {
        QTemporaryDir dir;
        EmojiIndex index(dir.filePath(QStringLiteral("recent_glyphs.json")));

        const std::vector<FrozenQuery> cases = {
            {"coeur",
             GlyphFilter::Emoji,
             {QStringLiteral("e128525"), QStringLiteral("e128571"), QStringLiteral("e129293"),
              QStringLiteral("e129294"), QStringLiteral("e129392")}},
            {"heart",
             GlyphFilter::Emoji,
             {QStringLiteral("e129782"), QStringLiteral("e128152"), QStringLiteral("e128157"),
              QStringLiteral("e128159"), QStringLiteral("e127892")}},
            {"ecl",
             GlyphFilter::Emoji,
             {QStringLiteral("e127785"), QStringLiteral("e128388"), QStringLiteral("e128497"),
              QStringLiteral("e128498"), QStringLiteral("e9889")}},
            {"allemagne", GlyphFilter::Emoji, {QStringLiteral("fDE")}},
            {"→", GlyphFilter::All, {QStringLiteral("u8594")}},
            {"feu",
             GlyphFilter::Emoji,
             {QStringLiteral("e129512"), QStringLiteral("e129519"), QStringLiteral("e127878"),
              QStringLiteral("e127879"), QStringLiteral("e128293")}},
            {"soleil",
             GlyphFilter::Emoji,
             {QStringLiteral("e128526"), QStringLiteral("e127748"), QStringLiteral("e127749"),
              QStringLiteral("e127751"), QStringLiteral("e127774")}},
            {"fleche",
             GlyphFilter::Symbols,
             {QStringLiteral("u8679"), QStringLiteral("u8963"), QStringLiteral("u9099"),
              QStringLiteral("u8677"), QStringLiteral("u8592")}},
            {"fusee", GlyphFilter::Emoji, {QStringLiteral("e128640")}},
            {"infini",
             GlyphFilter::All,
             {QStringLiteral("u8734"), QStringLiteral("u10718"), QStringLiteral("u11257"),
              QStringLiteral("u10716"), QStringLiteral("u10717")}},
        };

        for (const FrozenQuery& tc : cases) {
            const auto results = index.search(QString::fromUtf8(tc.query), tc.filter);
            QVERIFY2(results.size() >= tc.expectedTopIds.size(), tc.query);
            for (std::size_t i = 0; i < tc.expectedTopIds.size(); ++i) {
                QCOMPARE(results[i].id, tc.expectedTopIds[i]);
            }
        }
    }

    void coeurHeartAndEclFindExpectedEmoji() {
        QTemporaryDir dir;
        EmojiIndex index(dir.filePath(QStringLiteral("recent_glyphs.json")));

        const QString redHeart = QStringLiteral("❤️");
        const auto coeur = index.search(QStringLiteral("coeur"), GlyphFilter::Emoji);
        QVERIFY(std::ranges::any_of(coeur, [&](const Glyph& g) { return g.ch == redHeart; }));

        const auto heart = index.search(QStringLiteral("heart"), GlyphFilter::Emoji);
        QVERIFY(std::ranges::any_of(heart, [&](const Glyph& g) { return g.ch == redHeart; }));

        const auto ecl = index.search(QStringLiteral("ecl"), GlyphFilter::Emoji);
        const QString zap = QStringLiteral("⚡");
        QVERIFY(std::ranges::any_of(ecl, [&](const Glyph& g) { return g.ch == zap; }));
        QCOMPARE(ecl[4].ch, zap);

        const auto flags = index.search(QStringLiteral("allemagne"), GlyphFilter::Emoji);
        QVERIFY(!flags.empty());
        QCOMPARE(flags[0].ch, QStringLiteral("🇩🇪"));
        QCOMPARE(flags[0].code(), QStringLiteral("U+1F1E9 U+1F1EA"));

        const auto arrow = index.search(QStringLiteral("→"), GlyphFilter::All);
        QVERIFY(!arrow.empty());
        QCOMPARE(arrow[0].ch, QStringLiteral("→"));
        QCOMPARE(arrow[0].code(), QStringLiteral("U+2192"));
    }

    void recentsPersistAndPrependOnEmptyQuery() {
        QTemporaryDir dir;
        const QString recentsPath = dir.filePath(QStringLiteral("recent_glyphs.json"));
        {
            EmojiIndex index(recentsPath);
            index.recordRecent(QStringLiteral("🚀"));
            index.recordRecent(QStringLiteral("→"));
            index.recordRecent(QStringLiteral("🚀")); // dédoublonné et remonté en tête
            QCOMPARE(index.recents().size(), std::size_t{2});
            QCOMPARE(index.recents()[0], QStringLiteral("🚀"));
            QCOMPARE(index.recents()[1], QStringLiteral("→"));
        }

        EmojiIndex reloaded(recentsPath);
        const auto emojiOnly = reloaded.search(QString(), GlyphFilter::Emoji);
        QVERIFY(!emojiOnly.empty());
        QCOMPARE(emojiOnly[0].id, QStringLiteral("recent-e128640"));
        QCOMPARE(emojiOnly[0].ch, QStringLiteral("🚀"));

        const auto all = reloaded.search(QString(), GlyphFilter::All);
        QVERIFY(all.size() >= 2);
        QCOMPARE(all[0].ch, QStringLiteral("🚀"));
        QCOMPARE(all[1].ch, QStringLiteral("→"));
    }

    void filterHelpersCycleProperly() {
        QCOMPARE(EmojiIndex::filterTitle(GlyphFilter::All), QStringLiteral("Tout"));
        QCOMPARE(EmojiIndex::filterTitle(GlyphFilter::Emoji), QStringLiteral("Emoji"));
        QCOMPARE(EmojiIndex::filterTitle(GlyphFilter::Symbols), QStringLiteral("Symboles"));
        QCOMPARE(EmojiIndex::nextFilter(GlyphFilter::All), GlyphFilter::Emoji);
        QCOMPARE(EmojiIndex::nextFilter(GlyphFilter::Emoji), GlyphFilter::Symbols);
        QCOMPARE(EmojiIndex::nextFilter(GlyphFilter::Symbols), GlyphFilter::All);
    }

    void emojiModeMetadataAndItemKind() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        ClipboardStore store(dir.filePath(QStringLiteral("clipboard.json")),
                             dir.filePath(QStringLiteral("clipboard")), settings);
        DataControl dc(store, settings);
        EmojiIndex index(dir.filePath(QStringLiteral("recent_glyphs.json")));
        Registries registries;
        LauncherModel launcher(registries);
        auto* mode = new EmojiMode(index, dc, launcher);
        registries.addMode(mode);

        launcher.enter(QStringLiteral("emoji"));
        QCOMPARE(launcher.placeholder(), QStringLiteral("Rechercher un emoji ou un symbole…"));
        QCOMPARE(launcher.emptyText(), QStringLiteral("Aucun caractère trouvé"));

        launcher.setQuery(QStringLiteral("allemagne"));
        QCOMPARE(launcher.items()->rowCount(), 1);
        const Item* first = launcher.items()->at(0);
        QVERIFY(first != nullptr);
        QCOMPARE(first->kind, ItemKind::Emoji);
        QCOMPARE(first->icon.kind, Icon::Text);
        QCOMPARE(first->icon.name, QStringLiteral("🇩🇪"));
        QCOMPARE(mode->selectedChar(), QStringLiteral("🇩🇪"));
        QCOMPARE(mode->selectedCode(), QStringLiteral("U+1F1E9 U+1F1EA"));

        // Collage d'un caractère sans U+FE0F trouve la version emoji correspondante (comme glyphs.py).
        const auto templeNoFe0f = index.search(QStringLiteral("🏛"), GlyphFilter::Emoji);
        QVERIFY(!templeNoFe0f.empty());
        QCOMPARE(templeNoFe0f[0].ch, QStringLiteral("🏛️"));
    }

    void emojiGridQmlLoadsWithoutWarnings() {
        QTemporaryDir dir;
        qputenv("XDG_CONFIG_HOME", dir.filePath(QStringLiteral("cfg")).toUtf8());
        qputenv("XDG_DATA_HOME", dir.filePath(QStringLiteral("data")).toUtf8());

        ApplicationContext ctx;
        registerCore(ctx);
        registerStyle(ctx);
        registerClipboard(ctx);
        registerEmoji(ctx);

        QList<QQmlError> warnings;
        connect(&ctx.engine(), &QQmlEngine::warnings, &ctx.engine(),
                [&warnings](const QList<QQmlError>& errs) { warnings.append(errs); });

        ctx.launcher().enter(QStringLiteral("emoji"));
        ctx.launcher().setQuery(QStringLiteral("coeur"));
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

QTEST_MAIN(EmojiIndexTest)
#include "EmojiIndexTest.moc"
