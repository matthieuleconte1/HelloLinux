#pragma once

#include <QString>
#include <QStringView>
#include <optional>
#include <variant>
#include <vector>

namespace hello::markdown {

enum class Alignment {
    Leading,
    Center,
    Trailing,
};

struct Table {
    std::vector<QString> header;
    std::vector<Alignment> align;
    std::vector<std::vector<QString>> rows;

    bool operator==(const Table&) const = default;

    static bool isSeparator(QStringView line);
    static Alignment alignment(QStringView cell);
    static std::vector<QString> cells(QStringView line);
};

struct Heading {
    int level = 1;
    QString text;
    bool operator==(const Heading&) const = default;
};

struct Bullet {
    int indent = 0;
    QString marker;
    QString text;
    bool operator==(const Bullet&) const = default;
};

struct Task {
    int indent = 0;
    bool done = false;
    QString text;
    bool operator==(const Task&) const = default;
};

struct Quote {
    QString text;
    bool operator==(const Quote&) const = default;
};

struct Code {
    QString content;
    QString language;
    bool operator==(const Code&) const = default;
};

struct MathBlock {
    QString latex;
    bool operator==(const MathBlock&) const = default;
};

struct Rule {
    bool operator==(const Rule&) const = default;
};

struct Paragraph {
    QString text;
    bool operator==(const Paragraph&) const = default;
};

using Block = std::variant<Heading, Bullet, Task, Quote, Code, MathBlock, Table, Rule, Paragraph>;

struct InlineMarkdown {
    QString text;
    bool operator==(const InlineMarkdown&) const = default;
};

struct InlineMath {
    QString latex;
    bool display = false;
    bool operator==(const InlineMath&) const = default;
};

using InlinePiece = std::variant<InlineMarkdown, InlineMath>;

std::vector<Block> parse(QStringView text);
std::optional<qsizetype> dollarEnd(QStringView chars, qsizetype start);
std::vector<InlinePiece> split(QStringView text);
QString inlineMarkup(QStringView text);
QString plainText(QStringView markdownText);

} // namespace hello::markdown
