#include <QTemporaryDir>
#include <QTest>

#include "core/application_context.hpp"
#include "features/panel/plasma_panel.hpp"

using namespace hello;

namespace {

QString panelSubtitle(const Registries& registries) {
    for (const Command& cmd : registries.commands())
        if (cmd.id == QStringLiteral("cmd.panel")) return cmd.subtitle;
    return {};
}

struct Harness {
    QTemporaryDir tmp;
    ApplicationContext ctx{tmp.filePath(QStringLiteral("settings.json"))};
    PlasmaPanelService service{ctx.launcher()};

    // `reply` : ce que plasmashell répond (nullopt = pas de réponse).
    explicit Harness(std::optional<QString> reply) {
        service.setScriptRunner([reply = std::move(reply)](const QString&) { return reply; });
        registerPlasmaPanelCommands(ctx.registries(), ctx.launcher(), service);
    }

    QString subtitle() { return panelSubtitle(ctx.registries()); }
};

} // namespace

class PlasmaPanelTest : public QObject {
    Q_OBJECT

private slots:
    void subtitleBeforeAnyReplyHasNoQuestionMark() {
        Harness h(QStringLiteral("autohide"));
        QVERIFY(!h.subtitle().contains(u'?'));
        QCOMPARE(h.subtitle(), QStringLiteral("Visibilité du panneau Plasma"));
    }

    void subtitleShowsTheVisibilityOnceRead() {
        Harness h(QStringLiteral("autohide\n"));
        // Lecture au démarrage : rien n'est lu avant le retour à la boucle d'événements.
        QCOMPARE(h.subtitle(), QStringLiteral("Visibilité du panneau Plasma"));
        QTRY_COMPARE(h.subtitle(), QStringLiteral("Visibilité : Masquage automatique"));
    }

    void silentOrUnknownReplyKeepsTheNeutralSubtitle_data() {
        QTest::addColumn<bool>("answers");
        QTest::addColumn<QString>("reply");
        QTest::newRow("pas de réponse") << false << QString();
        QTest::newRow("aucun panneau") << true << QString();
        QTest::newRow("mode inconnu") << true << QStringLiteral("nouveaumode");
    }

    void silentOrUnknownReplyKeepsTheNeutralSubtitle() {
        QFETCH(bool, answers);
        QFETCH(QString, reply);
        Harness h(answers ? std::optional(reply) : std::nullopt);
        QCoreApplication::processEvents();
        QCOMPARE(h.subtitle(), QStringLiteral("Visibilité du panneau Plasma"));
    }

    void applyingAModeUpdatesTheSubtitle() {
        Harness h(QString{});
        QVERIFY(h.service.applyMode(QStringLiteral("dodgewindows"), QStringLiteral("Esquiver les fenêtres")));
        QCOMPARE(h.subtitle(), QStringLiteral("Visibilité : Esquiver les fenêtres"));
    }

    void lateStartupReplyDoesNotOverwriteAnAppliedMode() {
        Harness h(QStringLiteral("none"));
        QVERIFY(h.service.applyMode(QStringLiteral("autohide"), QStringLiteral("Masquage automatique")));
        QCoreApplication::processEvents();
        QCOMPARE(h.subtitle(), QStringLiteral("Visibilité : Masquage automatique"));
    }
};

QTEST_GUILESS_MAIN(PlasmaPanelTest)
#include "PlasmaPanelTest.moc"
