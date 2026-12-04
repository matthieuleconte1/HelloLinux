#include <QDir>
#include <QFile>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>
#include <QWheelEvent>
#include <memory>

#include "core/application_context.hpp"
#include "features/grid/apps_mode.hpp"
#include "register.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

using namespace hello;

namespace {

// Plus long que WHEEL_RESET_MS et WHEEL_COOLDOWN_MS : sépare deux gestes.
constexpr int GESTURE_PAUSE_MS = 300;

QQuickItem* findItem(QQuickItem* root, const QString& name) {
    if (root->objectName() == name) return root;
    for (QQuickItem* child : root->childItems())
        if (QQuickItem* found = findItem(child, name)) return found;
    return nullptr;
}

} // namespace

// Vue QML de la grille, chargée dans la vraie fenêtre : les événements suivent le chemin de Qt Quick.
class AppGridTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        const QDir dataDir(m_tmp.filePath(QStringLiteral("xdg")));
        const QDir appsDir(dataDir.filePath(QStringLiteral("applications")));
        QVERIFY(appsDir.mkpath(QStringLiteral(".")));
        for (int i = 1; i <= 40; ++i) {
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
        m_ctx->launcher().refresh();
        m_ctx->engine().loadFromModule("Hello", "Main");
        m_window = qobject_cast<QQuickWindow*>(m_ctx->engine().rootObjects().value(0));
        QVERIFY(m_window != nullptr);
        m_window->show();
        m_window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_window));

        m_mode = qobject_cast<AppsMode*>(m_ctx->registries().mode(QStringLiteral("apps")));
        QVERIFY(m_mode != nullptr);
    }

    void init() {
        m_ctx->launcher().resetToRoot();
        m_ctx->launcher().enter(QStringLiteral("apps"));
        QCOMPARE(m_mode->pageCount(), 3);
        QTRY_VERIFY(pager() != nullptr && pager()->height() > 0);
        QTest::qWait(GESTURE_PAUSE_MS);
        QCOMPARE(m_mode->currentPage(), 0);
    }

    void horizontalWheelEventsTurnPages() {
        // Pavé tactile : balayage horizontal pur (seuil de 48 px atteint au second événement).
        sendWheel(QPoint(-40, 0), QPoint(-40, 0));
        QCOMPARE(m_mode->currentPage(), 0);
        sendWheel(QPoint(-40, 0), QPoint(-40, 0));
        QCOMPARE(m_mode->currentPage(), 1);

        // Molette inclinée : angleDelta horizontal seul.
        QTest::qWait(GESTURE_PAUSE_MS);
        sendWheel({}, QPoint(-120, 0));
        QCOMPARE(m_mode->currentPage(), 2);
    }

    void verticalWheelStillTurnsPagesAndDiagonalCountsOnce() {
        // Compté deux fois (80 + 80), l'événement diagonal dépasserait le seuil de 120.
        sendWheel({}, QPoint(-80, -80));
        QCOMPARE(m_mode->currentPage(), 0);

        QTest::qWait(GESTURE_PAUSE_MS);
        sendWheel({}, QPoint(0, -120));
        QCOMPARE(m_mode->currentPage(), 1);
    }

    void shiftAndAltArrowsMoveSelectionLikePython() {
        QTest::keyClick(m_window, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(m_ctx->launcher().selected(), 1);
        QTest::keyClick(m_window, Qt::Key_Right, Qt::AltModifier);
        QCOMPARE(m_ctx->launcher().selected(), 2);
        QTest::keyClick(m_window, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(m_ctx->launcher().selected(), 1);
        QTest::keyClick(m_window, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(m_mode->currentPage(), 1);
    }

    void dragAndReleaseTurnsPage() {
        const QPoint start = pagerCenter() + QPoint(200, 0);
        QTest::mousePress(m_window, Qt::LeftButton, {}, start);
        for (int dx = 40; dx <= 480; dx += 40)
            QTest::mouseMove(m_window, start - QPoint(dx, 0), 10);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, start - QPoint(480, 0), 10);
        QTRY_COMPARE(m_mode->currentPage(), 1);
    }

    void panelExpandsInAppsModeAndRestoresOnBack() {
        QQuickItem* panel = findItem(m_window->contentItem(), QStringLiteral("panel"));
        QVERIFY(panel != nullptr);

        m_ctx->launcher().resetToRoot();
        const qreal rootWidth = panel->width();
        QVERIFY(rootWidth > 0 && rootWidth < 1180);

        m_mode->setScreenSize(1920, 1080);
        m_ctx->launcher().enter(QStringLiteral("apps"));
        QCOMPARE(m_mode->appsPerPage(), 32);
        QCOMPARE(m_mode->pageCount(), 2);
        QTRY_COMPARE(panel->width(), 1180.0);

        m_ctx->launcher().resetToRoot();
        QTRY_COMPARE(panel->width(), rootWidth);
        m_mode->setScreenSize(0, 0);
    }

    void cleanupTestCase() {
        m_ctx.reset();
        QCOMPARE(m_warnings, QStringList());
    }

private:
    QQuickItem* pager() const { return findItem(m_window->contentItem(), QStringLiteral("appsPager")); }

    QPoint pagerCenter() const {
        QQuickItem* item = pager();
        return item->mapToScene({item->width() / 2, item->height() / 2}).toPoint();
    }

    void sendWheel(const QPoint& pixelDelta, const QPoint& angleDelta) {
        const QPointF pos = pagerCenter();
        QWheelEvent event(pos, m_window->mapToGlobal(pos), pixelDelta, angleDelta, Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(m_window, &event);
    }

    QTemporaryDir m_tmp;
    std::unique_ptr<ApplicationContext> m_ctx;
    QQuickWindow* m_window = nullptr;
    AppsMode* m_mode = nullptr;
    QStringList m_warnings;
};

QTEST_MAIN(AppGridTest)
#include "AppGridTest.moc"
