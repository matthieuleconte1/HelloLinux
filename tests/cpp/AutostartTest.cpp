#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "system/autostart.hpp"

using hello::Autostart;

class AutostartTest : public QObject {
    Q_OBJECT

private slots:
    void togglesDesktopFile() {
        QTemporaryDir dir;
        const QString path = dir.path() + "/autostart/" APP_ID ".desktop";
        Autostart autostart(path, "/home/u/.local/bin/hello");
        QVERIFY(!autostart.enabled());
        QVERIFY(autostart.toggle());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(file.readAll()),
                 QStringLiteral("[Desktop Entry]\nType=Application\nName=Hello\nComment=Lanceur\n"
                                "Exec=/home/u/.local/bin/hello --background\nIcon=" APP_ID "\n"
                                "X-GNOME-Autostart-enabled=true\nNoDisplay=true\n"));
        QVERIFY(!autostart.toggle());
        QVERIFY(!QFile::exists(path));
    }

    void defaultPathFollowsXdgConfigHome() {
        QTemporaryDir dir;
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        QCOMPARE(Autostart::defaultPath(), dir.path() + "/autostart/" APP_ID ".desktop");
    }
};

QTEST_GUILESS_MAIN(AutostartTest)
#include "AutostartTest.moc"
