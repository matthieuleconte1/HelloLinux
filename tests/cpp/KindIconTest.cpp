#include <QFile>
#include <QSet>
#include <QTest>

#include "core/item_model.hpp"
#include "core/kind_icons.hpp"

using namespace hello;

namespace {

constexpr auto ALL_KINDS = std::to_array<ItemKind>({
    ItemKind::App,
    ItemKind::Text,
    ItemKind::Link,
    ItemKind::Image,
    ItemKind::File,
    ItemKind::Folder,
    ItemKind::Terminal,
    ItemKind::Process,
    ItemKind::Port,
    ItemKind::Color,
    ItemKind::Emoji,
    ItemKind::Agent,
    ItemKind::Command,
    ItemKind::Setting,
    ItemKind::Custom,
});

} // namespace

class KindIconTest : public QObject {
    Q_OBJECT

private slots:
    void everyKindHasAnEmbeddedSvg() {
        QCOMPARE(static_cast<int>(ALL_KINDS.back()) + 1, static_cast<int>(ALL_KINDS.size()));
        for (ItemKind kind : ALL_KINDS) {
            const QString name = kindIcon(kind);
            QVERIFY2(!name.isEmpty(), qPrintable(QString::number(static_cast<int>(kind))));
            const QString path = QStringLiteral(":/data/icons/%1.svg").arg(name);
            QVERIFY2(QFile::exists(path), qPrintable(path));
        }
    }

    void distinctIconsForDistinctKinds() {
        QSet<QString> seen;
        for (ItemKind kind : ALL_KINDS)
            if (kind != ItemKind::Custom) seen.insert(kindIcon(kind));
        QCOMPARE(seen.size(), static_cast<int>(ALL_KINDS.size()) - 1);
    }

    void labels_data() {
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("label");
        QTest::addColumn<QString>("title");
        const auto row = [](ItemKind k, const char* label, const char* title) {
            QTest::newRow(label) << static_cast<int>(k) << QString::fromUtf8(label)
                                 << QString::fromUtf8(title);
        };
        row(ItemKind::App, "app", "Application");
        row(ItemKind::Command, "commande", "Commande");
        row(ItemKind::Folder, "dossier", "Dossier");
        row(ItemKind::File, "fichier", "Fichier");
        row(ItemKind::Link, "lien", "Lien");
        row(ItemKind::Terminal, "terminal", "Terminal");
        row(ItemKind::Process, "processus", "Processus");
        row(ItemKind::Port, "port", "Port");
        row(ItemKind::Color, "couleur", "Couleur");
        row(ItemKind::Emoji, "emoji", "Emoji");
        row(ItemKind::Agent, "IA", "IA");
        row(ItemKind::Setting, "réglage", "Réglage");
        row(ItemKind::Text, "texte", "Texte");
        row(ItemKind::Image, "image", "Image");
    }

    void labels() {
        QFETCH(int, kind);
        QFETCH(QString, label);
        QFETCH(QString, title);
        QCOMPARE(kindLabel(static_cast<ItemKind>(kind)), label);
        QCOMPARE(kindTitle(static_cast<ItemKind>(kind)), title);
    }

    void customLooksLikeACommand() {
        QCOMPARE(kindLabel(ItemKind::Custom), QStringLiteral("commande"));
        QVERIFY(!kindTitle(ItemKind::Custom).isEmpty());
    }

    void glyphUsesKindExceptForCommands() {
        Item folder;
        folder.kind = ItemKind::Folder;
        folder.icon = Icon::symbol(QStringLiteral("hello-refresh-symbolic"));
        QCOMPARE(rowGlyph(folder), QStringLiteral("hello-folder-symbolic"));

        Item command;
        command.kind = ItemKind::Command;
        command.icon = Icon::symbol(QStringLiteral("hello-refresh-symbolic"));
        QCOMPARE(rowGlyph(command), QStringLiteral("hello-refresh-symbolic"));
        command.kind = ItemKind::Setting;
        QCOMPARE(rowGlyph(command), QStringLiteral("hello-refresh-symbolic"));

        Item themed;
        themed.kind = ItemKind::Command;
        themed.icon = Icon::theme(QStringLiteral("firefox"));
        QCOMPARE(rowGlyph(themed), QStringLiteral("hello-command-symbolic"));

        Item bare;
        bare.kind = ItemKind::Command;
        bare.icon = Icon::symbol(QString());
        QCOMPARE(rowGlyph(bare), QStringLiteral("hello-command-symbolic"));
    }

    void itemModelExposesKind() {
        Item item;
        item.id = QStringLiteral("x");
        item.title = QStringLiteral("Dossier perso");
        item.kind = ItemKind::Folder;
        ItemModel model;
        model.setItems({item});
        const QHash<int, QByteArray> roles = model.roleNames();
        const auto value = [&](const QByteArray& role) {
            return model.data(model.index(0), roles.key(role)).toString();
        };
        QCOMPARE(value("kindIcon"), kindIcon(ItemKind::Folder));
        QCOMPARE(value("kindLabel"), QStringLiteral("dossier"));
        QCOMPARE(value("kindTitle"), QStringLiteral("Dossier"));
        QCOMPARE(value("glyph"), QStringLiteral("hello-folder-symbolic"));
    }
};

QTEST_GUILESS_MAIN(KindIconTest)
#include "KindIconTest.moc"
