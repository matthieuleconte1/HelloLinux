#include <QClipboard>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <array>

#include "core/application_context.hpp"
#include "style/style_service.hpp"
#include "text/latex_layout.hpp"
#include "text/latex_parser.hpp"
#include "text/markdown_view.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

using namespace hello::latex;

namespace {

QFont makeFont(int px = 16) {
    QFont f;
    f.setPixelSize(px);
    return f;
}

bool hasPaintedPixels(const QImage& img) {
    const int w = img.width();
    const int h = img.height();
    for (int y = 0; y < h; ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(row[x]) > 0) return true;
        }
    }
    return false;
}

} // namespace

class LatexTest : public QObject {
    Q_OBJECT

private slots:
    void simpleMathIsWrittenInUnicode() {
        QCOMPARE(plain(u"x^2 + y_1 \\leq \\alpha"), std::optional<QString>{QStringLiteral("𝑥² + 𝑦₁ ≤ 𝛼")});
        QCOMPARE(plain(u"\\mathbb{R}^n"), std::optional<QString>{QStringLiteral("ℝⁿ")});
        QCOMPARE(plain(u"\\frac{a}{b}"), std::nullopt);
        QCOMPARE(plain(u"\\sum_{i=1}^n i"), std::nullopt);
        QCOMPARE(plain(u"\\mathcal{N}(\\mu, \\sigma^2)"), std::optional<QString>{QStringLiteral("𝒩(𝜇, 𝜎²)")});
        QCOMPARE(plain(u"\\sqrt{x}"), std::optional<QString>{QStringLiteral("√𝑥")});
        QCOMPARE(plain(u"\\sqrt{x+1}"), std::nullopt);
    }

    void everyConstructLaysOut() {
        const QFont font = makeFont(16);
        constexpr std::array<QStringView, 22> FORMULAS = {
            u"\\frac{a}{b}",
            u"\\dfrac{1}{\\sigma\\sqrt{2\\pi}} e^{-\\frac{(x-\\mu)^2}{2\\sigma^2}}",
            u"\\sqrt[3]{x+1}",
            u"\\begin{pmatrix} 1 & 2 \\\\ 3 & 4 \\end{pmatrix}",
            u"\\begin{bmatrix} a & b \\\\ c & d \\end{bmatrix}",
            u"\\begin{Bmatrix} 1 \\\\ 2 \\end{Bmatrix}",
            u"\\begin{vmatrix} a & b \\\\ c & d \\end{vmatrix}",
            u"\\begin{Vmatrix} x \\\\ y \\end{Vmatrix}",
            u"\\begin{cases} x & x > 0 \\\\ -x & \\text{sinon} \\end{cases}",
            u"\\begin{rcases} a & b \\\\ c & d \\end{rcases}",
            u"\\begin{aligned} f(x) &= x^2 + 1 \\\\ g(x) &= \\sin x \\end{aligned}",
            u"\\begin{gathered} a = b \\\\ c = d \\end{gathered}",
            u"\\begin{array}{lcr} 1 & 2 & 3 \\\\ 4 & 5 & 6 \\end{array}",
            u"\\int_0^1 f(x)\\,dx",
            u"\\sum_{i=1}^n \\frac{1}{i^2} = \\frac{\\pi^2}{6}",
            u"\\prod_{k=1}^n k = n!",
            u"\\lim_{x \\to 0} \\frac{\\sin x}{x} = 1",
            u"\\vec{v} + \\hat{x} + \\widetilde{abc} + \\overline{xy} + \\underline{z} + \\ddot{q}",
            u"\\binom{n}{k}",
            u"\\left\\langle u, v \\right\\rangle + \\left\\lfloor x \\right\\rfloor + \\left\\lceil y "
            u"\\right\\rceil",
            u"\\forall x \\in \\mathbb{R},\\; \\exists y \\not\\in \\emptyset \\iff \\alpha \\neq \\beta",
            u"\\operatorname*{arg\\,max}_{x} f(x)",
        };
        for (const QStringView formula : FORMULAS) {
            const LatexBox box = layout(formula, font, true);
            QVERIFY2(box.width > 0.0, qPrintable(QStringLiteral("largeur nulle pour : ") + formula));
            QVERIFY2(box.height() > 0.0, qPrintable(QStringLiteral("hauteur nulle pour : ") + formula));
            QVERIFY2(!box.fallback, qPrintable(QStringLiteral("repli inattendu pour : ") + formula));
        }
    }

    void nonBmpCharactersStayWhole() {
        // 𝔼 (U+1D53C) et 𝒪 (U+1D4AA) : un seul atome chacun, jamais deux demi-paires.
        const auto result = parse(u"𝔼𝒪");
        const auto* row = std::get_if<RowNode>(&result.root.value);
        QVERIFY(row != nullptr);
        QCOMPARE(row->nodes.size(), std::size_t{2});
        const auto* first = std::get_if<AtomNode>(&row->nodes[0].value);
        QVERIFY(first != nullptr);
        QCOMPARE(first->text, QStringLiteral("𝔼"));
        const auto* second = std::get_if<AtomNode>(&row->nodes[1].value);
        QVERIFY(second != nullptr);
        QCOMPARE(second->text, QStringLiteral("𝒪"));
        QVERIFY(layout(u"\\frac{1}{𝒪(n)}", makeFont(16), true).width > 0.0);
    }

    void malformedInputsDoNotCrash() {
        const QFont font = makeFont(16);
        constexpr std::array<QStringView, 9> MALFORMED = {
            u"\\left( \\frac{1}{2} \\right", u"}{x",     u"x^",    u"\\unknown{x}", u"a \\\\ b & c",
            u"\\begin{pmatrix} 1 & 2",       u"\\sqrt[", u"\\not", u"\\",
        };
        for (const QStringView formula : MALFORMED) {
            const LatexBox box = layout(formula, font, true);
            QVERIFY2(box.width > 0.0, qPrintable(QStringLiteral("largeur nulle pour : ") + formula));
        }

        // Imbrication extrême : repli texte brut sans dépassement de pile.
        const QString deepBraces = QString(150, u'{') + QStringLiteral("x") + QString(150, u'}');
        const LatexBox deepBox = layout(deepBraces, font, true);
        QVERIFY(deepBox.width > 0.0);
        QVERIFY(deepBox.fallback);

        QString deepFracs;
        for (int i = 0; i < 80; ++i)
            deepFracs += QStringLiteral("\\frac{1}{");
        deepFracs += u'x';
        for (int i = 0; i < 80; ++i)
            deepFracs += u'}';
        const LatexBox deepFracBox = layout(deepFracs, font, true);
        QVERIFY(deepFracBox.width > 0.0);
        QVERIFY(deepFracBox.fallback);

        // Entrée qui ne produit aucun glyphe -> repli texte brut.
        const LatexBox colorOnly = layout(u"\\color{red}", font, true);
        QVERIFY(colorOnly.width > 0.0);
        QVERIFY(colorOnly.fallback);

        // Entrée vide -> boîte vide sans plantage.
        const LatexBox emptyBox = layout(u"   ", font, true);
        QVERIFY(emptyBox.isEmpty());
    }

    void relativeMetrics() {
        const QFont font = makeFont(16);

        const LatexBox num = layout(u"a", font, true);
        const LatexBox frac = layout(u"\\frac{a}{b}", font, true);
        QVERIFY(frac.width > 0.0);
        QVERIFY2(frac.height() > num.height() * 1.4,
                 "une fraction doit être nettement plus haute que son numérateur");

        const LatexBox base = layout(u"x", font, true);
        const LatexBox sup = layout(u"x^2", font, true);
        const LatexBox sub = layout(u"x_1", font, true);
        QVERIFY2(sup.ascent > base.ascent, "l'exposant doit dépasser vers le haut");
        QVERIFY2(sub.descent > base.descent, "l'indice doit descendre sous la ligne de base");

        const LatexBox sumDisplay = layout(u"\\sum_{i=1}^n i", font, true);
        const LatexBox sumInline = layout(u"\\sum_{i=1}^n i", font, false);
        QVERIFY2(sumDisplay.height() > sumInline.height(),
                 "une somme en display (bornes dessus/dessous) doit être plus haute qu'en ligne");

        const LatexBox matrix = layout(u"\\begin{pmatrix} 1 & 2 \\\\ 3 & 4 \\end{pmatrix}", font, true);
        QVERIFY2(matrix.height() > base.height() * 1.8, "une matrice 2x2 doit être plus haute qu'une ligne");
    }

    void formulaDraws() {
        const QFont font = makeFont(16);
        const LatexBox box = layout(u"\\sum_{i=1}^n \\frac{1}{i^2} = \\frac{\\pi^2}{6}", font, true);
        QVERIFY(box.width > 0.0);
        QVERIFY(box.height() > 16.0 * 1.5);

        QImage image(static_cast<int>(box.width) + 8, static_cast<int>(box.height()) + 8,
                     QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setPen(Qt::white);
        box.paint(painter, 4.0, 4.0 + box.ascent);
        painter.end();

        QVERIFY2(hasPaintedPixels(image), "rien n'a été dessiné");
    }

    void blocksModelIncrementalStreaming() {
        hello::text::MarkdownBlocksModel model;
        QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(&model, &QAbstractItemModel::rowsRemoved);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);

        model.setText(QStringLiteral("# Titre\n\nDébut du paragraphe"));
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(inserted.count(), 1);
        inserted.clear();
        removed.clear();
        changed.clear();

        // Ajout de mots au dernier paragraphe : mise à jour sur place sans recréer le titre.
        model.setText(QStringLiteral("# Titre\n\nDébut du paragraphe complété"));
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(inserted.count(), 0);
        QCOMPARE(removed.count(), 0);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(model.plainText(), QStringLiteral("Titre\nDébut du paragraphe complété"));
    }

    void formulaRightClickCopiesLatex() {
        hello::text::FormulaItem item;
        item.setSource(QStringLiteral("  \\frac{1}{\\sigma\\sqrt{2\\pi}}  "));
        item.setSize(QSizeF(item.implicitWidth(), item.implicitHeight()));
        QVERIFY(item.implicitWidth() > 0.0);
        QVERIFY(item.implicitHeight() > 0.0);

        QSignalSpy copied(&item, &hello::text::FormulaItem::copyRequested);
        item.copyLatex();
        QCOMPARE(copied.count(), 1);
        QCOMPARE(copied.takeFirst().at(0).toString(), QStringLiteral("\\frac{1}{\\sigma\\sqrt{2\\pi}}"));
        if (QClipboard* cb = QGuiApplication::clipboard())
            QCOMPARE(cb->text(), QStringLiteral("\\frac{1}{\\sigma\\sqrt{2\\pi}}"));
    }

    void richTextInlineFormulaAndWrapping() {
        hello::text::RichTextItem item;
        item.setWidth(240.0);
        item.setText(QStringLiteral("Somme : $\\sum_{k=0}^\\infty \\frac{\\lambda^k}{k!}$ et "
                                    "[doc](https://example.org) et "
                                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
        QVERIFY(item.hasFormulas());
        QVERIFY(item.implicitHeight() > 40.0);
        QVERIFY(item.firstBaseline() > 10.0);
    }

    void latexCacheAvoidsRelayoutAndEvictsLru() {
        QCOMPARE(hello::text::LatexCache::DEFAULT_CAPACITY, std::size_t{400});

        int calls = 0;
        auto countingLayout = [&calls](QStringView source, const QFont& font, bool display) {
            ++calls;
            return layout(source, font, display);
        };

        // Capacité 3 : vérifie le hit et l'éviction LRU.
        hello::text::LatexCache smallCache(3, countingLayout);
        hello::text::FormulaItem item;
        item.setCache(&smallCache);
        item.setPixelSize(16.0);
        item.setDisplay(true);

        item.setSource(QStringLiteral("\\frac{a}{b}"));
        QCOMPARE(calls, 1);
        QVERIFY(item.formulaWidth() > 0.0);

        item.setSource(QStringLiteral("\\frac{c}{d}"));
        QCOMPARE(calls, 2);

        // Retour sur \frac{a}{b} : hit du cache, la mise en page n'est pas relancée.
        item.setSource(QStringLiteral("\\frac{a}{b}"));
        QCOMPARE(calls, 2);
        QVERIFY(item.formulaWidth() > 0.0);

        // Clé distincte (display = false) -> 3e entrée (cache plein : {c/d, a/b(T), a/b(F)}).
        item.setDisplay(false);
        QCOMPARE(calls, 3);

        // Clé distincte (pixelSize = 20) -> évince le moins récemment utilisé (c/d).
        item.setPixelSize(20.0);
        QCOMPARE(calls, 4);

        // a/b en display=true, 16px est toujours présent ; pas de recalcul.
        item.setDisplay(true);
        // (display=true, 20px) a créé une entrée supplémentaire, donc on vérifie directement sur le cache.
        int directCalls = 0;
        hello::text::LatexCache lru(3, [&directCalls](QStringView s, const QFont& f, bool d) {
            ++directCalls;
            return layout(s, f, d);
        });
        const QFont f16 = makeFont(16);
        const QFont f20 = makeFont(20);
        (void)lru.layout(u"\\frac{1}{2}", f16, true);
        (void)lru.layout(u"\\frac{3}{4}", f16, true);
        (void)lru.layout(u"\\frac{5}{6}", f16, true);
        QCOMPARE(directCalls, 3);
        // Touche 1/2 : 3/4 devient le plus ancien.
        (void)lru.layout(u"\\frac{1}{2}", f16, true);
        QCOMPARE(directCalls, 3);
        // 4e clé : évince 3/4.
        (void)lru.layout(u"\\frac{1}{2}", f20, true);
        QCOMPARE(directCalls, 4);
        // 1/2 et 5/6 sont encore en cache.
        (void)lru.layout(u"\\frac{1}{2}", f16, true);
        (void)lru.layout(u"\\frac{5}{6}", f16, true);
        QCOMPARE(directCalls, 4);
        // 3/4 a bien été évincé.
        (void)lru.layout(u"\\frac{3}{4}", f16, true);
        QCOMPARE(directCalls, 5);

        // Partage du cache entre RichTextItem et MarkdownTableItem.
        int sharedCalls = 0;
        hello::text::LatexCache shared(hello::text::LatexCache::DEFAULT_CAPACITY,
                                       [&sharedCalls](QStringView s, const QFont& f, bool d) {
                                           ++sharedCalls;
                                           return layout(s, f, d);
                                       });
        hello::text::RichTextItem rt1;
        rt1.setCache(&shared);
        rt1.setText(QStringLiteral("Première : $\\frac{1}{n}$"));
        QCOMPARE(sharedCalls, 1);

        hello::text::RichTextItem rt2;
        rt2.setCache(&shared);
        rt2.setText(QStringLiteral("Seconde : $\\frac{1}{n}$"));
        QCOMPARE(sharedCalls, 1);

        hello::text::MarkdownTableItem table;
        table.setCache(&shared);
        table.setHeader({QStringLiteral("A"), QStringLiteral("B")});
        table.setRows({QStringList{QStringLiteral("$\\frac{x}{y}$"), QStringLiteral("$\\frac{x}{y}$")}});
        QCOMPARE(sharedCalls, 2);
    }

    void markdownViewQmlLoadsAndRendersOffscreen() {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);

        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        hello::ApplicationContext ctx(tmpDir.path() + QStringLiteral("/settings.json"));
        hello::registerStyle(ctx); // Theme lit les jetons de HelloStyle (tâche 3)
        hello::registerText(ctx);

        QQmlEngine& engine = ctx.engine();
        QList<QQmlError> qmlWarnings;
        QObject::connect(&engine, &QQmlEngine::warnings, &engine,
                         [&](const QList<QQmlError>& errs) { qmlWarnings.append(errs); });

        QQmlComponent comp(&engine);
        comp.setData(R"QML(
import QtQuick
import Hello

Window {
    id: win
    width: 720
    height: Math.max(card.implicitHeight + 40, 200)
    color: "#111111"

    Rectangle {
        id: card
        x: 20
        y: 20
        width: win.width - 40
        implicitHeight: md.implicitHeight + 32
        height: implicitHeight
        color: Theme.background
        radius: 14
        border.color: Theme.separator
        border.width: 1

        MarkdownView {
            id: md
            objectName: "mdView"
            x: 16
            y: 16
            width: parent.width - 32
        }
    }
}
)QML",
                     QUrl(QStringLiteral("qrc:/test_markdown_view.qml")));

        QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));
        std::unique_ptr<QObject> rootObj(comp.create());
        QVERIFY(rootObj != nullptr);
        auto* window = qobject_cast<QQuickWindow*>(rootObj.get());
        QVERIFY(window != nullptr);
        auto* mdView = rootObj->findChild<QQuickItem*>(QStringLiteral("mdView"));
        QVERIFY(mdView != nullptr);

        const QString sample = QStringLiteral(
            "### Compare trois lois de probabilité\n"
            "\n"
            "La **loi normale** $\\mathcal{N}(\\mu, \\sigma^2)$ a pour densité\n"
            "\n"
            "$$\n"
            "f(x) = \\frac{1}{\\sigma\\sqrt{2\\pi}} e^{-\\frac{(x-\\mu)^2}{2\\sigma^2}}\n"
            "$$\n"
            "\n"
            "| Loi | Espérance | Variance |\n"
            "|:---|:---:|:---:|\n"
            "| Bernoulli $\\mathcal{B}(p)$ | $p$ | $p(1 - p)$ |\n"
            "| Poisson $\\mathcal{P}(\\lambda)$ | $\\lambda$ | $\\lambda$ |\n"
            "| Normale $\\mathcal{N}(\\mu, \\sigma^2)$ | $\\mu$ | $\\sigma^2$ |\n"
            "\n"
            "- Pour $n$ grand, $\\mathcal{B}(n, p) \\approx \\mathcal{N}(np,\\, np(1 - p))$.\n"
            "- Somme des probabilités : $\\sum_{k=0}^{\\infty} \\frac{\\lambda^k}{k!} e^{-\\lambda} = 1$\n"
            "- [x] Vérifier la normalisation et la [documentation](https://example.org)\n"
            "  - Sous-point imbriqué avec `inline_code`\n"
            "\n"
            "> Citation : la loi de Poisson approche une binomiale lorsque $n \\to \\infty$ et $np = "
            "\\lambda$.\n"
            "\n"
            "```python\n"
            "import math\n"
            "def normal_pdf(x, mu=0.0, sigma=1.0):\n"
            "    return math.exp(-0.5 * ((x - mu) / sigma) ** 2) / (sigma * math.sqrt(2 * math.pi))\n"
            "```\n"
            "\n"
            "$$\n"
            "\\begin{aligned}\n"
            "\\int_0^1 x^2\\,dx &= \\frac{1}{3}, \\quad A = \\begin{pmatrix} 1 & 2 \\\\ 3 & 4 \\end{pmatrix} "
            "\\\\\n"
            "|x| &= \\begin{cases} x & x \\geq 0 \\\\ -x & \\text{sinon} \\end{cases}\n"
            "\\end{aligned}\n"
            "$$\n");

        mdView->setProperty("text", sample);
        window->show();
        QCoreApplication::processEvents();
        QTest::qWait(80);
        QCoreApplication::processEvents();

        QVERIFY2(qmlWarnings.isEmpty(),
                 qPrintable(qmlWarnings.isEmpty() ? QString() : qmlWarnings.first().toString()));
        QVERIFY(mdView->implicitHeight() > 300.0);
        QVERIFY(ctx.service<hello::text::LatexCache>().size() > 0);

        const QImage grab = window->grabWindow();
        QVERIFY(!grab.isNull());
        QVERIFY(grab.width() >= 700);
        QVERIFY(grab.height() >= 300);
        QVERIFY(hasPaintedPixels(grab));

        const QByteArray outPath = qgetenv("HELLO_MARKDOWN_SCREENSHOT");
        if (!outPath.isEmpty()) {
            QVERIFY(grab.save(QString::fromLocal8Bit(outPath)));
        }
        window->close();
    }
};

QTEST_MAIN(LatexTest)
#include "LatexTest.moc"
