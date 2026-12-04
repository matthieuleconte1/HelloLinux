#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>

#include "core/application_context.hpp"
#include "core/item_model.hpp"
#include "features/grid/apps_mode.hpp"
#include "search/app_index.hpp"
#include "search/register_search.hpp"
#include "search/usage.hpp"
#include "system/register_system.hpp"

using namespace hello;

namespace {

class ScopedEnv {
public:
    ScopedEnv(const char* name, const QByteArray& value) : m_name(name) {
        if (qEnvironmentVariableIsSet(name)) {
            m_hadOld = true;
            m_old = qgetenv(name);
        }
        if (value.isNull())
            qunsetenv(name);
        else
            qputenv(name, value);
    }
    ~ScopedEnv() {
        if (m_hadOld)
            qputenv(m_name, m_old);
        else
            qunsetenv(m_name);
    }

private:
    const char* m_name;
    bool m_hadOld = false;
    QByteArray m_old;
};

void writeDesktopApp(const QDir& appsDir, const QString& fileName, const QString& name,
                     const QString& comment = {}, const QString& keywords = {}) {
    QFile file(appsDir.filePath(fileName));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
    QTextStream out(&file);
    out << "[Desktop Entry]\n"
        << "Type=Application\n"
        << "Name=" << name << "\n";
    if (!comment.isEmpty()) out << "Comment=" << comment << "\n";
    if (!keywords.isEmpty()) out << "Keywords=" << keywords << "\n";
    out << "Exec=/bin/true\n"
        << "Icon=application-x-executable\n";
}

QStringList itemIds(const LauncherModel& model) {
    QStringList out;
    const ItemModel& items = *model.items();
    for (int i = 0; i < items.rowCount(); ++i)
        out << items.at(i)->id;
    return out;
}

} // namespace

class AppsGridTest : public QObject {
    Q_OBJECT

private slots:
    void panelSizesAndGridColumnsMatchPython() {
        // Valeurs de hello/settings.py:PANEL_SIZES et grid_columns().
        QCOMPARE(AppsMode::panelDimensions(QStringLiteral("compact")), QSize(680, 420));
        QCOMPARE(AppsMode::panelDimensions(QStringLiteral("standard")), QSize(760, 480));
        QCOMPARE(AppsMode::panelDimensions(QStringLiteral("large")), QSize(880, 560));
        QCOMPARE(AppsMode::panelDimensions(QStringLiteral("inconnu")), QSize(760, 480));

        QCOMPARE(AppsMode::gridColumns(QStringLiteral("compact")), 10);
        QCOMPARE(AppsMode::gridColumns(QStringLiteral("standard")), 11);
        QCOMPARE(AppsMode::gridColumns(QStringLiteral("large")), 13);
        QCOMPARE(AppsMode::gridColumns(QStringLiteral("inconnu")), 11);
    }

    void appsPerPageMatchesPythonPanelSizeAndViewport() {
        QTemporaryDir tmp;
        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);
        registerAppsGrid(ctx);

        auto* mode = qobject_cast<AppsMode*>(ctx.registries().mode(QStringLiteral("apps")));
        QVERIFY(mode != nullptr);

        // Standard (760x480) : clamp((760-36)/128, 5, 9) = 5 ; clamp((480-142)/134, 3, 5) = 3 → 15
        QCOMPARE(mode->columns(), 5);
        QCOMPARE(mode->rows(), 3);
        QCOMPARE(mode->appsPerPage(), 15);

        // Large (880x560) : clamp((880-36)/128, 5, 9) = 6 ; clamp((560-142)/134, 3, 5) = 3 → 18
        QSignalSpy layoutSpy(mode, &AppsMode::layoutChanged);
        ctx.settings().setValue(QStringLiteral("panelSize"), QStringLiteral("large"));
        QCOMPARE(layoutSpy.count(), 1);
        QCOMPARE(mode->columns(), 6);
        QCOMPARE(mode->rows(), 3);
        QCOMPARE(mode->appsPerPage(), 18);

        // Compact (680x420) : 5 × 3 = 15
        ctx.settings().setValue(QStringLiteral("panelSize"), QStringLiteral("compact"));
        QCOMPARE(layoutSpy.count(), 2);
        QCOMPARE(mode->columns(), 5);
        QCOMPARE(mode->rows(), 3);
        QCOMPARE(mode->appsPerPage(), 15);

        // Formule ui.py:_app_grid pour d'autres tailles de fenêtre (bornes 5..9 et 3..5).
        QCOMPARE(AppsMode::gridDimensions(1180, 800), QSize(8, 4));
        QCOMPARE(AppsMode::gridDimensions(400, 300), QSize(5, 3));
        QCOMPARE(AppsMode::gridDimensions(2000, 1400), QSize(9, 5));
    }

    void turnPageIsBoundedAndUpdatesSelection() {
        QTemporaryDir tmp;
        const QDir dataDir(tmp.filePath(QStringLiteral("xdg")));
        const QDir appsDir(dataDir.filePath(QStringLiteral("applications")));
        QVERIFY(appsDir.mkpath(QStringLiteral(".")));
        for (int i = 1; i <= 40; ++i) {
            const QString num = QStringLiteral("%1").arg(i, 2, 10, QLatin1Char('0'));
            writeDesktopApp(appsDir, QStringLiteral("app-%1.desktop").arg(num),
                            QStringLiteral("App %1").arg(num));
        }

        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", dataDir.absolutePath().toUtf8());
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);
        registerAppsGrid(ctx);

        auto* mode = qobject_cast<AppsMode*>(ctx.registries().mode(QStringLiteral("apps")));
        QVERIFY(mode != nullptr);

        ctx.launcher().enter(QStringLiteral("apps"));
        QCOMPARE(mode->itemCount(), 40);
        QCOMPARE(mode->appsPerPage(), 15);
        QCOMPARE(mode->pageCount(), 3);
        QCOMPARE(mode->currentPage(), 0);
        QCOMPARE(mode->pages().size(), 3);
        QCOMPARE(mode->pages().at(0).toList().size(), 15);
        QCOMPARE(mode->pages().at(1).toList().size(), 15);
        QCOMPARE(mode->pages().at(2).toList().size(), 10);

        // Borné au début : ne bouge pas.
        ctx.launcher().select(4);
        QCOMPARE(mode->turnPage(-1), false);
        QCOMPARE(ctx.launcher().selected(), 4);
        QCOMPARE(mode->currentPage(), 0);

        // Page suivante → premier élément de la page 1 (index 15).
        QCOMPARE(mode->turnPage(1), true);
        QCOMPARE(ctx.launcher().selected(), 15);
        QCOMPARE(mode->currentPage(), 1);

        // Depuis le milieu de la page 1 → premier élément de la page 2 (index 30).
        ctx.launcher().select(22);
        QCOMPARE(mode->turnPage(1), true);
        QCOMPARE(ctx.launcher().selected(), 30);
        QCOMPARE(mode->currentPage(), 2);

        // Borné à la fin : ne bouge pas.
        ctx.launcher().select(35);
        QCOMPARE(mode->turnPage(1), false);
        QCOMPARE(ctx.launcher().selected(), 35);
        QCOMPARE(mode->currentPage(), 2);

        // Retour page précédente → index 15.
        QCOMPARE(mode->turnPage(-1), true);
        QCOMPARE(ctx.launcher().selected(), 15);
        QCOMPARE(mode->currentPage(), 1);

        // Accès direct à une page, borné.
        mode->goToPage(2);
        QCOMPARE(ctx.launcher().selected(), 30);
        QCOMPARE(mode->currentPage(), 2);
        mode->goToPage(99);
        QCOMPARE(mode->currentPage(), 2);
        mode->goToPage(-3);
        QCOMPARE(ctx.launcher().selected(), 0);
        QCOMPARE(mode->currentPage(), 0);

        // Grille vide : pageCount reste 1, turnPage ne plante pas.
        ctx.launcher().setQuery(QStringLiteral("aucune-app-ne-correspond"));
        QCOMPARE(mode->itemCount(), 0);
        QCOMPARE(mode->pageCount(), 1);
        QCOMPARE(mode->currentPage(), 0);
        QCOMPARE(mode->turnPage(1), false);
        QCOMPARE(mode->turnPage(-1), false);
    }

    void moveHorizontalAndVerticalRespectColumns() {
        QTemporaryDir tmp;
        const QDir dataDir(tmp.filePath(QStringLiteral("xdg")));
        const QDir appsDir(dataDir.filePath(QStringLiteral("applications")));
        QVERIFY(appsDir.mkpath(QStringLiteral(".")));
        for (int i = 1; i <= 25; ++i) {
            const QString num = QStringLiteral("%1").arg(i, 2, 10, QLatin1Char('0'));
            writeDesktopApp(appsDir, QStringLiteral("app-%1.desktop").arg(num),
                            QStringLiteral("App %1").arg(num));
        }

        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", dataDir.absolutePath().toUtf8());
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);
        registerAppsGrid(ctx);

        auto* mode = qobject_cast<AppsMode*>(ctx.registries().mode(QStringLiteral("apps")));
        QVERIFY(mode != nullptr);

        ctx.launcher().enter(QStringLiteral("apps"));
        QCOMPARE(mode->columns(), 5);

        mode->moveHorizontal(1);
        QCOMPARE(ctx.launcher().selected(), 1);
        mode->moveVertical(1);
        QCOMPARE(ctx.launcher().selected(), 6);
        mode->moveVertical(2);
        QCOMPARE(ctx.launcher().selected(), 16);
        QCOMPARE(mode->currentPage(), 1);
        mode->moveHorizontal(-2);
        QCOMPARE(ctx.launcher().selected(), 14);
        QCOMPARE(mode->currentPage(), 0);
        mode->moveVertical(-10);
        QCOMPARE(ctx.launcher().selected(), 0);
    }

    void queryFilterMatchesPythonGridAppItemsOrderAndKeepsActions() {
        QTemporaryDir tmp;
        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        ScopedEnv lang("LANG", "fr_FR.UTF-8");
        ScopedEnv lcAll("LC_ALL", {});
        ScopedEnv language("LANGUAGE", {});

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);
        registerAppsGrid(ctx);

        bool uninstallCalled = false;
        ctx.service<AppIndex>().setUninstallHandler(
            [&uninstallCalled](const App&) { uninstallCalled = true; });

        // Enregistre un fort usage pour Firefox sur « f » : _grid_app_items n'applique pas de boost frécence,
        // donc « Files » (score 896) reste devant « Firefox » (score 894) dans la grille.
        auto& usage = ctx.service<Usage>();
        usage.record(QStringLiteral("app:firefox.desktop"), QStringLiteral("f"));
        usage.record(QStringLiteral("app:firefox.desktop"), QStringLiteral("f"));
        usage.record(QStringLiteral("app:firefox.desktop"), QStringLiteral("f"));

        ctx.launcher().enter(QStringLiteral("apps"));

        // Requête vide : toutes les apps visibles dans l'ordre de l'index, toutes en ItemKind::App.
        const auto& indexed = ctx.service<AppIndex>().apps();
        QCOMPARE(ctx.launcher().items()->rowCount(), static_cast<int>(indexed.size()));
        for (int i = 0; i < ctx.launcher().items()->rowCount(); ++i) {
            const Item* item = ctx.launcher().items()->at(i);
            QVERIFY(item != nullptr);
            QCOMPARE(item->id, indexed[static_cast<std::size_t>(i)].id);
            QCOMPARE(item->kind, ItemKind::App);
            QCOMPARE(item->primary.title, QStringLiteral("Ouvrir"));
            QVERIFY(item->secondary.has_value());
            QCOMPARE(item->secondary->title, QStringLiteral("Afficher le lanceur"));
            QVERIFY(item->remove.has_value());
            QCOMPARE(item->remove->title, QStringLiteral("Désinstaller"));
        }

        // L'action de désinstallation reste branchée.
        ctx.launcher().activate(QStringLiteral("remove"));
        QVERIFY(uninstallCalled);

        // Filtre par requête : ordre exact de model.py:_grid_app_items (score décroissant, sans boost).
        ctx.launcher().setQuery(QStringLiteral("f"));
        const QStringList filtered = itemIds(ctx.launcher());
        const qsizetype filesIdx = filtered.indexOf(QStringLiteral("app:files.desktop"));
        const qsizetype firefoxIdx = filtered.indexOf(QStringLiteral("app:firefox.desktop"));
        QVERIFY(filesIdx >= 0);
        QVERIFY(firefoxIdx >= 0);
        QVERIFY(filesIdx < firefoxIdx);
    }

    void modeMetadataAndCommandRegistration() {
        QTemporaryDir tmp;
        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", QByteArray(QT_TESTCASE_SOURCEDIR "/data"));
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);
        registerAppsGrid(ctx);

        Mode* mode = ctx.registries().mode(QStringLiteral("apps"));
        QVERIFY(mode != nullptr);
        QCOMPARE(mode->id(), QStringLiteral("apps"));
        QCOMPARE(mode->title(), QStringLiteral("Applications"));
        QCOMPARE(mode->icon(), QStringLiteral("hello-apps-symbolic"));
        QCOMPARE(mode->placeholder(), QStringLiteral("Rechercher une application…"));
        QCOMPARE(mode->emptyText(), QStringLiteral("Aucune application"));
        QVERIFY(mode->view().toString().endsWith(QStringLiteral("AppGrid.qml")));

        // La commande « Toutes les applications » répond aux mots-clés exacts du Python (model.py).
        for (const QString& q :
             {QStringLiteral("applications"), QStringLiteral("apps"), QStringLiteral("launchpad"),
              QStringLiteral("grille"), QStringLiteral("toutes"), QStringLiteral("icones")}) {
            ctx.launcher().resetToRoot();
            ctx.launcher().setQuery(q);
            const QStringList ids = itemIds(ctx.launcher());
            QVERIFY2(ids.contains(QStringLiteral("cmd.apps")), qPrintable(q));
            const int idx = static_cast<int>(ids.indexOf(QStringLiteral("cmd.apps")));
            ctx.launcher().select(idx);
            ctx.launcher().activate(QStringLiteral("primary"));
            QCOMPARE(ctx.launcher().mode(), QStringLiteral("apps"));
        }

        // Aucun mot-clé inventé hors du Python.
        ctx.launcher().resetToRoot();
        ctx.launcher().setQuery(QStringLiteral("▦"));
        QVERIFY(!itemIds(ctx.launcher()).contains(QStringLiteral("cmd.apps")));
    }

    void wheelAndTouchpadGesturesTurnPagesWithThresholdAndCooldown() {
        QTemporaryDir tmp;
        const QDir dataDir(tmp.filePath(QStringLiteral("xdg")));
        const QDir appsDir(dataDir.filePath(QStringLiteral("applications")));
        QVERIFY(appsDir.mkpath(QStringLiteral(".")));
        for (int i = 1; i <= 40; ++i) {
            const QString num = QStringLiteral("%1").arg(i, 2, 10, QLatin1Char('0'));
            writeDesktopApp(appsDir, QStringLiteral("app-%1.desktop").arg(num),
                            QStringLiteral("App %1").arg(num));
        }

        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", dataDir.absolutePath().toUtf8());
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);
        registerAppsGrid(ctx);

        auto* mode = qobject_cast<AppsMode*>(ctx.registries().mode(QStringLiteral("apps")));
        QVERIFY(mode != nullptr);
        ctx.launcher().enter(QStringLiteral("apps"));
        QCOMPARE(mode->pageCount(), 3);
        QCOMPARE(mode->currentPage(), 0);

        // Molette souris vers le bas (-120) → page 1.
        QCOMPARE(mode->handleWheelAt(0.0, -120.0, false, 1000), true);
        QCOMPARE(mode->currentPage(), 1);

        // Inertie dans le délai de refroidissement (240 ms) → ignorée.
        QCOMPARE(mode->handleWheelAt(0.0, -120.0, false, 1100), false);
        QCOMPARE(mode->currentPage(), 1);

        // Pavé tactile horizontal : accumulation jusqu'au seuil (48 px) → page 2.
        QCOMPARE(mode->handleWheelAt(-20.0, -2.0, true, 1300), false);
        QCOMPARE(mode->handleWheelAt(-20.0, 0.0, true, 1320), false);
        QCOMPARE(mode->handleWheelAt(-10.0, 0.0, true, 1340), true);
        QCOMPARE(mode->currentPage(), 2);

        // Inversion de sens remet l'accumulateur à zéro ; retour page 1 après refroidissement.
        QCOMPARE(mode->handleWheelAt(-30.0, 0.0, true, 1700), false);
        QCOMPARE(mode->handleWheelAt(30.0, 0.0, true, 1720), false);
        QCOMPARE(mode->handleWheelAt(20.0, 0.0, true, 1740), true);
        QCOMPARE(mode->currentPage(), 1);

        // Pause > 180 ms remet l'accumulateur à zéro.
        QCOMPARE(mode->handleWheelAt(40.0, 0.0, true, 2100), false);
        QCOMPARE(mode->handleWheelAt(20.0, 0.0, true, 2350), false);
        QCOMPARE(mode->currentPage(), 1);
        QCOMPARE(mode->handleWheelAt(30.0, 0.0, true, 2370), true);
        QCOMPARE(mode->currentPage(), 0);

        // Une seule page : aucun effet.
        ctx.launcher().setQuery(QStringLiteral("App 01"));
        QCOMPARE(mode->pageCount(), 1);
        QCOMPARE(mode->handleWheelAt(0.0, -120.0, false, 3000), false);
        QCOMPARE(mode->currentPage(), 0);
    }
    void continuousTouchpadGestureTurnsExactlyOnePage() {
        QTemporaryDir tmp;
        const QDir dataDir(tmp.filePath(QStringLiteral("xdg")));
        const QDir appsDir(dataDir.filePath(QStringLiteral("applications")));
        QVERIFY(appsDir.mkpath(QStringLiteral(".")));
        for (int i = 1; i <= 40; ++i) {
            const QString num = QStringLiteral("%1").arg(i, 2, 10, QLatin1Char('0'));
            writeDesktopApp(appsDir, QStringLiteral("app-%1.desktop").arg(num),
                            QStringLiteral("App %1").arg(num));
        }

        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", dataDir.absolutePath().toUtf8());
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);
        registerAppsGrid(ctx);

        auto* mode = qobject_cast<AppsMode*>(ctx.registries().mode(QStringLiteral("apps")));
        QVERIFY(mode != nullptr);
        ctx.launcher().enter(QStringLiteral("apps"));
        QCOMPARE(mode->pageCount(), 3);

        // Un seul balayage de 640 ms, un événement pixel toutes les 16 ms : une seule page.
        for (qint64 t = 1000; t <= 1640; t += 16)
            mode->handleWheelAt(-20.0, 0.0, true, t);
        QCOMPARE(mode->currentPage(), 1);

        // Second geste après un silence : une page de plus.
        for (qint64 t = 2000; t <= 2640; t += 16)
            mode->handleWheelAt(-20.0, 0.0, true, t);
        QCOMPARE(mode->currentPage(), 2);

        // Inversion de sens sans silence : nouveau geste, une seule page en arrière.
        for (qint64 t = 2656; t <= 3296; t += 16)
            mode->handleWheelAt(20.0, 0.0, true, t);
        QCOMPARE(mode->currentPage(), 1);

        // Un tremblement isolé en sens inverse ne relance pas le geste en cours.
        QCOMPARE(mode->handleWheelAt(-2.0, 0.0, true, 3312), false);
        for (qint64 t = 3328; t <= 3600; t += 16)
            mode->handleWheelAt(20.0, 0.0, true, t);
        QCOMPARE(mode->currentPage(), 1);

        // Crans de molette : délai fixe, un flux continu continue de tourner les pages.
        QCOMPARE(mode->handleWheelAt(0.0, -120.0, false, 5000), true);
        QCOMPARE(mode->currentPage(), 2);
        QCOMPARE(mode->handleWheelAt(0.0, 120.0, false, 5100), false);
        QCOMPARE(mode->handleWheelAt(0.0, 120.0, false, 5250), true);
        QCOMPARE(mode->currentPage(), 1);
    }

    void expandedPanelSizeMatchesPythonAndRecomputesGrid() {
        // Parité hello/ui.py:target_size (72 % largeur max 1180, 78 % hauteur max 800, plancher = base).
        const QSize base(760, 480);
        QCOMPARE(AppsMode::expandedPanelSize(base, QSize(1920, 1080)), QSize(1180, 800));
        QCOMPARE(AppsMode::expandedPanelSize(base, QSize(2560, 1440)), QSize(1180, 800));
        QCOMPARE(AppsMode::expandedPanelSize(base, QSize(1440, 900)), QSize(1036, 702));
        QCOMPARE(AppsMode::expandedPanelSize(base, QSize(800, 600)), QSize(760, 480));

        QTemporaryDir tmp;
        const QDir dataDir(tmp.filePath(QStringLiteral("xdg")));
        const QDir appsDir(dataDir.filePath(QStringLiteral("applications")));
        QVERIFY(appsDir.mkpath(QStringLiteral(".")));
        for (int i = 1; i <= 40; ++i) {
            const QString num = QStringLiteral("%1").arg(i, 2, 10, QLatin1Char('0'));
            writeDesktopApp(appsDir, QStringLiteral("app-%1.desktop").arg(num),
                            QStringLiteral("App %1").arg(num));
        }

        ScopedEnv xdgCfg("XDG_CONFIG_HOME", tmp.filePath(QStringLiteral("cfg")).toUtf8());
        ScopedEnv xdgData("XDG_DATA_HOME", tmp.filePath(QStringLiteral("data")).toUtf8());
        ScopedEnv xdgDirs("XDG_DATA_DIRS", dataDir.absolutePath().toUtf8());
        ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");

        ApplicationContext ctx;
        registerDesktop(ctx);
        registerSearch(ctx);
        registerAppsGrid(ctx);

        auto* mode = qobject_cast<AppsMode*>(ctx.registries().mode(QStringLiteral("apps")));
        QVERIFY(mode != nullptr);
        ctx.launcher().enter(QStringLiteral("apps"));
        QCOMPARE(mode->appsPerPage(), 15);
        QCOMPARE(mode->pageCount(), 3);

        // Sur un écran 1920×1080, la fenêtre passe à 1180×800 → 8 × 4 = 32 apps/page (2 pages pour 40 apps).
        mode->setScreenSize(1920, 1080);
        QCOMPARE(mode->targetWidth(), 1180);
        QCOMPARE(mode->targetHeight(), 800);
        QCOMPARE(mode->columns(), 8);
        QCOMPARE(mode->rows(), 4);
        QCOMPARE(mode->appsPerPage(), 32);
        QCOMPARE(mode->pageCount(), 2);
        QCOMPARE(mode->pages().at(0).toList().size(), 32);
        QCOMPARE(mode->pages().at(1).toList().size(), 8);
    }
};

QTEST_MAIN(AppsGridTest)
#include "AppsGridTest.moc"
