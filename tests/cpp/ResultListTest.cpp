#include <QDir>
#include <QFile>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>
#include <cmath>
#include <memory>

#include "core/application_context.hpp"
#include "register.hpp"
#include "search/usage.hpp"
#include "style/style_service.hpp"
#include "system/window_controller.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

using namespace hello;

namespace {

QQuickItem* findItem(QQuickItem* root, const QString& name) {
    if (!root) return nullptr;
    if (root->objectName() == name) return root;
    for (QQuickItem* child : root->childItems())
        if (QQuickItem* found = findItem(child, name)) return found;
    return nullptr;
}

double expectedTopY(const QQuickItem* list) {
    return list->property("originY").toDouble() - list->property("topMargin").toDouble();
}

} // namespace

// Vérifie que la liste des résultats démarre et revient toujours tout en haut (en-tête RecentTiles compris).
class ResultListTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        const QDir dataDir(m_tmp.filePath(QStringLiteral("xdg")));
        const QDir appsDir(dataDir.filePath(QStringLiteral("applications")));
        QVERIFY(appsDir.mkpath(QStringLiteral(".")));
        for (int i = 1; i <= 12; ++i) {
            const QString num = QStringLiteral("%1").arg(i, 2, 10, QLatin1Char('0'));
            QFile file(appsDir.filePath(QStringLiteral("app-%1.desktop").arg(num)));
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
            QTextStream(&file) << "[Desktop Entry]\nType=Application\nName=App " << num
                               << "\nExec=/bin/true\n";
        }
        qputenv("XDG_CONFIG_HOME", m_tmp.filePath(QStringLiteral("cfg")).toUtf8());
        qputenv("XDG_DATA_HOME", m_tmp.filePath(QStringLiteral("data")).toUtf8());
        qputenv("XDG_DATA_DIRS", dataDir.absolutePath().toUtf8());
        qputenv("XDG_CURRENT_DESKTOP", "KDE");

        m_ctx = std::make_unique<ApplicationContext>();
        registerAll(*m_ctx);
        connect(&m_ctx->engine(), &QQmlEngine::warnings, this, [this](const QList<QQmlError>& errors) {
            for (const QQmlError& error : errors)
                m_warnings << error.toString();
        });

        // Six applications récentes pour remplir l'en-tête RecentTiles (2 lignes de 3 tuiles).
        auto& usage = m_ctx->service<Usage>();
        for (int i = 1; i <= 6; ++i)
            usage.record(QStringLiteral("app:app-%1.desktop").arg(i, 2, 10, QLatin1Char('0')));

        m_ctx->launcher().refresh();
        QVERIFY(m_ctx->launcher().tileCount() >= 6);

        m_ctx->engine().loadFromModule("Hello", "Main");
        m_window = qobject_cast<QQuickWindow*>(m_ctx->engine().rootObjects().value(0));
        QVERIFY(m_window != nullptr);
    }

    void opensAtTopIncludingRecentTilesHeader() {
        auto& wc = m_ctx->service<WindowController>();
        wc.show();
        QTRY_VERIFY(resultList() != nullptr && resultList()->height() > 0);
        QTest::qWait(50);

        QQuickItem* list = resultList();
        const double topY = expectedTopY(list);
        const double contentY = list->property("contentY").toDouble();
        QVERIFY2(list->property("originY").toDouble() < -50.0,
                 qPrintable(QStringLiteral("originY=%1").arg(list->property("originY").toDouble())));
        QVERIFY2(std::abs(contentY - topY) <= 1.0,
                 qPrintable(QStringLiteral("contentY=%1 expectedTopY=%2").arg(contentY).arg(topY)));
        QVERIFY(list->property("atYBeginning").toBool());
    }

    void returnsToTopAfterScrollingCloseAndReopen() {
        auto& wc = m_ctx->service<WindowController>();
        QQuickItem* list = resultList();
        QVERIFY(list != nullptr);

        // L'utilisateur défile vers le bas puis ferme et rouvre Hello.
        list->setProperty("contentY", 120.0);
        QVERIFY(list->property("contentY").toDouble() > 50.0);

        wc.hide(false, false);
        QTRY_VERIFY(!wc.visible());
        wc.show();
        QTest::qWait(50);

        const double topY = expectedTopY(list);
        const double contentY = list->property("contentY").toDouble();
        QVERIFY2(std::abs(contentY - topY) <= 1.0,
                 qPrintable(QStringLiteral("contentY=%1 expectedTopY=%2").arg(contentY).arg(topY)));
        QVERIFY(list->property("atYBeginning").toBool());
    }

    void returnsToTopAfterQueryClearedAndHeaderReappears() {
        QQuickItem* list = resultList();
        QVERIFY(list != nullptr);

        // Frappe d'une requête (l'en-tête RecentTiles disparaît), défilement, puis effacement.
        m_ctx->launcher().setQuery(QStringLiteral("app"));
        QTRY_COMPARE(m_ctx->launcher().tileCount(), 0);
        list->setProperty("contentY", 80.0);

        m_ctx->launcher().setQuery(QString());
        QTRY_VERIFY(m_ctx->launcher().tileCount() >= 6);
        QTest::qWait(50);

        const double topY = expectedTopY(list);
        const double contentY = list->property("contentY").toDouble();
        QVERIFY2(std::abs(contentY - topY) <= 1.0,
                 qPrintable(QStringLiteral("contentY=%1 expectedTopY=%2").arg(contentY).arg(topY)));
        QVERIFY(list->property("atYBeginning").toBool());
    }

    // Frappe : la liste est refaite, le surlignage se pose sur la nouvelle ligne choisie sans glisser depuis
    // l'ancienne (sinon l'animation « repart » à chaque lettre).
    void typingPlacesHighlightWithoutGliding() {
        auto& wc = m_ctx->service<WindowController>();
        if (!wc.visible()) wc.show();
        QTRY_VERIFY(resultList() != nullptr && resultList()->height() > 0);
        QQuickItem* list = resultList();

        m_ctx->launcher().setQuery(QStringLiteral("app"));
        QTRY_COMPARE(m_ctx->launcher().tileCount(), 0);
        m_ctx->launcher().select(5);
        QTest::qWait(600); // le surlignage a fini de glisser jusqu'à la sixième ligne

        auto* highlight = list->property("highlightItem").value<QQuickItem*>();
        QVERIFY(highlight != nullptr);
        QVERIFY(highlight->y() > 3 * highlight->height());

        m_ctx->launcher().setQuery(QStringLiteral("app 0"));
        for (int frame = 0; frame < 8; ++frame) {
            QTest::qWait(16);
            auto* current = list->property("currentItem").value<QQuickItem*>();
            QVERIFY(current != nullptr);
            highlight = list->property("highlightItem").value<QQuickItem*>();
            QVERIFY2(std::abs(highlight->y() - current->y()) <= 1.0,
                     qPrintable(QStringLiteral("image %1 : surlignage y=%2, ligne y=%3")
                                    .arg(frame)
                                    .arg(highlight->y())
                                    .arg(current->y())));
        }
    }

    // Flèches : le surlignage glisse toujours d'une ligne à l'autre (le saut ne vaut qu'après une liste
    // refaite).
    void arrowNavigationStillGlides() {
        QQuickItem* list = resultList();
        QVERIFY(list != nullptr);
        QTest::qWait(100);
        m_ctx->launcher().select(4);
        QTest::qWait(16);
        auto* current = list->property("currentItem").value<QQuickItem*>();
        auto* highlight = list->property("highlightItem").value<QQuickItem*>();
        QVERIFY(current != nullptr && highlight != nullptr);
        QVERIFY2(highlight->y() < current->y() - 1.0,
                 qPrintable(QStringLiteral("surlignage y=%1 déjà sur la ligne y=%2 : pas de glissement")
                                .arg(highlight->y())
                                .arg(current->y())));
        QTRY_VERIFY(std::abs(highlight->y() - current->y()) <= 1.0);
    }

    // Flou KWin : carte translucide et ombre découpée (masque MultiEffect), rendues sans avertissement QML.
    // Frappe : le curseur glisse jusqu'après la nouvelle lettre au lieu d'y sauter.
    void cursorGlidesWhileTyping() {
        auto& wc = m_ctx->service<WindowController>();
        if (!wc.visible()) wc.show();
        QQuickItem* cursor = nullptr;
        QTRY_VERIFY((cursor = findItem(m_window->contentItem(), QStringLiteral("smoothCursor"))) != nullptr);
        QQuickItem* input = cursor->parentItem();
        QVERIFY(input != nullptr);
        input->setProperty("text", QStringLiteral("a"));
        input->setProperty("cursorPosition", 1);
        QTest::qWait(400);
        const auto shown = [cursor] { return cursor->property("shownX").toDouble(); };
        const double before = shown();

        input->setProperty("text", QStringLiteral("app"));
        input->setProperty("cursorPosition", 3);
        const double target = input->property("cursorRectangle").toRectF().x();
        QVERIFY(target > before + 10);
        QTest::qWait(16);
        QVERIFY2(
            shown() < target - 1.0,
            qPrintable(QStringLiteral("curseur x=%1 déjà sur %2 : il a sauté").arg(shown()).arg(target)));
        QTRY_VERIFY(std::abs(shown() - target) <= 1.0);
        input->setProperty("text", QString());
    }

    void blurredCardRendersWithoutWarnings() {
        auto& style = m_ctx->service<StyleService>();
        style.setBlurBehind(true);
        auto& wc = m_ctx->service<WindowController>();
        if (!wc.visible()) wc.show();
        m_ctx->launcher().setQuery(QStringLiteral("app"));
        QTest::qWait(200);
        QVERIFY(m_window->grabWindow().width() > 0);
        style.setBlurBehind(false);
        QTest::qWait(50);
    }

    void cleanupTestCase() {
        m_ctx.reset();
        QCOMPARE(m_warnings, QStringList());
    }

private:
    QQuickItem* resultList() const {
        return findItem(m_window ? m_window->contentItem() : nullptr, QStringLiteral("resultList"));
    }

    QTemporaryDir m_tmp;
    std::unique_ptr<ApplicationContext> m_ctx;
    QQuickWindow* m_window = nullptr;
    QStringList m_warnings;
};

QTEST_MAIN(ResultListTest)
#include "ResultListTest.moc"
