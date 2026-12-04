#include <QSignalSpy>
#include <QTest>
#include <algorithm>
#include <random>

#include "core/item_model.hpp"
#include "core/launcher_model.hpp"
#include "core/registries.hpp"

using namespace hello;

namespace {

Item makeItem(const QString& id, std::function<void()> run = [] {}) {
    Item item;
    item.id = id;
    item.title = id;
    item.icon = Icon::symbol(QStringLiteral("hello-apps-symbolic"));
    item.primary = Action{QStringLiteral("Ouvrir"), std::move(run)};
    return item;
}

QStringList ids(const LauncherModel& model) {
    QStringList out;
    const ItemModel& items = *model.items();
    for (int i = 0; i < items.rowCount(); ++i)
        out << items.data(items.index(i), ItemModel::ItemIdRole).toString();
    return out;
}

class ScoredSource : public RootSource {
public:
    explicit ScoredSource(std::vector<int> scores, QString prefix = QStringLiteral("s"))
        : m_scores(std::move(scores)), m_prefix(std::move(prefix)) {}
    Placement placement() const override { return Placement::Scored; }
    void collect(const RootQuery&, std::vector<Scored>& out) override {
        for (int score : m_scores)
            out.push_back({score, [this, score] { return makeItem(m_prefix + QString::number(score)); }});
    }

private:
    std::vector<int> m_scores;
    QString m_prefix;
};

class InterceptSource : public RootSource {
public:
    Placement placement() const override { return Placement::Intercept; }
    std::optional<std::vector<Item>> intercept(const RootQuery& q) override {
        if (!q.trimmed.startsWith('?')) return std::nullopt;
        lastQuery = q;
        return std::vector<Item>{makeItem(QStringLiteral("agent"))};
    }
    RootQuery lastQuery;
};

class ListSource : public RootSource {
public:
    ListSource(Placement placement, QString id, int priority = 0)
        : m_placement(placement), m_id(std::move(id)), m_priority(priority) {}
    Placement placement() const override { return m_placement; }
    int priority() const override { return m_priority; }
    std::vector<Item> items(const RootQuery&, const std::vector<Item>& soFar) override {
        seen = static_cast<int>(soFar.size());
        return {makeItem(m_id)};
    }
    int seen = -1;

private:
    Placement m_placement;
    QString m_id;
    int m_priority;
};

class FakeMode : public Mode {
public:
    QString id() const override { return QStringLiteral("fake"); }
    QString title() const override { return QStringLiteral("Faux"); }
    QString icon() const override { return QStringLiteral("hello-apps-symbolic"); }
    QString placeholder() const override { return QStringLiteral("Rechercher un faux…"); }
    std::vector<Item> items(const QString& query) override {
        lastQuery = query;
        std::vector<Item> out;
        for (int i = 0; i < count; ++i)
            out.push_back(makeItem(QStringLiteral("m%1").arg(i)));
        return out;
    }
    void setCount(int n) {
        count = n;
        emit itemsChanged();
    }
    QString lastQuery;
    int count = 2;
};

} // namespace

class LauncherModelTest : public QObject {
    Q_OBJECT

private slots:
    void scoredOrderAndCap40() {
        std::vector<int> scores(50);
        std::iota(scores.begin(), scores.end(), 100);
        std::shuffle(scores.begin(), scores.end(), std::mt19937(42));
        Registries registries;
        registries.addRootSource(std::make_unique<ScoredSource>(scores));
        LauncherModel model(registries);
        model.setQuery(QStringLiteral("x"));
        const QStringList result = ids(model);
        QCOMPARE(result.size(), 40);
        QCOMPARE(result.first(), QStringLiteral("s149"));
        QCOMPARE(result.last(), QStringLiteral("s110"));
        for (int i = 1; i < result.size(); ++i)
            QVERIFY(result[i - 1].mid(1).toInt() > result[i].mid(1).toInt());
    }

    void scoredTiesKeepSourceOrder() {
        Registries registries;
        registries.addRootSource(std::make_unique<ScoredSource>(std::vector<int>{5}, QStringLiteral("a")));
        registries.addRootSource(std::make_unique<ScoredSource>(std::vector<int>{5}, QStringLiteral("b")));
        LauncherModel model(registries);
        model.setQuery(QStringLiteral("x"));
        QCOMPARE(ids(model), (QStringList{"a5", "b5"}));
    }

    void interceptReplaces() {
        Registries registries;
        auto intercept = std::make_unique<InterceptSource>();
        auto* interceptPtr = intercept.get();
        registries.addRootSource(std::make_unique<ScoredSource>(std::vector<int>{1, 2}));
        registries.addRootSource(std::make_unique<ListSource>(RootSource::Placement::Leading, "lead"));
        registries.addRootSource(std::move(intercept));
        LauncherModel model(registries);

        model.setQuery(QStringLiteral("  ?Météo "));
        QCOMPARE(ids(model), QStringList{"agent"});
        QCOMPARE(interceptPtr->lastQuery.raw, QStringLiteral("  ?Météo "));
        QCOMPARE(interceptPtr->lastQuery.trimmed, QStringLiteral("?Météo"));
        QCOMPARE(interceptPtr->lastQuery.folded, QStringLiteral("?meteo"));

        model.setQuery(QStringLiteral("x"));
        QCOMPARE(ids(model), (QStringList{"lead", "s2", "s1"}));
    }

    void leadingThenScoredThenFallbackThenTrailing() {
        Registries registries;
        auto fallback = std::make_unique<ListSource>(RootSource::Placement::Fallback, "fallback");
        auto* fallbackPtr = fallback.get();
        registries.addRootSource(std::make_unique<ListSource>(RootSource::Placement::Trailing, "trail"));
        registries.addRootSource(std::move(fallback));
        registries.addRootSource(std::make_unique<ScoredSource>(std::vector<int>{3, 7}));
        registries.addRootSource(std::make_unique<ListSource>(RootSource::Placement::Leading, "lead2", 2));
        registries.addRootSource(std::make_unique<ListSource>(RootSource::Placement::Leading, "lead1", 1));
        LauncherModel model(registries);
        model.setQuery(QStringLiteral("x"));
        QCOMPARE(ids(model), (QStringList{"lead1", "lead2", "s7", "s3", "fallback", "trail"}));
        QCOMPARE(fallbackPtr->seen, 4);
    }

    void emptyRootQueryWithoutInterceptIsEmpty() {
        Registries registries;
        registries.addRootSource(std::make_unique<ScoredSource>(std::vector<int>{1}));
        LauncherModel model(registries);
        model.setQuery(QStringLiteral("x"));
        QCOMPARE(model.items()->rowCount(), 1);
        model.setQuery(QStringLiteral("   "));
        QCOMPARE(model.items()->rowCount(), 0);
    }

    void backFromModeReturnsRoot() {
        Registries registries;
        auto* mode = new FakeMode;
        registries.addMode(mode);
        LauncherModel model(registries);
        QCOMPARE(model.placeholder(), QStringLiteral("Tape pour chercher…"));
        model.setQuery(QStringLiteral("abc"));

        QSignalSpy modeSpy(&model, &LauncherModel::modeChanged);
        model.enter(QStringLiteral("fake"));
        QCOMPARE(model.mode(), QStringLiteral("fake"));
        QCOMPARE(model.query(), QString());
        QCOMPARE(model.placeholder(), QStringLiteral("Rechercher un faux…"));
        QCOMPARE(ids(model), (QStringList{"m0", "m1"}));
        QCOMPARE(modeSpy.count(), 1);

        QVERIFY(model.back());
        QCOMPARE(model.mode(), QStringLiteral("root"));
        QCOMPARE(model.query(), QStringLiteral("abc"));
        QCOMPARE(modeSpy.count(), 2);
    }

    // Profondeur de la pile, lue par l'interface pour le sens du changement d'écran.
    void depthFollowsTheModeStack() {
        Registries registries;
        registries.addMode(new FakeMode);
        LauncherModel model(registries);
        QCOMPARE(model.depth(), 0);
        int seen = -1;
        connect(&model, &LauncherModel::modeChanged, this, [&] { seen = model.depth(); });
        model.enter(QStringLiteral("fake"));
        QCOMPARE(model.depth(), 1);
        QCOMPARE(seen, 1);
        QVERIFY(model.back());
        QCOMPARE(model.depth(), 0);
        QCOMPARE(seen, 0);
        model.enter(QStringLiteral("fake"));
        model.resetToRoot();
        QCOMPARE(model.depth(), 0);
        QCOMPARE(seen, 0);
    }

    void enterUnknownModeIsIgnored() {
        Registries registries;
        LauncherModel model(registries);
        model.enter(QStringLiteral("nope"));
        QCOMPARE(model.mode(), QStringLiteral("root"));
    }

    void backAtEmptyRootReturnsFalse() {
        Registries registries;
        LauncherModel model(registries);
        QVERIFY(!model.back());
        QCOMPARE(model.mode(), QStringLiteral("root"));
    }

    void backClearsQueryFirst() {
        Registries registries;
        auto* mode = new FakeMode;
        registries.addMode(mode);
        LauncherModel model(registries);

        model.setQuery(QStringLiteral("abc"));
        QVERIFY(model.back());
        QCOMPARE(model.query(), QString());
        QVERIFY(!model.back());

        model.enter(QStringLiteral("fake"));
        model.setQuery(QStringLiteral("q"));
        QCOMPARE(mode->lastQuery, QStringLiteral("q"));
        QVERIFY(model.back());
        QCOMPARE(model.mode(), QStringLiteral("fake"));
        QCOMPARE(model.query(), QString());
        QVERIFY(model.back());
        QCOMPARE(model.mode(), QStringLiteral("root"));
    }

    // model.py:_move borne la sélection aux extrémités (pas de bouclage).
    void moveClamps() {
        Registries registries;
        registries.addRootSource(std::make_unique<ScoredSource>(std::vector<int>{1, 2, 3}));
        LauncherModel model(registries);
        model.move(1);
        QCOMPARE(model.selected(), 0);
        model.setQuery(QStringLiteral("x"));
        QSignalSpy spy(&model, &LauncherModel::selectedChanged);
        model.move(1);
        QCOMPARE(model.selected(), 1);
        model.move(5);
        QCOMPARE(model.selected(), 2);
        model.move(-1);
        QCOMPARE(model.selected(), 1);
        model.move(-5);
        QCOMPARE(model.selected(), 0);
        QCOMPARE(spy.count(), 4);
        model.select(2);
        model.setQuery(QStringLiteral("y"));
        QCOMPARE(model.selected(), 0);
    }

    void activatePrimaryRuns() {
        QStringList ran;
        Registries registries;
        class Source : public RootSource {
        public:
            explicit Source(QStringList& ran) : m_ran(ran) {}
            Placement placement() const override { return Placement::Leading; }
            std::vector<Item> items(const RootQuery&, const std::vector<Item>&) override {
                Item a = makeItem(QStringLiteral("a"), [this] { m_ran << "a.primary"; });
                a.secondary = Action{QStringLiteral("Second"), [this] { m_ran << "a.secondary"; }};
                a.tertiary = Action{QStringLiteral("Troisième"), [this] { m_ran << "a.tertiary"; }};
                a.remove = Action{QStringLiteral("Oublier"), [this] { m_ran << "a.remove"; }};
                a.copyText = QStringLiteral("texte");
                Item b = makeItem(QStringLiteral("b"), [this] { m_ran << "b.primary"; });
                return {a, b};
            }

        private:
            QStringList& m_ran;
        };
        registries.addRootSource(std::make_unique<Source>(ran));
        LauncherModel model(registries);
        model.setQuery(QStringLiteral("x"));

        model.activate(QStringLiteral("primary"));
        model.activate(QStringLiteral("secondary"));
        model.activate(QStringLiteral("tertiary"));
        model.activate(QStringLiteral("remove"));
        QCOMPARE(ran, (QStringList{"a.primary", "a.secondary", "a.tertiary", "a.remove"}));

        QSignalSpy copySpy(&model, &LauncherModel::copyRequested);
        QSignalSpy hideSpy(&model, &LauncherModel::requestHide);
        model.activate(QStringLiteral("copy"));
        QCOMPARE(copySpy.count(), 1);
        QCOMPARE(copySpy.first().first().toString(), QStringLiteral("texte"));
        QCOMPARE(hideSpy.count(), 1);

        ran.clear();
        model.move(1);
        model.activate(QStringLiteral("secondary"));
        model.activate(QStringLiteral("copy"));
        QCOMPARE(ran, QStringList{"b.primary"});
    }

    void completeUsesCompletion() {
        Registries registries;
        class Source : public RootSource {
        public:
            Placement placement() const override { return Placement::Leading; }
            std::vector<Item> items(const RootQuery&, const std::vector<Item>&) override {
                Item a = makeItem(QStringLiteral("a"));
                a.completion = QStringLiteral("cd Documents/");
                return {a};
            }
        };
        registries.addRootSource(std::make_unique<Source>());
        LauncherModel model(registries);
        model.setQuery(QStringLiteral("cd Doc"));
        model.complete();
        QCOMPARE(model.query(), QStringLiteral("cd Documents/"));
    }

    void modeItemsChangedRefreshes() {
        Registries registries;
        auto* mode = new FakeMode;
        registries.addMode(mode);
        LauncherModel model(registries);
        model.enter(QStringLiteral("fake"));
        mode->setCount(5);
        QCOMPARE(model.items()->rowCount(), 5);
        model.back();
        mode->setCount(1);
        QCOMPARE(model.items()->rowCount(), 0);
    }

    void flashClearsAfterDelay() {
        Registries registries;
        LauncherModel model(registries);
        QSignalSpy spy(&model, &LauncherModel::flashChanged);
        model.showFlash(QStringLiteral("Copié"));
        QCOMPARE(model.flash(), QStringLiteral("Copié"));
        QTest::qWait(1800);
        QCOMPARE(model.flash(), QStringLiteral("Copié"));
        QTRY_COMPARE_WITH_TIMEOUT(model.flash(), QString(), 1000);
        QCOMPARE(spy.count(), 2);
    }

    void itemModelRoles() {
        Registries registries;
        class Source : public RootSource {
        public:
            Placement placement() const override { return Placement::Leading; }
            std::vector<Item> items(const RootQuery&, const std::vector<Item>&) override {
                Item a = makeItem(QStringLiteral("app:firefox.desktop"));
                a.title = QStringLiteral("Firefox");
                a.icon = Icon{Icon::Theme, QStringLiteral("firefox"), {}};
                a.subtitle = QStringLiteral("Navigateur");
                a.section = QStringLiteral("Récents");
                a.accessory = QStringLiteral("il y a 5 min");
                a.checked = true;
                a.secondary = Action{QStringLiteral("Second"), [] {}};
                return {a};
            }
        };
        registries.addRootSource(std::make_unique<Source>());
        LauncherModel model(registries);
        model.setQuery(QStringLiteral("x"));
        const ItemModel& items = *model.items();
        const QHash<int, QByteArray> names = items.roleNames();
        const auto get = [&](const char* role) {
            return items.data(items.index(0), names.key(QByteArray(role)));
        };
        QCOMPARE(get("itemId").toString(), QStringLiteral("app:firefox.desktop"));
        QCOMPARE(get("title").toString(), QStringLiteral("Firefox"));
        QCOMPARE(get("subtitle").toString(), QStringLiteral("Navigateur"));
        QCOMPARE(get("section").toString(), QStringLiteral("Récents"));
        QCOMPARE(get("accessory").toString(), QStringLiteral("il y a 5 min"));
        QCOMPARE(get("iconKind").toString(), QStringLiteral("theme"));
        QCOMPARE(get("iconName").toString(), QStringLiteral("firefox"));
        QCOMPARE(get("iconColor").toString(), QString());
        QCOMPARE(get("checked").toBool(), true);
        QCOMPARE(get("hasSecondary").toBool(), true);
        QCOMPARE(get("hasTertiary").toBool(), false);
    }

    void actionsListsEveryAvailableAction() {
        Registries registries;
        class Source : public RootSource {
        public:
            Placement placement() const override { return Placement::Leading; }
            std::vector<Item> items(const RootQuery&, const std::vector<Item>&) override {
                Item full = makeItem(QStringLiteral("full"));
                full.secondary = Action{QStringLiteral("Afficher le lanceur"), [] {}};
                full.tertiary = Action{QStringLiteral("Quitter l'app"), [] {}};
                full.copyText = QStringLiteral("texte");
                full.remove = Action{QStringLiteral("Désinstaller"), [] {}};
                return {full, makeItem(QStringLiteral("simple"))};
            }
        };
        registries.addRootSource(std::make_unique<Source>());
        LauncherModel model(registries);
        model.setQuery(QStringLiteral("x"));

        const auto field = [](const QVariant& v, const char* key) { return v.toMap().value(key).toString(); };
        QVariantList actions = model.actions();
        QCOMPARE(actions.size(), 5);
        const QStringList kinds{"primary", "secondary", "tertiary", "copy", "remove"};
        const QStringList titles{"Ouvrir", "Afficher le lanceur", "Quitter l'app", "Copier", "Désinstaller"};
        const QStringList keys{"↵", "Ctrl ↵", "Alt ↵", "⇧ ↵", "⇧ Suppr"};
        for (int i = 0; i < 5; ++i) {
            QCOMPARE(field(actions[i], "kind"), kinds[i]);
            QCOMPARE(field(actions[i], "title"), titles[i]);
            QCOMPARE(field(actions[i], "shortcut"), keys[i]);
        }

        QSignalSpy spy(&model, &LauncherModel::selectedChanged);
        model.move(1);
        QCOMPARE(spy.count(), 1);
        actions = model.actions();
        QCOMPARE(actions.size(), 1);
        QCOMPARE(field(actions[0], "title"), QStringLiteral("Ouvrir"));
    }

    void actionsEmptyWithoutItems() {
        Registries registries;
        LauncherModel model(registries);
        model.setQuery(QStringLiteral("x"));
        QVERIFY(model.actions().isEmpty());
        QVERIFY(model.current().isEmpty());
    }

    void currentDescribesSelectedKind() {
        Registries registries;
        class Source : public RootSource {
        public:
            Placement placement() const override { return Placement::Leading; }
            std::vector<Item> items(const RootQuery&, const std::vector<Item>&) override {
                Item a = makeItem(QStringLiteral("a"));
                a.kind = ItemKind::Terminal;
                Item b = makeItem(QStringLiteral("b"));
                b.kind = ItemKind::Folder;
                return {a, b};
            }
        };
        registries.addRootSource(std::make_unique<Source>());
        LauncherModel model(registries);
        model.setQuery(QStringLiteral("x"));
        QCOMPARE(model.current().value("kindLabel").toString(), QStringLiteral("terminal"));
        QCOMPARE(model.current().value("kindIcon").toString(), QStringLiteral("hello-terminal-symbolic"));
        QCOMPARE(model.current().value("glyph").toString(), QStringLiteral("hello-terminal-symbolic"));
        model.move(1);
        QCOMPARE(model.current().value("kindLabel").toString(), QStringLiteral("dossier"));
    }

    void titleFollowsMode() {
        Registries registries;
        auto* mode = new FakeMode;
        registries.addMode(mode);
        LauncherModel model(registries);
        QCOMPARE(model.title(), QStringLiteral("Hello"));
        QSignalSpy spy(&model, &LauncherModel::modeChanged);
        model.enter(QStringLiteral("fake"));
        QCOMPARE(model.title(), QStringLiteral("Faux"));
        QVERIFY(spy.count() >= 1);
    }

    void tileCountCountsLeadingRecents() {
        Registries registries;
        class Suggestions : public RootSource {
        public:
            Placement placement() const override { return Placement::Intercept; }
            std::optional<std::vector<Item>> intercept(const RootQuery& q) override {
                if (!q.trimmed.isEmpty()) return std::nullopt;
                std::vector<Item> out;
                for (const char* id : {"r1", "r2", "r3", "r4"}) {
                    Item item = makeItem(QString::fromLatin1(id));
                    item.section = QStringLiteral("Récents");
                    out.push_back(item);
                }
                Item cmd = makeItem(QStringLiteral("c"));
                cmd.section = QStringLiteral("Commandes");
                out.push_back(cmd);
                return out;
            }
        };
        registries.addRootSource(std::make_unique<Suggestions>());
        registries.addRootSource(std::make_unique<ScoredSource>(std::vector<int>{1}));
        LauncherModel model(registries);
        model.refresh();
        QCOMPARE(model.tileCount(), 4);
        model.setQuery(QStringLiteral("x"));
        QCOMPARE(model.tileCount(), 0);
        model.setQuery(QString());
        QCOMPARE(model.tileCount(), 4);

        auto* mode = new FakeMode;
        registries.addMode(mode);
        model.enter(QStringLiteral("fake"));
        QCOMPARE(model.tileCount(), 0);
    }
};

QTEST_GUILESS_MAIN(LauncherModelTest)
#include "LauncherModelTest.moc"
