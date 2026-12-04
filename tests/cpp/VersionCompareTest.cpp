#include <QTest>

#include "system/updater.hpp"

using hello::Updater;

class VersionCompareTest : public QObject {
    Q_OBJECT

private slots:
    void ordersPrereleases() {
        QCOMPARE(Updater::compare(u"2.0.0", u"2.0.0-alpha.2"), 1);
        QCOMPARE(Updater::compare(u"2.0.0-alpha.2", u"2.0.0-alpha.1"), 1);
        QCOMPARE(Updater::compare(u"2.0.0-alpha.1", u"1.9"), 1);
        QCOMPARE(Updater::compare(u"1.9", u"2.0.0"), -1);
        QCOMPARE(Updater::compare(u"2.0.0-alpha.1", u"2.0.0"), -1);
    }

    void ordersBetas() {
        QCOMPARE(Updater::compare(u"3.0.0-beta.2", u"3.0.0-beta.1"), 1);
        QCOMPARE(Updater::compare(u"3.0.0-beta.1", u"3.0.0-beta.2"), -1);
        QCOMPARE(Updater::compare(u"3.0.0-beta.1", u"3.0.0-beta.1"), 0);
        QCOMPARE(Updater::compare(u"3.0.0-beta.1", u"2.1.4"), 1);
        QCOMPARE(Updater::compare(u"3.0.0", u"3.0.0-beta.9"), 1);
    }

    void equalWithMissingZeros() {
        QCOMPARE(Updater::compare(u"2.1", u"2.1.0"), 0);
        QCOMPARE(Updater::compare(u"2.1.4", u"2.1.4"), 0);
    }

    void numericAndTextualSuffixes() {
        QCOMPARE(Updater::compare(u"1.0.0-beta.10", u"1.0.0-beta.9"), 1);
        QCOMPARE(Updater::compare(u"1.0.0-beta", u"1.0.0-alpha"), 1);
        QCOMPARE(Updater::compare(u"1.0.0-alpha.1", u"1.0.0-alpha"), 1);
    }

    void oddTagsDoNotCrash() {
        QCOMPARE(Updater::compare(u"v", u"v"), 0);
        QCOMPARE(Updater::compare(u"-beta", u"-beta"), 0);
        QCOMPARE(Updater::compare(u"", u"1.0"), -1);
        QCOMPARE(Updater::compare(u"-beta", u""), -1);
        QCOMPARE(Updater::compare(u"v", u"0"), 0);
    }
};

QTEST_GUILESS_MAIN(VersionCompareTest)
#include "VersionCompareTest.moc"
