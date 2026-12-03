#include <QTest>

#include "search/fuzzy.hpp"

using namespace hello::fuzzy;

class FuzzyTest : public QObject {
    Q_OBJECT

private slots:
    void foldMatchesPython() {
        QCOMPARE(fold(u"Éditeur"), QStringLiteral("editeur"));
        QCOMPARE(fold(u"ÉDIT"), QStringLiteral("edit"));
        QCOMPARE(fold(u"Éditeur Été"), QStringLiteral("editeur ete"));
        QCOMPARE(fold(u"straße"), QStringLiteral("strasse"));
        QCOMPARE(fold(u"STRAẞE"), QStringLiteral("strasse"));
        QCOMPARE(fold(u""), QString());
    }

    void scoreMatchesPythonExactValues() {
        // Valeurs générées par hello/fuzzy.py:score
        QCOMPARE(score(u"", u"firefox"), std::optional<int>{0});
        QCOMPARE(score(u"firefox", u"firefox"), std::optional<int>{1000});
        QCOMPARE(score(u"fir", u"firefox"), std::optional<int>{896});
        QCOMPARE(score(u"code", u"visual studio code"), std::optional<int>{782});
        QCOMPARE(score(u"vsc", u"visual studio code"), std::optional<int>{750});
        QCOMPARE(score(u"ox", u"firefox"), std::optional<int>{593});
        QCOMPARE(score(u"fox", u"firefox"), std::optional<int>{593});
        QCOMPARE(score(u"fx", u"firefox"), std::nullopt);
        QCOMPARE(score(u"zz", u"firefox"), std::nullopt);
        QCOMPARE(score(u"vsd", u"visual studio code"), std::optional<int>{292});
        QCOMPARE(score(u"ffx", u"firefox"), std::optional<int>{296});
    }

    void scoreSplitsOnHyphenUnderscoreDot() {
        // Mots séparés par '-', '_', '.'
        QCOMPARE(score(u"edit", u"gnome-text-editor"), std::optional<int>{800 - 17});
        QCOMPARE(score(u"gte", u"gnome-text-editor"), std::optional<int>{750});
        QCOMPARE(score(u"bar", u"foo_bar.baz"), std::optional<int>{800 - 11});
        QCOMPARE(score(u"fbb", u"foo_bar.baz"), std::optional<int>{750});
    }

    void scoreCapsLengthPenaltyAt50() {
        const QString longTarget = QStringLiteral("abc") + QString(100, u'x');
        QCOMPARE(score(u"abc", longTarget), std::optional<int>{850});
        const QString longWordTarget = QString(60, u'x') + QStringLiteral(" abc");
        QCOMPARE(score(u"abc", longWordTarget), std::optional<int>{750});
        const QString longSubTarget = QString(60, u'x') + QStringLiteral("abc");
        QCOMPARE(score(u"abc", longSubTarget), std::optional<int>{550});
    }

    void wordsMatchWorks() {
        QVERIFY(wordsMatch(u"vis co", u"visual studio code"));
        QVERIFY(wordsMatch(u"pre pap", u"historique du presse papiers"));
        QVERIFY(!wordsMatch(u"pre xyz", u"presse papiers"));
        QVERIFY(wordsMatch(u"", u"anything"));
        QVERIFY(wordsMatch(u"   ", u"anything"));
    }
};

QTEST_GUILESS_MAIN(FuzzyTest)
#include "FuzzyTest.moc"
