#include "features/shell/terminal_buffer.hpp"

#include <QColor>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace hello {

namespace {

// Palette 16 couleurs de hello/term.py (le noir ANSI reste lisible sur fond sombre).
constexpr auto PALETTE_FLOAT = std::to_array<std::array<double, 3>>({
    {0.36, 0.38, 0.44},
    {1.00, 0.37, 0.43},
    {0.35, 0.97, 0.56},
    {0.95, 0.98, 0.62},
    {0.34, 0.78, 1.00},
    {1.00, 0.42, 0.76},
    {0.60, 0.93, 1.00},
    {0.82, 0.82, 0.86},
    {0.48, 0.50, 0.55},
    {1.00, 0.54, 0.54},
    {0.49, 1.00, 0.66},
    {1.00, 0.96, 0.54},
    {0.49, 0.83, 1.00},
    {1.00, 0.57, 0.87},
    {0.72, 0.96, 1.00},
    {1.00, 1.00, 1.00},
});

constexpr auto CUBE_STEPS = std::to_array<std::uint8_t>({0, 95, 135, 175, 215, 255});

QString escapeHtml(QStringView text) {
    QString out;
    out.reserve(text.size());
    for (const QChar ch : text) {
        switch (ch.unicode()) {
        case '&':
            out.append(QLatin1String("&amp;"));
            break;
        case '<':
            out.append(QLatin1String("&lt;"));
            break;
        case '>':
            out.append(QLatin1String("&gt;"));
            break;
        case '"':
            out.append(QLatin1String("&quot;"));
            break;
        default:
            out.append(ch);
            break;
        }
    }
    return out;
}

QString dimHex(const QString& hex) {
    const QColor c(hex);
    if (!c.isValid()) return hex;
    return QStringLiteral("rgba(%1,%2,%3,0.55)").arg(c.red()).arg(c.green()).arg(c.blue());
}

} // namespace

TermRgb termColorRgb(const TermColor& tint) {
    if (const auto* rgb = std::get_if<TermRgb>(&tint)) return *rgb;
    const auto* idx = std::get_if<int>(&tint);
    if (!idx) return {255, 255, 255};
    const int n = std::clamp(*idx, 0, 255);
    if (n < 16) {
        const auto& c = PALETTE_FLOAT[static_cast<std::size_t>(n)];
        return {static_cast<std::uint8_t>(std::lround(c[0] * 255.0)),
                static_cast<std::uint8_t>(std::lround(c[1] * 255.0)),
                static_cast<std::uint8_t>(std::lround(c[2] * 255.0))};
    }
    if (n < 232) {
        const int v = n - 16;
        return {CUBE_STEPS[static_cast<std::size_t>(v / 36)],
                CUBE_STEPS[static_cast<std::size_t>((v / 6) % 6)],
                CUBE_STEPS[static_cast<std::size_t>(v % 6)]};
    }
    const auto level = static_cast<std::uint8_t>(8 + (n - 232) * 10);
    return {level, level, level};
}

QString termColorHex(const TermColor& tint) {
    const TermRgb rgb = termColorRgb(tint);
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", rgb[0], rgb[1], rgb[2]);
    return QString::fromLatin1(buf);
}

TerminalBuffer::TerminalBuffer() {
    m_lines.emplace_back();
}

bool TerminalBuffer::isEmpty() const {
    return m_lines.size() == 1 && m_lines[0].empty();
}

QString TerminalBuffer::plainText() const {
    QString out;
    for (std::size_t i = 0; i < m_lines.size(); ++i) {
        if (i > 0) out.append(u'\n');
        for (const TermSegment& seg : m_lines[i])
            out.append(seg.text);
    }
    return out;
}

QString TerminalBuffer::toRichText(const QString& defaultFgHex, const QString& defaultBgHex) const {
    QString out = QStringLiteral("<pre style=\"margin:0;white-space:pre-wrap;\">");
    const TermStyle plain{};
    for (std::size_t i = 0; i < m_lines.size(); ++i) {
        if (i > 0) out.append(u'\n');
        for (const TermSegment& seg : m_lines[i]) {
            const QString escaped = escapeHtml(seg.text);
            if (seg.style == plain) {
                out.append(escaped);
                continue;
            }
            QString fg =
                std::holds_alternative<std::monostate>(seg.style.fg) ? QString() : termColorHex(seg.style.fg);
            QString bg =
                std::holds_alternative<std::monostate>(seg.style.bg) ? QString() : termColorHex(seg.style.bg);
            if (seg.style.inverse) {
                QString nextFg = bg.isEmpty() ? defaultBgHex : bg;
                QString nextBg = fg.isEmpty() ? defaultFgHex : fg;
                fg = std::move(nextFg);
                bg = std::move(nextBg);
            }
            QString css;
            if (seg.style.dim)
                css += QStringLiteral("color:%1;").arg(dimHex(fg.isEmpty() ? defaultFgHex : fg));
            else if (!fg.isEmpty())
                css += QStringLiteral("color:%1;").arg(fg);
            if (!bg.isEmpty()) css += QStringLiteral("background-color:%1;").arg(bg);
            if (seg.style.bold) css += QStringLiteral("font-weight:bold;");
            if (seg.style.italic) css += QStringLiteral("font-style:italic;");
            if (seg.style.underline) css += QStringLiteral("text-decoration:underline;");
            if (css.isEmpty()) {
                out.append(escaped);
            } else {
                out.append(QStringLiteral("<span style=\"%1\">%2</span>").arg(css, escaped));
            }
        }
    }
    out.append(QLatin1String("</pre>"));
    return out;
}

void TerminalBuffer::clear() {
    m_lines.clear();
    m_lines.emplace_back();
    m_style = TermStyle{};
    m_pending.clear();
    m_carriageReturn = false;
    ++m_version;
}

void TerminalBuffer::flush(QStringView text) {
    if (text.isEmpty()) return;
    if (m_carriageReturn) {
        m_lines.back().clear();
        m_carriageReturn = false;
    }
    auto& line = m_lines.back();
    if (!line.empty() && line.back().style == m_style) {
        line.back().text.append(text);
    } else {
        line.push_back(TermSegment{text.toString(), m_style});
    }
}

void TerminalBuffer::feed(QStringView chunk) {
    const QString data = m_pending + chunk.toString();
    m_pending.clear();
    QString text;
    qsizetype i = 0;
    const qsizetype n = data.size();

    while (i < n) {
        const QChar ch = data[i];
        if (ch == u'\x1b') {
            flush(text);
            text.clear();
            const std::optional<qsizetype> end = escapeEnd(data, i);
            if (!end) {
                m_pending = data.mid(i);
                break;
            }
            const QStringView seq = QStringView(data).mid(i, *end - i);
            if (seq.startsWith(QLatin1String("\x1b[")) && seq.size() >= 3) {
                const QChar finalChar = seq.back();
                const QStringView params = seq.mid(2, seq.size() - 3);
                if (finalChar == u'm')
                    applySgr(params);
                else if (finalChar == u'K')
                    eraseLine(params);
                else if (finalChar == u'J' && params.contains(u'2')) {
                    m_lines.clear();
                    m_lines.emplace_back();
                }
            }
            i = *end;
            continue;
        }
        if (ch == u'\n') {
            flush(text);
            text.clear();
            m_carriageReturn = false;
            m_lines.emplace_back();
            if (m_lines.size() > MAX_LINES) {
                const auto excess = static_cast<std::ptrdiff_t>(m_lines.size() - MAX_LINES);
                m_lines.erase(m_lines.begin(), m_lines.begin() + excess);
            }
        } else if (ch == u'\r') {
            flush(text);
            text.clear();
            if (i + 1 < n && data[i + 1] == u'\n') {
                // \r\n : simple fin de ligne
            } else {
                m_carriageReturn = true;
            }
        } else if (ch == u'\x07' || ch == u'\x08' || ch == u'\x0e' || ch == u'\x0f') {
            // Ignoré
        } else {
            text.append(ch);
        }
        ++i;
    }
    flush(text);
    ++m_version;
}

std::optional<qsizetype> TerminalBuffer::escapeEnd(QStringView s, qsizetype start) {
    qsizetype i = start + 1;
    if (i >= s.size()) return std::nullopt;
    if (s[i] == u'[') {
        ++i;
        while (i < s.size()) {
            const ushort code = s[i].unicode();
            if (code >= 0x40 && code <= 0x7E) return i + 1;
            ++i;
        }
        return std::nullopt;
    }
    if (s[i] == u']') {
        while (i < s.size()) {
            if (s[i] == u'\x07') return i + 1;
            if (s[i] == u'\x1b' && i + 1 < s.size() && s[i + 1] == u'\\') return i + 2;
            ++i;
        }
        return std::nullopt;
    }
    return i + 1;
}

void TerminalBuffer::eraseLine(QStringView params) {
    if (params.isEmpty() || params == QLatin1String("0") || params == QLatin1String("2")) {
        if (m_carriageReturn || params == QLatin1String("2")) m_lines.back().clear();
    }
}

void TerminalBuffer::applySgr(QStringView params) {
    std::vector<int> codes;
    if (params.isEmpty()) {
        codes.push_back(0);
    } else {
        qsizetype pos = 0;
        while (pos <= params.size()) {
            const qsizetype sep = params.indexOf(u';', pos);
            const QStringView part = sep < 0 ? params.mid(pos) : params.mid(pos, sep - pos);
            bool ok = false;
            const int val = part.toInt(&ok);
            codes.push_back(ok ? val : 0);
            if (sep < 0) break;
            pos = sep + 1;
        }
    }

    TermStyle s = m_style;
    for (std::size_t i = 0; i < codes.size(); ++i) {
        const int c = codes[i];
        if (c == 0) {
            s = TermStyle{};
        } else if (c == 1) {
            s.bold = true;
        } else if (c == 2) {
            s.dim = true;
        } else if (c == 3) {
            s.italic = true;
        } else if (c == 4) {
            s.underline = true;
        } else if (c == 7) {
            s.inverse = true;
        } else if (c == 22) {
            s.bold = false;
            s.dim = false;
        } else if (c == 23) {
            s.italic = false;
        } else if (c == 24) {
            s.underline = false;
        } else if (c == 27) {
            s.inverse = false;
        } else if (c >= 30 && c <= 37) {
            s.fg = c - 30;
        } else if (c >= 90 && c <= 97) {
            s.fg = c - 90 + 8;
        } else if (c == 39) {
            s.fg = std::monostate{};
        } else if (c >= 40 && c <= 47) {
            s.bg = c - 40;
        } else if (c >= 100 && c <= 107) {
            s.bg = c - 100 + 8;
        } else if (c == 49) {
            s.bg = std::monostate{};
        } else if (c == 38 || c == 48) {
            TermColor tint{};
            if (i + 2 < codes.size() && codes[i + 1] == 5) {
                tint = codes[i + 2];
                i += 2;
            } else if (i + 4 < codes.size() && codes[i + 1] == 2) {
                tint = TermRgb{static_cast<std::uint8_t>(std::clamp(codes[i + 2], 0, 255)),
                               static_cast<std::uint8_t>(std::clamp(codes[i + 3], 0, 255)),
                               static_cast<std::uint8_t>(std::clamp(codes[i + 4], 0, 255))};
                i += 4;
            }
            if (c == 38)
                s.fg = tint;
            else
                s.bg = tint;
        }
    }
    m_style = s;
}

} // namespace hello
