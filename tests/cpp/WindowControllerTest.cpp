#include <QGuiApplication>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "core/settings.hpp"
#include "system/window_controller.hpp"

using namespace hello;

// Hors layer-shell (offscreen) : ouverture, fermeture, et fenêtre refermée par le QML lui-même.
class WindowControllerTest : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<Registries> m_registries;
    std::unique_ptr<LauncherModel> m_launcher;
    std::unique_ptr<WindowController> m_controller;
    std::unique_ptr<QQuickWindow> m_window;

private slots:
    void init() {
        QVERIFY(m_dir.isValid());
        m_settings = std::make_unique<Settings>(m_dir.path() + "/settings.json");
        m_registries = std::make_unique<Registries>();
        m_launcher = std::make_unique<LauncherModel>(*m_registries);
        m_controller = std::make_unique<WindowController>(*m_launcher, *m_registries, *m_settings);
        m_window = std::make_unique<QQuickWindow>();
        m_window->resize(720, 400);
        m_controller->attach(m_window.get());
    }

    void cleanup() {
        m_controller.reset();
        m_window.reset();
        m_launcher.reset();
        m_registries.reset();
        m_settings.reset();
    }

    void toggleShowsAndHides() {
        QVERIFY(!m_controller->layerShell());
        QSignalSpy shown(m_controller.get(), &WindowController::shown);
        m_controller->toggle();
        QVERIFY(m_controller->visible());
        QVERIFY(m_window->isVisible());
        QCOMPARE(shown.count(), 1);
        QVERIFY(m_window->flags().testFlag(Qt::Tool));
        QVERIFY(m_window->flags().testFlag(Qt::FramelessWindowHint));
        m_controller->toggle();
        QVERIFY(!m_controller->visible());
        QVERIFY(!m_window->isVisible());
    }

    void requestHideHides() {
        m_controller->show();
        emit m_launcher->requestHide(false);
        QVERIFY(!m_controller->visible());
        emit m_launcher->requestShow();
        QVERIFY(m_controller->visible());
    }

    // L'animation de fermeture du QML joue avant que la fenêtre ne disparaisse ; une réouverture l'annule.
    void hideWaitsForAnimation() {
        QSignalSpy hiding(m_controller.get(), &WindowController::hiding);
        m_controller->setHideDelay(50);
        m_controller->show();
        m_controller->hide(true);
        QVERIFY(!m_controller->visible());
        QCOMPARE(hiding.count(), 1);
        QCOMPARE(hiding.at(0).at(0).toBool(), true);
        QVERIFY(m_window->isVisible());
        QTRY_VERIFY(!m_window->isVisible());

        m_controller->show();
        m_controller->hide();
        m_controller->show();
        QTest::qWait(100);
        QVERIFY(m_controller->visible());
        QVERIFY(m_window->isVisible());
    }

    // Main.qml (tâche 3) ferme la fenêtre lui-même : le contrôleur suit, le processus reste en vie.
    void windowClosedByQmlIsFollowed() {
        QSignalSpy changed(m_controller.get(), &WindowController::visibleChanged);
        m_controller->show();
        m_window->close();
        QVERIFY(!m_controller->visible());
        QCOMPARE(changed.count(), 2);
        m_controller->toggle();
        QVERIFY(m_controller->visible());
        QVERIFY(m_window->isVisible());
    }

    void resumeCheckKeepsModeOnReopen() {
        class DummyMode : public Mode {
        public:
            QString id() const override { return QStringLiteral("dummy"); }
            QString title() const override { return QStringLiteral("Dummy"); }
            QString icon() const override { return {}; }
            QString placeholder() const override { return {}; }
            std::vector<Item> items(const QString&) override { return {}; }
        };
        m_registries->addMode(new DummyMode());
        bool keep = true;
        m_controller->addResumeCheck([&keep] { return keep; });

        m_controller->show();
        m_launcher->enter(QStringLiteral("dummy"));
        m_controller->hide(false, false);
        m_controller->show();
        QCOMPARE(m_launcher->mode(), QStringLiteral("dummy"));

        keep = false;
        m_controller->hide(false, false);
        m_controller->show();
        QCOMPARE(m_launcher->mode(), QStringLiteral("root"));
    }
};

QTEST_MAIN(WindowControllerTest)
#include "WindowControllerTest.moc"
