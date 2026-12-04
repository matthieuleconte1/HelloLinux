#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "style/desktop_motion.hpp"

using namespace hello;

class DesktopMotionTest : public QObject {
    Q_OBJECT

    static void write(const QString& path, const QByteArray& content) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(content);
    }

private slots:
    void withoutFileFactorIsOne() {
        QTemporaryDir dir;
        DesktopMotion desktop(dir.filePath("kdeglobals"));
        QCOMPARE(desktop.factor(), 1.0);
    }

    void readsKdeAnimationDurationFactor() {
        QTemporaryDir dir;
        const QString path = dir.filePath("kdeglobals");
        write(path,
              "[General]\nColorScheme=Breeze\n\n[KDE]\nAnimationDurationFactor=0.5\nLookAndFeelPackage=x\n");
        DesktopMotion desktop(path);
        QCOMPARE(desktop.factor(), 0.5);
    }

    void zeroDisablesAnimations() {
        QTemporaryDir dir;
        const QString path = dir.filePath("kdeglobals");
        write(path, "[KDE]\nAnimationDurationFactor=0\n");
        DesktopMotion desktop(path);
        QCOMPARE(desktop.factor(), 0.0);
    }

    void invalidValuesFallBackToOne() {
        QTemporaryDir dir;
        const QString path = dir.filePath("kdeglobals");
        write(path, "[KDE]\nAnimationDurationFactor=abc\n");
        QCOMPARE(DesktopMotion(path).factor(), 1.0);
        write(path, "[KDE]\nAnimationDurationFactor=-2\n");
        QCOMPARE(DesktopMotion(path).factor(), 1.0);
        write(path, "[KDE]\nAnimationDurationFactor=inf\n");
        QCOMPARE(DesktopMotion(path).factor(), 1.0);
        write(path, "[KDE]\nAnimationDurationFactor=nan\n");
        QCOMPARE(DesktopMotion(path).factor(), 1.0);
    }

    void reloadNotifiesOnChange() {
        QTemporaryDir dir;
        const QString path = dir.filePath("kdeglobals");
        write(path, "[KDE]\nAnimationDurationFactor=1\n");
        DesktopMotion desktop(path);
        QSignalSpy spy(&desktop, &DesktopMotion::changed);
        write(path, "[KDE]\nAnimationDurationFactor=0\n");
        desktop.reload();
        QCOMPARE(desktop.factor(), 0.0);
        QCOMPARE(spy.count(), 1);
        desktop.reload();
        QCOMPARE(spy.count(), 1);
    }
};

QTEST_MAIN(DesktopMotionTest)
#include "DesktopMotionTest.moc"
