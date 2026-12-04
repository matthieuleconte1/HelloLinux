#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QQmlComponent>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <memory>

#include "core/application_context.hpp"
#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "core/settings.hpp"
#include "features/clipboard/clipboard_mode.hpp"
#include "features/clipboard/clipboard_store.hpp"
#include "features/clipboard/data_control.hpp"
#include "register.hpp"
#include "style/style_service.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

using namespace hello;

namespace {

constexpr double DAY = 86400.0;
constexpr double BASE_NOW = 1764001000.0;

QByteArray makeFakePng(quint32 width, quint32 height) {
    QByteArray data;
    data.append("\x89PNG\r\n\x1a\n", 8);
    data.append(QByteArray(8, '\0'));
    QByteArray dims(8, '\0');
    qToBigEndian(width, dims.data());
    qToBigEndian(height, dims.data() + 4);
    data.append(dims);
    data.append("REST");
    return data;
}

} // namespace

class ClipboardStoreTest : public QObject {
    Q_OBJECT

private slots:
    void entryPropertiesMatchPython() {
        ClipEntry colorEntry;
        colorEntry.id = QStringLiteral("1");
        colorEntry.kind = ClipEntry::Kind::Text;
        colorEntry.text = QStringLiteral("\n  #FF0000 \n");
        QCOMPARE(colorEntry.title(), QStringLiteral("#FF0000"));
        const auto rgb = colorEntry.hexColor();
        QVERIFY(rgb.has_value());
        QCOMPARE((*rgb)[0], 1.0);
        QCOMPARE((*rgb)[1], 0.0);
        QCOMPARE((*rgb)[2], 0.0);
        QCOMPARE(colorEntry.hexColorString(), QStringLiteral("#FF0000"));
        QCOMPARE(colorEntry.itemKind(), ItemKind::Color);

        ClipEntry linkEntry;
        linkEntry.kind = ClipEntry::Kind::Text;
        linkEntry.text = QStringLiteral("https://kde.org");
        QVERIFY(linkEntry.isLink());
        QCOMPARE(linkEntry.itemKind(), ItemKind::Link);
        QCOMPARE(linkEntry.detail(), QStringLiteral("15 caractères · 1 ligne"));

        ClipEntry multiLine;
        multiLine.kind = ClipEntry::Kind::Text;
        multiLine.text = QStringLiteral("int x = 1;\nint y = 2;");
        QVERIFY(multiLine.looksLikeCode());
        QCOMPARE(multiLine.detail(), QStringLiteral("21 caractères · 2 lignes"));
        QCOMPARE(multiLine.itemKind(), ItemKind::Text);

        ClipEntry oneFile;
        oneFile.kind = ClipEntry::Kind::Files;
        oneFile.files = {QStringLiteral("/tmp/rapport.pdf")};
        QCOMPARE(oneFile.title(), QStringLiteral("rapport.pdf"));
        QCOMPARE(oneFile.detail(), QStringLiteral("1 élément(s)"));
        QCOMPARE(oneFile.itemKind(), ItemKind::File);

        ClipEntry manyFiles;
        manyFiles.kind = ClipEntry::Kind::Files;
        manyFiles.files = {QStringLiteral("/tmp/a.txt"), QStringLiteral("/tmp/b.txt")};
        QCOMPARE(manyFiles.title(), QStringLiteral("2 fichiers"));
        QCOMPARE(manyFiles.detail(), QStringLiteral("2 élément(s)"));

        ClipEntry img;
        img.kind = ClipEntry::Kind::Image;
        img.image = QStringLiteral("abc.png");
        img.size = QStringLiteral("640×480");
        QCOMPARE(img.title(), QStringLiteral("Image 640×480"));
        QCOMPARE(img.detail(), QStringLiteral("Image PNG · 640×480 px"));
        QCOMPARE(img.itemKind(), ItemKind::Image);
    }

    void readsPython21Fixture() {
        QTemporaryDir dir;
        const QString fixtureSrc = QStringLiteral(HELLO_TEST_DATA_DIR "/clipboard.json");
        const QString indexPath = dir.filePath(QStringLiteral("clipboard.json"));
        QVERIFY(QFile::copy(fixtureSrc, indexPath));

        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        ClipboardStore store(indexPath, dir.filePath(QStringLiteral("clipboard")), settings,
                             [&now] { return now; });

        QCOMPARE(store.entries().size(), std::size_t{4});
        QCOMPARE(store.entries()[0].id, QStringLiteral("11111111-1111-4111-8111-111111111111"));
        QVERIFY(store.entries()[0].isLink());
        QVERIFY(store.entries()[0].pinned);
        QCOMPARE(store.entries()[0].source, QStringLiteral("Firefox"));
        QCOMPARE(store.entries()[0].extra.value(QStringLiteral("customMeta")).toString(),
                 QStringLiteral("preserved"));

        QCOMPARE(store.entries()[1].title(), QStringLiteral("#FF8000"));
        QCOMPARE(store.entries()[1].itemKind(), ItemKind::Color);

        QCOMPARE(store.entries()[2].kind, ClipEntry::Kind::Image);
        QCOMPARE(store.entries()[2].size, QStringLiteral("320×240"));
        QCOMPARE(store.entries()[2].itemKind(), ItemKind::Image);

        QCOMPARE(store.entries()[3].kind, ClipEntry::Kind::Files);
        QCOMPARE(store.entries()[3].files.size(), std::size_t{2});
        QCOMPARE(store.entries()[3].title(), QStringLiteral("2 fichiers"));
    }

    void deduplicatesAndPreservesPinned() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        ClipboardStore store(dir.filePath(QStringLiteral("clipboard.json")),
                             dir.filePath(QStringLiteral("clipboard")), settings, [&now] { return now; });

        const auto id1 = store.addText(QStringLiteral("Bonjour"));
        QVERIFY(id1.has_value());
        QVERIFY(store.setPinned(*id1, true));

        now += 10.0;
        QVERIFY(store.addText(QStringLiteral("Autre")).has_value());
        QCOMPARE(store.entries().size(), std::size_t{2});
        QCOMPARE(store.entries()[0].text, QStringLiteral("Autre"));

        now += 10.0;
        const auto idDup = store.addText(QStringLiteral("Bonjour"));
        QVERIFY(idDup.has_value());
        QCOMPARE(store.entries().size(), std::size_t{2});
        QCOMPARE(store.entries()[0].text, QStringLiteral("Bonjour"));
        QVERIFY(store.entries()[0].pinned);
        QCOMPARE(store.entries()[0].date, BASE_NOW + 20.0);

        // Texte vide ou espaces uniquement ignoré.
        QVERIFY(!store.addText(QStringLiteral("   \n\t ")).has_value());
        QCOMPARE(store.entries().size(), std::size_t{2});
    }

    void limitAndRetentionPreservePinned() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        settings.setValue(QStringLiteral("clipboardLimit"), 3);
        settings.setValue(QStringLiteral("clipboardRetentionDays"), 7);

        double now = BASE_NOW - 10.0 * DAY;
        ClipboardStore store(dir.filePath(QStringLiteral("clipboard.json")),
                             dir.filePath(QStringLiteral("clipboard")), settings, [&now] { return now; });

        // Deux entrées anciennes (10 jours) : une épinglée, une non épinglée.
        const auto oldPinned = store.addText(QStringLiteral("Ancien épinglé"));
        QVERIFY(oldPinned.has_value());
        QVERIFY(store.setPinned(*oldPinned, true));

        now += 1.0;
        QVERIFY(store.addText(QStringLiteral("Ancien jetable")).has_value());

        // Avance de 10 jours : la rétention supprime l'ancien non épinglé mais garde l'épinglé.
        now = BASE_NOW;
        store.prune();
        QCOMPARE(store.entries().size(), std::size_t{1});
        QCOMPARE(store.entries()[0].text, QStringLiteral("Ancien épinglé"));

        // On ajoute 3 nouvelles entrées : limite = 3, mais l'ancien épinglé reste conservé et
        // la plus vieille entrée NON épinglée est évincée.
        now += 1.0;
        QVERIFY(store.addText(QStringLiteral("Récent 1")).has_value());
        now += 1.0;
        QVERIFY(store.addText(QStringLiteral("Récent 2")).has_value());
        now += 1.0;
        QVERIFY(store.addText(QStringLiteral("Récent 3")).has_value());

        QCOMPARE(store.entries().size(), std::size_t{3});
        QCOMPARE(store.entries()[0].text, QStringLiteral("Récent 3"));
        QCOMPARE(store.entries()[1].text, QStringLiteral("Récent 2"));
        QCOMPARE(store.entries()[2].text, QStringLiteral("Ancien épinglé"));
        QVERIFY(store.entries()[2].pinned);
    }

    void storesAndDiscardsImagesRespectingSetting() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        const QString clipDir = dir.filePath(QStringLiteral("clipboard"));
        double now = BASE_NOW;
        ClipboardStore store(dir.filePath(QStringLiteral("clipboard.json")), clipDir, settings,
                             [&now] { return now; });

        const QByteArray png = makeFakePng(800, 600);
        const auto imgId = store.addImage(png);
        QVERIFY(imgId.has_value());
        QCOMPARE(store.entries().size(), std::size_t{1});
        QCOMPARE(store.entries()[0].size, QStringLiteral("800×600"));
        const QString imgPath = store.entries()[0].imagePath(clipDir);
        QVERIFY(QFile::exists(imgPath));

        // Suppression nettoie le fichier PNG sur disque.
        QVERIFY(store.remove(*imgId));
        QVERIFY(!QFile::exists(imgPath));

        // Désactivation de clipboardImages : aucune image ajoutée.
        settings.setValue(QStringLiteral("clipboardImages"), false);
        QVERIFY(!store.addImage(png).has_value());
        QCOMPARE(store.entries().size(), std::size_t{0});
    }

    void rejectsEscapingImagePaths() {
        QTemporaryDir dir;
        const QString clipDir = dir.filePath(QStringLiteral("clipboard"));
        QVERIFY(QDir().mkpath(clipDir));

        // Fichiers hors de clipboard/ qui ne doivent jamais être touchés.
        const QString outsideRel = dir.filePath(QStringLiteral("secret.txt"));
        const QString outsideAbs = dir.filePath(QStringLiteral("abs.png"));
        for (const QString& p : {outsideRel, outsideAbs}) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("intact");
        }

        const QString indexPath = dir.filePath(QStringLiteral("clipboard.json"));
        QJsonArray arr;
        auto makeImgObj = [](const QString& id, const QString& img) {
            QJsonObject o;
            o.insert(QStringLiteral("id"), id);
            o.insert(QStringLiteral("kind"), QStringLiteral("image"));
            o.insert(QStringLiteral("image"), img);
            o.insert(QStringLiteral("date"), BASE_NOW);
            return o;
        };
        arr.append(makeImgObj(QStringLiteral("rel"), QStringLiteral("../secret.txt")));
        arr.append(makeImgObj(QStringLiteral("abs"), outsideAbs));
        arr.append(makeImgObj(QStringLiteral("sub"), QStringLiteral("nested/img.png")));
        arr.append(makeImgObj(QStringLiteral("dotdot"), QStringLiteral("..")));
        {
            QFile f(indexPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QJsonDocument(arr).toJson());
        }

        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        ClipboardStore store(indexPath, clipDir, settings, [&now] { return now; });
        QCOMPARE(store.entries().size(), std::size_t{4});
        for (const ClipEntry& e : store.entries())
            QVERIFY2(e.imagePath(clipDir).isEmpty(), qPrintable(e.imagePath(clipDir)));

        store.clear();
        QVERIFY(QFile::exists(outsideRel));
        QVERIFY(QFile::exists(outsideAbs));
    }

    void writesPythonReadableAndPreservesUnknownKeys() {
        QTemporaryDir dir;
        const QString fixtureSrc = QStringLiteral(HELLO_TEST_DATA_DIR "/clipboard.json");
        const QString indexPath = dir.filePath(QStringLiteral("clipboard.json"));
        QVERIFY(QFile::copy(fixtureSrc, indexPath));

        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        double now = BASE_NOW;
        {
            ClipboardStore store(indexPath, dir.filePath(QStringLiteral("clipboard")), settings,
                                 [&now] { return now; });
            QVERIFY(store.addText(QStringLiteral("Café ☕ été")).has_value());
            // Le destructeur flushe automatiquement.
        }

        // Vérifier que Python 2.1 (ClipEntry + json.load) relit le fichier sans perte.
        QProcess py;
        py.start(QStringLiteral("python3"),
                 {QStringLiteral("-c"),
                  QStringLiteral("import json, sys; d = json.load(open(sys.argv[1], encoding='utf-8')); "
                                 "assert isinstance(d, list) and len(d) == 5; "
                                 "assert d[0]['kind'] == 'text' and d[0]['text'] == 'Café ☕ été'; "
                                 "assert d[1]['id'] == '11111111-1111-4111-8111-111111111111'; "
                                 "assert d[1]['pinned'] is True; "
                                 "assert d[1]['customMeta'] == 'preserved'; "
                                 "assert d[3]['kind'] == 'image' and d[3]['size'] == '320×240'; "
                                 "assert d[4]['kind'] == 'files' and len(d[4]['files']) == 2"),
                  indexPath});
        QVERIFY(py.waitForFinished(5000));
        QCOMPARE(py.exitCode(), 0);
    }

    void corruptFileIsNotOverwrittenWhenUnmodified() {
        QTemporaryDir dir;
        const QString indexPath = dir.filePath(QStringLiteral("clipboard.json"));
        {
            QFile f(indexPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("{corrompu");
        }
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        {
            ClipboardStore store(indexPath, dir.filePath(QStringLiteral("clipboard")), settings);
            QVERIFY(store.entries().empty());
        }
        QFile f(indexPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("{corrompu"));
    }

    void clipboardModeGroupsByDayFiltersByTypeAndSetsItemKinds() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        const double todayTs = static_cast<double>(QDateTime::currentSecsSinceEpoch());
        double now = todayTs - DAY;
        ClipboardStore store(dir.filePath(QStringLiteral("clipboard.json")),
                             dir.filePath(QStringLiteral("clipboard")), settings, [&now] { return now; });
        DataControl dc(store, settings);
        Registries registries;
        LauncherModel launcher(registries);
        auto* mode = new ClipboardMode(store, dc, launcher);
        registries.addMode(mode);

        // Hier : texte simple et lien.
        const auto textId = store.addText(QStringLiteral("Note d'hier"));
        QVERIFY(textId.has_value());
        now = todayTs;
        const auto linkId = store.addText(QStringLiteral("https://example.org/doc"));
        QVERIFY(linkId.has_value());
        QVERIFY(store.setPinned(*linkId, true));
        const auto colorId = store.addText(QStringLiteral("#CBA6F7"));
        QVERIFY(colorId.has_value());
        const auto imgId = store.addImage(makeFakePng(120, 80));
        QVERIFY(imgId.has_value());
        const auto fileId = store.addFiles({QStringLiteral("/tmp/essai.txt")});
        QVERIFY(fileId.has_value());

        launcher.enter(QStringLiteral("clipboard"));
        QCOMPARE(launcher.mode(), QStringLiteral("clipboard"));
        QCOMPARE(launcher.placeholder(), QStringLiteral("Rechercher dans l'historique…"));
        QCOMPARE(launcher.emptyText(), QStringLiteral("Copiez un élément pour le retrouver ici"));

        const auto& all = launcher.items()->items();
        QCOMPARE(all.size(), std::size_t{5});
        // Épinglé en tête.
        QCOMPARE(all[0].id, *linkId);
        QCOMPARE(all[0].section, std::optional<QString>(QStringLiteral("Épinglés")));
        QCOMPARE(all[0].kind, ItemKind::Link);
        QCOMPARE(mode->selectedKind(), QStringLiteral("link"));
        QVERIFY(mode->selectedPinned());

        // Aujourd'hui : fichier, image, couleur ; Hier : texte.
        QCOMPARE(all[1].kind, ItemKind::File);
        QCOMPARE(all[1].section, std::optional<QString>(QStringLiteral("Aujourd'hui")));
        QCOMPARE(all[2].kind, ItemKind::Image);
        QCOMPARE(all[3].kind, ItemKind::Color);
        QCOMPARE(all[4].kind, ItemKind::Text);
        QCOMPARE(all[4].section, std::optional<QString>(QStringLiteral("Hier")));

        // Filtre par type (entonnoir).
        mode->setTypeFilter(QStringLiteral("image"));
        QCOMPARE(launcher.items()->rowCount(), 1);
        QCOMPARE(launcher.items()->at(0)->kind, ItemKind::Image);

        mode->setTypeFilter(QStringLiteral("color"));
        QCOMPARE(launcher.items()->rowCount(), 1);
        QCOMPARE(mode->selectedHexColor(), QStringLiteral("#CBA6F7"));

        mode->setTypeFilter(QStringLiteral("all"));
        QCOMPARE(launcher.items()->rowCount(), 5);
    }

    void ignoredPasswordManagerMimeTypes() {
        QVERIFY(DataControl::isIgnoredMime(QStringLiteral("x-kde-passwordManagerHint")));
        QVERIFY(DataControl::isIgnoredMime(QStringLiteral("x-kde-passwordmanagerhint")));
        QVERIFY(DataControl::isIgnoredMime(QStringLiteral("application/x-kde-passwordManagerHint")));
        QVERIFY(!DataControl::isIgnoredMime(QStringLiteral("text/plain;charset=utf-8")));
    }

    void liveSettingsChangePrunesAndEvictionEmitsOnce() {
        QTemporaryDir dir;
        Settings settings(dir.filePath(QStringLiteral("settings.json")));
        settings.setValue(QStringLiteral("clipboardLimit"), 2);
        double now = BASE_NOW;
        ClipboardStore store(dir.filePath(QStringLiteral("clipboard.json")),
                             dir.filePath(QStringLiteral("clipboard")), settings, [&now] { return now; });

        QVERIFY(store.addText(QStringLiteral("Un")).has_value());
        now += 1.0;
        QVERIFY(store.addText(QStringLiteral("Deux")).has_value());

        // Insertion qui provoque une éviction : entriesChanged émis une seule fois.
        QSignalSpy spy(&store, &ClipboardStore::entriesChanged);
        now += 1.0;
        QVERIFY(store.addText(QStringLiteral("Trois")).has_value());
        QCOMPARE(store.entries().size(), std::size_t{2});
        QCOMPARE(spy.count(), 1);

        // Réduire clipboardLimit dans les réglages déclenche immédiatement prune().
        settings.setValue(QStringLiteral("clipboardLimit"), 1);
        QCOMPARE(store.entries().size(), std::size_t{1});
        QCOMPARE(store.entries()[0].text, QStringLiteral("Trois"));
    }

    void clipboardViewQmlLoadsWithoutWarnings() {
        QTemporaryDir dir;
        qputenv("XDG_CONFIG_HOME", dir.filePath(QStringLiteral("cfg")).toUtf8());
        qputenv("XDG_DATA_HOME", dir.filePath(QStringLiteral("data")).toUtf8());

        ApplicationContext ctx;
        registerCore(ctx);
        registerStyle(ctx);
        registerClipboard(ctx);

        auto& store = ctx.service<ClipboardStore>();
        store.addText(QStringLiteral("Premier texte"));
        store.addText(QStringLiteral("https://example.org"));
        store.addText(QStringLiteral("#CBA6F7"));
        store.addImage(makeFakePng(64, 48));
        store.addFiles({QStringLiteral("/tmp/demo.txt")});

        QList<QQmlError> warnings;
        connect(&ctx.engine(), &QQmlEngine::warnings, &ctx.engine(),
                [&warnings](const QList<QQmlError>& errs) { warnings.append(errs); });

        ctx.launcher().enter(QStringLiteral("clipboard"));
        QQmlComponent comp(&ctx.engine(), ctx.launcher().view());
        QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));
        std::unique_ptr<QObject> obj(comp.create());
        QVERIFY(obj != nullptr);
        auto* item = qobject_cast<QQuickItem*>(obj.get());
        QVERIFY(item != nullptr);
        item->setSize(QSizeF(680, 400));
        QCoreApplication::processEvents();
        QVERIFY2(warnings.isEmpty(), warnings.isEmpty() ? "" : qPrintable(warnings.first().toString()));
    }
};

QTEST_MAIN(ClipboardStoreTest)
#include "ClipboardStoreTest.moc"
