#include <QTest>

#include "text/markdown.hpp"

using namespace hello::markdown;

class MarkdownTest : public QObject {
    Q_OBJECT

private slots:
    void dollarAmountsAreNotMath() {
        const auto a = split(u"De $5 à $10 par mois");
        QCOMPARE(a.size(), std::size_t{1});
        QVERIFY(std::holds_alternative<InlineMarkdown>(a[0]));
        QCOMPARE(std::get<InlineMarkdown>(a[0]).text, QStringLiteral("De $5 à $10 par mois"));

        const auto b = split(u"Entre $5-$10");
        QCOMPARE(b.size(), std::size_t{1});
        QVERIFY(std::holds_alternative<InlineMarkdown>(b[0]));
        QCOMPARE(std::get<InlineMarkdown>(b[0]).text, QStringLiteral("Entre $5-$10"));
    }

    void inlineAndDisplayMathAreSplitOut() {
        const auto pieces = split(u"Soit $x^2$ et \\(y\\).");
        const std::vector<InlinePiece> expected = {
            InlineMarkdown{QStringLiteral("Soit ")}, InlineMath{QStringLiteral("x^2"), false},
            InlineMarkdown{QStringLiteral(" et ")},  InlineMath{QStringLiteral("y"), false},
            InlineMarkdown{QStringLiteral(".")},
        };
        QCOMPARE(pieces, expected);

        const auto pieces2 = split(u"`$PATH` vaut $$a$$");
        const std::vector<InlinePiece> expected2 = {
            InlineMarkdown{QStringLiteral("`$PATH` vaut ")},
            InlineMath{QStringLiteral("a"), true},
        };
        QCOMPARE(pieces2, expected2);
    }

    void tableCellsKeepPipesInsideMathAndEscapes() {
        const std::vector<QString> expectedCells = {
            QStringLiteral("$|x|$"),
            QStringLiteral("a | b"),
            QStringLiteral("`c|d`"),
        };
        QCOMPARE(Table::cells(u"| $|x|$ | a \\| b | `c|d` |"), expectedCells);
        QVERIFY(Table::isSeparator(u"|:--|:-:|--:|"));
        QVERIFY(!Table::isSeparator(u"---"));
        QCOMPARE(Table::alignment(u":--"), Alignment::Leading);
        QCOMPARE(Table::alignment(u":-:"), Alignment::Center);
        QCOMPARE(Table::alignment(u"--:"), Alignment::Trailing);
    }

    void blocks() {
        const auto blocks = parse(u"| A | B |\n|---|--:|\n| 1 | 2 |\n\n$$\n\\frac{1}{2}\n$$\n- [x] fait\n"
                                  u"  - sous-point\n---");
        QCOMPARE(blocks.size(), std::size_t{5});

        QVERIFY(std::holds_alternative<Table>(blocks[0]));
        const auto& table = std::get<Table>(blocks[0]);
        QCOMPARE(table.header, (std::vector<QString>{QStringLiteral("A"), QStringLiteral("B")}));
        QCOMPARE(table.rows, (std::vector<std::vector<QString>>{{QStringLiteral("1"), QStringLiteral("2")}}));
        QCOMPARE(table.align, (std::vector<Alignment>{Alignment::Leading, Alignment::Trailing}));

        QVERIFY(std::holds_alternative<MathBlock>(blocks[1]));
        QCOMPARE(std::get<MathBlock>(blocks[1]).latex.trimmed(), QStringLiteral("\\frac{1}{2}"));

        QCOMPARE(blocks[2], Block(Task{0, true, QStringLiteral("fait")}));

        QVERIFY(std::holds_alternative<Bullet>(blocks[3]));
        const auto& bullet = std::get<Bullet>(blocks[3]);
        QCOMPARE(bullet.indent, 1);
        QCOMPARE(bullet.marker, QStringLiteral("◦"));
        QCOMPARE(bullet.text, QStringLiteral("sous-point"));

        QCOMPARE(blocks[4], Block(Rule{}));
    }

    void unclosedDisplayMathIsShownAsCodeWhileStreaming() {
        const auto blocks = parse(u"$$\n\\frac{1}");
        const std::vector<Block> expected = {Code{QStringLiteral("$$\n\n\\frac{1}"), QString()}};
        QCOMPARE(blocks, expected);
    }

    void inlineMarkupFormatting() {
        QCOMPARE(inlineMarkup(u"**gras** et *ita* `a*b*c` [lien](https://x.fr) <b>"),
                 QStringLiteral(
                     "<b>gras</b> et <i>ita</i> <tt>a*b*c</tt> <a href=\"https://x.fr\">lien</a> &lt;b&gt;"));
        QCOMPARE(inlineMarkup(u"un\\_mot et 5 \\$"), QStringLiteral("un_mot et 5 $"));
        QCOMPARE(inlineMarkup(u"~~barré~~ et __double__ et _souligné_"),
                 QStringLiteral("<s>barré</s> et <b>double</b> et <i>souligné</i>"));
        QCOMPARE(inlineMarkup(u"<https://example.org>"),
                 QStringLiteral("<a href=\"https://example.org\">https://example.org</a>"));
    }

    void headingsQuotesCodeOrderedAndEnvironments() {
        const auto blocks =
            parse(u"# Titre 1\n## Titre 2\n> Une citation\n1. Premier\n2) Deuxième\n"
                  u"```python\nprint(1)\n```\n```latex\nx^2\n```\n"
                  u"\\[a + b\\] suite\n\\begin{align}\na &= 1\\\\\nb &= 2\n\\end{align}\nParagraphe");
        QCOMPARE(blocks.size(), std::size_t{11});
        QCOMPARE(blocks[0], Block(Heading{1, QStringLiteral("Titre 1")}));
        QCOMPARE(blocks[1], Block(Heading{2, QStringLiteral("Titre 2")}));
        QCOMPARE(blocks[2], Block(Quote{QStringLiteral("Une citation")}));
        QCOMPARE(blocks[3], Block(Bullet{0, QStringLiteral("1."), QStringLiteral("Premier")}));
        QCOMPARE(blocks[4], Block(Bullet{0, QStringLiteral("2."), QStringLiteral("Deuxième")}));
        QCOMPARE(blocks[5], Block(Code{QStringLiteral("print(1)"), QStringLiteral("python")}));
        QCOMPARE(blocks[6], Block(MathBlock{QStringLiteral("x^2")}));
        QCOMPARE(blocks[7], Block(MathBlock{QStringLiteral("a + b")}));
        QCOMPARE(blocks[8], Block(Paragraph{QStringLiteral("suite")}));
        QCOMPARE(blocks[9],
                 Block(MathBlock{QStringLiteral("\\begin{align}\na &= 1\\\\\nb &= 2\n\\end{align}")}));
        QCOMPARE(blocks[10], Block(Paragraph{QStringLiteral("Paragraphe")}));
    }

    void plainTextStripsMarkup() {
        QCOMPARE(plainText(u"**gras** & `x < y` [ici](https://x.fr)"), QStringLiteral("gras & x < y ici"));
    }
};

QTEST_GUILESS_MAIN(MarkdownTest)
#include "MarkdownTest.moc"
