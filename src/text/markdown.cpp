#include "text/markdown.hpp"

#include <QRegularExpression>
#include <algorithm>
#include <array>
#include <functional>

namespace hello::markdown {

namespace {

constexpr std::array<QStringView, 4> MATH_LANGUAGES = {u"math", u"latex", u"tex", u"katex"};

QStringView stripSpaceTab(QStringView s) {
    qsizetype start = 0;
    qsizetype end = s.size();
    while (start < end && (s[start] == u' ' || s[start] == u'\t'))
        ++start;
    while (end > start && (s[end - 1] == u' ' || s[end - 1] == u'\t'))
        --end;
    return s.sliced(start, end - start);
}

int computeIndent(QStringView raw) {
    int width = 0;
    for (const QChar c : raw) {
        if (c == u' ')
            width += 1;
        else if (c == u'\t')
            width += 4;
        else
            break;
    }
    return std::min(width / 2, 4);
}

bool isMathLanguage(QStringView lang) {
    const QString lower = lang.toString().toLower();
    return std::ranges::any_of(MATH_LANGUAGES, [&](QStringView m) { return lower == m; });
}

QString escapeHtml(QStringView text, bool quote) {
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        if (c == u'&')
            out += u"&amp;";
        else if (c == u'<')
            out += u"&lt;";
        else if (c == u'>')
            out += u"&gt;";
        else if (quote && c == u'"')
            out += u"&quot;";
        else if (quote && c == u'\'')
            out += u"&#x27;";
        else
            out += c;
    }
    return out;
}

QString replaceRegex(const QString& input, const QRegularExpression& rx,
                     const std::function<QString(const QRegularExpressionMatch&)>& replacer) {
    QString out;
    out.reserve(input.size());
    qsizetype last = 0;
    auto it = rx.globalMatch(input);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        out += QStringView(input).sliced(last, match.capturedStart() - last);
        out += replacer(match);
        last = match.capturedEnd();
    }
    out += QStringView(input).sliced(last);
    return out;
}

} // namespace

bool Table::isSeparator(QStringView line) {
    const QStringView trimmed = stripSpaceTab(line);
    bool hasDash = false;
    bool hasPipe = false;
    for (const QChar c : trimmed) {
        if (c == u'-') {
            hasDash = true;
        } else if (c == u'|') {
            hasPipe = true;
        } else if (c != u':' && c != u' ' && c != u'\t') {
            return false;
        }
    }
    return hasDash && hasPipe;
}

Alignment Table::alignment(QStringView cell) {
    const bool start = cell.startsWith(u':');
    const bool end = cell.endsWith(u':');
    if (start && end) return Alignment::Center;
    if (end) return Alignment::Trailing;
    return Alignment::Leading;
}

std::vector<QString> Table::cells(QStringView line) {
    QStringView chars = stripSpaceTab(line);
    if (chars.startsWith(u'|')) chars = chars.sliced(1);
    if (chars.endsWith(u'|') && (chars.size() < 2 || chars[chars.size() - 2] != u'\\'))
        chars = chars.sliced(0, chars.size() - 1);

    std::vector<QString> out;
    QString cell;
    bool code = false;
    qsizetype i = 0;
    while (i < chars.size()) {
        const QChar c = chars[i];
        if (c == u'`') code = !code;
        if (!code && c == u'\\' && i + 1 < chars.size() && chars[i + 1] == u'|') {
            cell += u'|';
            i += 2;
            continue;
        }
        if (!code && c == u'$') {
            if (const auto end = dollarEnd(chars, i)) {
                cell += chars.sliced(i, *end - i + 1);
                i = *end + 1;
                continue;
            }
        }
        if (!code && c == u'|') {
            out.emplace_back(stripSpaceTab(cell).toString());
            cell.clear();
        } else {
            cell += c;
        }
        ++i;
    }
    out.emplace_back(stripSpaceTab(cell).toString());
    return out;
}

std::vector<Block> parse(QStringView text) {
    static const QRegularExpression ORDERED_RX(QStringLiteral(R"(^(\d{1,3})[.)] (.*)$)"));

    std::vector<QStringView> lines;
    qsizetype pos = 0;
    while (true) {
        const qsizetype nl = text.indexOf(u'\n', pos);
        if (nl < 0) {
            lines.emplace_back(text.sliced(pos));
            break;
        }
        lines.emplace_back(text.sliced(pos, nl - pos));
        pos = nl + 1;
    }

    std::vector<Block> out;
    std::size_t index = 0;
    while (index < lines.size()) {
        const QStringView raw = lines[index];
        const QStringView line = stripSpaceTab(raw);
        ++index;
        if (line.isEmpty()) continue;

        // Bloc de code (« ```math » : une formule).
        if (line.startsWith(u"```") || line.startsWith(u"~~~")) {
            const QStringView fence = line.sliced(0, 3);
            const QString language = line.sliced(3).trimmed().toString();
            QString content;
            bool first = true;
            while (index < lines.size() && !stripSpaceTab(lines[index]).startsWith(fence)) {
                if (!first) content += u'\n';
                content += lines[index];
                first = false;
                ++index;
            }
            ++index;
            if (isMathLanguage(language))
                out.emplace_back(MathBlock{std::move(content)});
            else
                out.emplace_back(Code{std::move(content), language});
            continue;
        }

        // Formule à part : `$$…$$` ou `\[…\]`.
        QStringView opening;
        QStringView closing;
        if (line.startsWith(u"$$")) {
            opening = u"$$";
            closing = u"$$";
        } else if (line.startsWith(u"\\[")) {
            opening = u"\\[";
            closing = u"\\]";
        }
        if (!opening.isEmpty()) {
            const QStringView rest = line.sliced(opening.size());
            const qsizetype end = rest.indexOf(closing);
            if (end >= 0) {
                out.emplace_back(MathBlock{rest.sliced(0, end).toString()});
                const QStringView tail = stripSpaceTab(rest.sliced(end + closing.size()));
                if (!tail.isEmpty()) out.emplace_back(Paragraph{tail.toString()});
                continue;
            }
            std::vector<QStringView> body;
            body.emplace_back(rest);
            bool closed = false;
            while (index < lines.size()) {
                const QStringView nxt = lines[index++];
                const qsizetype closePos = nxt.indexOf(closing);
                if (closePos >= 0) {
                    body.emplace_back(nxt.sliced(0, closePos));
                    closed = true;
                    break;
                }
                body.emplace_back(nxt);
            }
            if (closed) {
                QString joined;
                for (std::size_t i = 0; i < body.size(); ++i) {
                    if (i > 0) joined += u'\n';
                    joined += body[i];
                }
                out.emplace_back(MathBlock{std::move(joined)});
            } else {
                // Formule pas encore refermée (réponse en cours) : montrée telle quelle en attendant.
                QString joined = opening.toString();
                for (const QStringView part : body) {
                    joined += u'\n';
                    joined += part;
                }
                out.emplace_back(Code{std::move(joined), QString()});
            }
            continue;
        }

        // Environnement LaTeX (`\begin{align}`…).
        if (line.startsWith(u"\\begin{")) {
            const QStringView after = line.sliced(7);
            const qsizetype brace = after.indexOf(u'}');
            const QStringView name = brace >= 0 ? after.sliced(0, brace) : after;
            if (!name.isEmpty()) {
                const QString endMarker = QStringLiteral("\\end{") + name.toString() + u'}';
                QString body = line.toString();
                QStringView lastLine = line;
                while (!lastLine.contains(endMarker) && index < lines.size()) {
                    lastLine = lines[index++];
                    body += u'\n';
                    body += lastLine;
                }
                out.emplace_back(MathBlock{std::move(body)});
                continue;
            }
        }

        // Tableau : une ligne d'en-tête, puis la ligne de séparation (`|---|:--:|`).
        if (line.contains(u'|') && index < lines.size() && Table::isSeparator(lines[index])) {
            Table table;
            table.header = Table::cells(line);
            const auto sepCells = Table::cells(lines[index]);
            table.align.reserve(sepCells.size());
            for (const QString& cell : sepCells)
                table.align.emplace_back(Table::alignment(cell));
            ++index;
            while (index < lines.size()) {
                const QStringView nxt = stripSpaceTab(lines[index]);
                if (!nxt.contains(u'|')) break;
                table.rows.emplace_back(Table::cells(nxt));
                ++index;
            }
            out.emplace_back(std::move(table));
            continue;
        }

        // Filet horizontal (`---`, `***`, `___`).
        if (line.size() >= 3 && (line[0] == u'-' || line[0] == u'*' || line[0] == u'_')) {
            const QChar mark = line[0];
            bool allRule = true;
            for (const QChar c : line) {
                if (c != mark && c != u' ') {
                    allRule = false;
                    break;
                }
            }
            if (allRule) {
                out.emplace_back(Rule{});
                continue;
            }
        }

        // Titre (`# …`).
        if (line.startsWith(u'#')) {
            qsizetype level = 0;
            while (level < line.size() && line[level] == u'#')
                ++level;
            out.emplace_back(Heading{static_cast<int>(level), stripSpaceTab(line.sliced(level)).toString()});
            continue;
        }

        // Listes à puces, cases à cocher, listes numérotées.
        const int indent = computeIndent(raw);
        if (line.size() >= 2 && line[1] == u' ' &&
            (line[0] == u'-' || line[0] == u'*' || line[0] == u'+' || line[0] == u'\u2022')) {
            const QStringView content = line.sliced(2);
            if (content.startsWith(u"[ ] ") || content.startsWith(u"[x] ") || content.startsWith(u"[X] ")) {
                const bool done = !content.startsWith(u"[ ]");
                out.emplace_back(Task{indent, done, content.sliced(4).toString()});
            } else {
                const QString marker = (indent % 2 == 0) ? QStringLiteral("•") : QStringLiteral("◦");
                out.emplace_back(Bullet{indent, marker, content.toString()});
            }
            continue;
        }

        const QRegularExpressionMatch ordered = ORDERED_RX.matchView(line);
        if (ordered.hasMatch()) {
            out.emplace_back(Bullet{indent, ordered.captured(1) + u'.',
                                    stripSpaceTab(ordered.capturedView(2)).toString()});
        } else if (line.startsWith(u'>')) {
            out.emplace_back(Quote{stripSpaceTab(line.sliced(1)).toString()});
        } else {
            out.emplace_back(Paragraph{line.toString()});
        }
    }
    return out;
}

std::optional<qsizetype> dollarEnd(QStringView chars, qsizetype start) {
    if (start + 1 >= chars.size() || chars[start + 1].isSpace() || chars[start + 1] == u'$')
        return std::nullopt;
    for (qsizetype j = start + 2; j < chars.size(); ++j) {
        if (chars[j] == u'$' && chars[j - 1] != u'\\') {
            if (chars[j - 1].isSpace() || (j + 1 < chars.size() && chars[j + 1].isDigit()))
                return std::nullopt;
            return j;
        }
    }
    return std::nullopt;
}

std::vector<InlinePiece> split(QStringView chars) {
    std::vector<InlinePiece> pieces;
    QString buffer;
    bool code = false;
    qsizetype i = 0;

    auto flush = [&] {
        if (!buffer.isEmpty()) {
            pieces.emplace_back(InlineMarkdown{std::move(buffer)});
            buffer.clear();
        }
    };

    while (i < chars.size()) {
        const QChar c = chars[i];
        if (c == u'`') {
            code = !code;
        } else if (!code && c == u'\\' && i + 1 < chars.size()) {
            const QChar nxt = chars[i + 1];
            if (nxt == u'(' || nxt == u'[') {
                const QStringView closing = (nxt == u'(') ? u"\\)" : u"\\]";
                const qsizetype end = chars.indexOf(closing, i + 2);
                if (end >= 0) {
                    flush();
                    pieces.emplace_back(
                        InlineMath{chars.sliced(i + 2, end - (i + 2)).toString(), nxt == u'['});
                    i = end + 2;
                    continue;
                }
            }
            if (nxt == u'$') {
                buffer += u"\\$";
                i += 2;
                continue;
            }
        } else if (!code && c == u'$') {
            if (i + 1 < chars.size() && chars[i + 1] == u'$') {
                const qsizetype end = chars.indexOf(u"$$", i + 2);
                if (end >= 0) {
                    flush();
                    pieces.emplace_back(InlineMath{chars.sliced(i + 2, end - (i + 2)).toString(), true});
                    i = end + 2;
                    continue;
                }
            }
            if (const auto end = dollarEnd(chars, i)) {
                flush();
                pieces.emplace_back(InlineMath{chars.sliced(i + 1, *end - (i + 1)).toString(), false});
                i = *end + 1;
                continue;
            }
        }
        buffer += c;
        ++i;
    }
    flush();
    return pieces;
}

QString inlineMarkup(QStringView text) {
    static const QRegularExpression CODE_RX(QStringLiteral(R"(`([^`]+)`)"));
    static const QRegularExpression LINK_RX(
        QStringLiteral(R"(\[([^\]]+)\]\(((?:https?|mailto|file):[^)\s]+)\))"));
    static const QRegularExpression AUTOLINK_RX(QStringLiteral(R"(<((?:https?|mailto):[^>\s]+)>)"));
    static const QRegularExpression BOLD_RX(QStringLiteral(R"((\*\*|__)(?=\S)(.+?)(?<=\S)\1)"));
    static const QRegularExpression ITALIC_RX(
        QStringLiteral(
            R"((?<![*\w])\*(?=\S)([^*\n]+?)(?<=\S)\*(?![*\w])|(?<![_\w])_(?=\S)([^_\n]+?)(?<=\S)_(?![_\w]))"),
        QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression STRIKE_RX(QStringLiteral(R"(~~(?=\S)(.+?)(?<=\S)~~)"));
    static const QRegularExpression LINK_PH_RX(QStringLiteral(R"(\x01(\d+)\x01)"));
    static const QRegularExpression CODE_PH_RX(QStringLiteral(R"(\x00(\d+)\x00)"));

    QString work = text.toString();

    std::vector<QString> codes;
    work = replaceRegex(work, CODE_RX, [&](const QRegularExpressionMatch& m) {
        codes.emplace_back(m.captured(1));
        return QChar(u'\x00') + QString::number(codes.size() - 1) + QChar(u'\x00');
    });

    std::vector<std::pair<QString, QString>> links;
    work = replaceRegex(work, LINK_RX, [&](const QRegularExpressionMatch& m) {
        links.emplace_back(m.captured(1), m.captured(2));
        return QChar(u'\x01') + QString::number(links.size() - 1) + QChar(u'\x01');
    });
    work = replaceRegex(work, AUTOLINK_RX, [&](const QRegularExpressionMatch& m) {
        const QString url = m.captured(1);
        links.emplace_back(url, url);
        return QChar(u'\x01') + QString::number(links.size() - 1) + QChar(u'\x01');
    });

    work.replace(QStringLiteral("\\$"), QStringLiteral("$"));
    work.replace(QStringLiteral("\\*"), QString(QChar(u'\x02')));
    work.replace(QStringLiteral("\\_"), QString(QChar(u'\x03')));

    QString s = escapeHtml(work, false);
    s = replaceRegex(s, BOLD_RX, [](const QRegularExpressionMatch& m) {
        return QStringLiteral("<b>") + m.captured(2) + QStringLiteral("</b>");
    });
    s = replaceRegex(s, ITALIC_RX, [](const QRegularExpressionMatch& m) {
        const QString inner = !m.captured(1).isEmpty() ? m.captured(1) : m.captured(2);
        return QStringLiteral("<i>") + inner + QStringLiteral("</i>");
    });
    s = replaceRegex(s, STRIKE_RX, [](const QRegularExpressionMatch& m) {
        return QStringLiteral("<s>") + m.captured(1) + QStringLiteral("</s>");
    });
    s.replace(QChar(u'\x02'), u'*');
    s.replace(QChar(u'\x03'), u'_');

    s = replaceRegex(s, LINK_PH_RX, [&](const QRegularExpressionMatch& m) {
        const auto idx = static_cast<std::size_t>(m.captured(1).toULongLong());
        const auto& [title, url] = links[idx];
        const QString inner = !title.contains(QChar(u'\x01')) ? inlineMarkup(title) : escapeHtml(title, true);
        return QStringLiteral("<a href=\"") + escapeHtml(url, true) + QStringLiteral("\">") + inner +
               QStringLiteral("</a>");
    });
    s = replaceRegex(s, CODE_PH_RX, [&](const QRegularExpressionMatch& m) {
        const auto idx = static_cast<std::size_t>(m.captured(1).toULongLong());
        return QStringLiteral("<tt>") + escapeHtml(codes[idx], false) + QStringLiteral("</tt>");
    });
    return s;
}

QString plainText(QStringView markdownText) {
    static const QRegularExpression TAG_RX(QStringLiteral(R"(<[^>]+>)"));
    QString s = inlineMarkup(markdownText);
    s.remove(TAG_RX);
    s.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    s.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    s.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return s;
}

} // namespace hello::markdown
