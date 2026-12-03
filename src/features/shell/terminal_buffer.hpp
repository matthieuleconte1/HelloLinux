#pragma once

#include <QString>
#include <QStringView>
#include <array>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

namespace hello {

using TermRgb = std::array<std::uint8_t, 3>;
using TermColor = std::variant<std::monostate, int, TermRgb>;

struct TermStyle {
    TermColor fg{};
    TermColor bg{};
    bool bold = false;
    bool dim = false;
    bool italic = false;
    bool underline = false;
    bool inverse = false;

    bool operator==(const TermStyle&) const = default;
};

struct TermSegment {
    QString text;
    TermStyle style;
};

// Convertit une couleur ANSI (index 0..255 ou RGB) en composantes 0..255 ou chaîne #rrggbb.
TermRgb termColorRgb(const TermColor& tint);
QString termColorHex(const TermColor& tint);

// Interprète les séquences ANSI d'un PTY en lignes de segments stylés (port de hello/term.py).
class TerminalBuffer {
public:
    static constexpr std::size_t MAX_LINES = 4000;

    TerminalBuffer();

    bool isEmpty() const;
    QString plainText() const;
    QString toRichText(const QString& defaultFgHex = QStringLiteral("#ffffff"),
                       const QString& defaultBgHex = QStringLiteral("#181818")) const;
    const std::vector<std::vector<TermSegment>>& lines() const { return m_lines; }
    int version() const { return m_version; }

    void feed(QStringView chunk);
    void clear();

private:
    static std::optional<qsizetype> escapeEnd(QStringView s, qsizetype start);
    void flush(QStringView text);
    void eraseLine(QStringView params);
    void applySgr(QStringView params);

    std::vector<std::vector<TermSegment>> m_lines;
    TermStyle m_style;
    QString m_pending;
    bool m_carriageReturn = false;
    int m_version = 0;
};

} // namespace hello
