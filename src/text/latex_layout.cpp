#include "text/latex_layout.hpp"

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QPen>
#include <QScreen>
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "text/latex_parser.hpp"

namespace hello::latex {

namespace {

constexpr int MAX_LAYOUT_DEPTH = 64;

struct Style {
    double size = 16.0;
    double base = 16.0;
    bool display = true;
    bool script = false;

    [[nodiscard]] double axis() const { return size * 0.258; }
    [[nodiscard]] double rule() const { return std::max(size * 0.066, 0.7); }

    [[nodiscard]] Style scriptStyle() const { return {std::max(size * 0.7, base * 0.5), base, false, true}; }

    [[nodiscard]] Style fractionStyle() const {
        if (display) return {size, base, false, script};
        return {std::max(size * 0.8, base * 0.5), base, false, script};
    }

    [[nodiscard]] Style textStyle() const { return {size, base, false, script}; }
};

struct PlacedPart {
    LatexBox box;
    double dx = 0.0;
    double dy = 0.0; // vers le haut, comme dans TeX
};

LatexBox emptyBox() {
    return {};
}

void shiftOp(LatexBox::DrawOp& op, double dx, double dyUp) {
    const double dyDown = -dyUp;
    std::visit(
        [dx, dyDown](auto& item) {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, LatexBox::DrawGlyph>) {
                item.pos += QPointF(dx, dyDown);
            } else if constexpr (std::is_same_v<T, LatexBox::DrawRect>) {
                item.rect.translate(dx, dyDown);
            } else if constexpr (std::is_same_v<T, LatexBox::DrawPath>) {
                item.path.translate(dx, dyDown);
            }
        },
        op);
}

LatexBox place(std::vector<PlacedPart> parts, double width) {
    LatexBox out;
    out.width = width;
    double ascent = 0.0;
    double descent = 0.0;
    std::size_t totalOps = 0;
    for (const auto& part : parts) {
        ascent = std::max(ascent, part.box.ascent + part.dy);
        descent = std::max(descent, part.box.descent - part.dy);
        totalOps += part.box.ops.size();
    }
    out.ascent = std::max(ascent, 0.0);
    out.descent = std::max(descent, 0.0);
    out.ops.reserve(totalOps);
    for (auto& part : parts) {
        for (auto& op : part.box.ops) {
            shiftOp(op, part.dx, part.dy);
            out.ops.emplace_back(std::move(op));
        }
    }
    return out;
}

double logicalDpi() {
    if (const QScreen* screen = QGuiApplication::primaryScreen()) {
        const double dpi = screen->logicalDotsPerInchY();
        if (dpi > 0.0) return dpi;
    }
    return 96.0;
}

double fontPixelSize(const QFont& font, double dpi) {
    if (font.pixelSize() > 0) return static_cast<double>(font.pixelSize());
    if (font.pointSizeF() > 0.0) return font.pointSizeF() * dpi / 72.0;
    return 16.0;
}

qsizetype codePointCount(QStringView text) {
    qsizetype count = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate()) ++i;
        ++count;
    }
    return count;
}

bool isBinAfter(AtomClass cls) {
    return cls == AtomClass::Bin || cls == AtomClass::Op || cls == AtomClass::Rel || cls == AtomClass::Open ||
           cls == AtomClass::Punct;
}

// Espaces de TeX entre classes, en dix-huitièmes d'em ; négatif : seulement hors indices et exposants.
int texSpacing(AtomClass left, AtomClass right) {
    if ((left == AtomClass::Ord && right == AtomClass::Op) ||
        (left == AtomClass::Op && right == AtomClass::Ord) ||
        (left == AtomClass::Op && right == AtomClass::Op) ||
        (left == AtomClass::Close && right == AtomClass::Op))
        return 3;
    if (left == AtomClass::Bin || right == AtomClass::Bin) return -4;
    if ((left == AtomClass::Rel && right == AtomClass::Rel) ||
        (left == AtomClass::Open && right == AtomClass::Rel) ||
        (left == AtomClass::Rel && right == AtomClass::Close) ||
        (left == AtomClass::Rel && right == AtomClass::Punct))
        return 0;
    if (left == AtomClass::Rel || right == AtomClass::Rel) return -5;
    if (left == AtomClass::Punct) return -3;
    return 0;
}

QString accentMarkGlyph(QStringView kind) {
    if (kind == u"hat" || kind == u"widehat") return QStringLiteral("ˆ");
    if (kind == u"tilde" || kind == u"widetilde") return QStringLiteral("˜");
    if (kind == u"dot") return QStringLiteral("˙");
    if (kind == u"ddot") return QStringLiteral("¨");
    if (kind == u"check") return QStringLiteral("ˇ");
    if (kind == u"breve") return QStringLiteral("˘");
    if (kind == u"acute") return QStringLiteral("´");
    if (kind == u"grave") return QStringLiteral("`");
    return QStringLiteral("ˆ");
}

class Layouter {
public:
    explicit Layouter(double dpi) : m_dpi(dpi) {}

    [[nodiscard]] bool overflow() const { return m_overflow; }

    QFont makeFont(const QStringList& families, double pixelSize) const {
        QFont f;
        f.setFamilies(families);
        f.setPointSizeF(std::max(pixelSize, 1.0) * 72.0 / m_dpi);
        f.setHintingPreference(QFont::PreferNoHinting);
        return f;
    }

    LatexBox glyphBox(const QString& text, const QStringList& families, double pixelSize) {
        if (text.isEmpty()) return emptyBox();
        const QFont font = makeFont(families, pixelSize);
        const QFontMetricsF fm(font);
        const double width = fm.horizontalAdvance(text);
        const QRectF ink = fm.tightBoundingRect(text);
        const double xh = xHeight(families, pixelSize, fm);
        double ascent = xh;
        double descent = 0.0;
        if (ink.width() > 0.0 && ink.height() > 0.0) {
            ascent = std::max(-ink.top(), xh);
            descent = std::max(ink.bottom(), 0.0);
        }
        LatexBox box;
        box.width = width;
        box.ascent = ascent;
        box.descent = descent;
        box.ops.emplace_back(LatexBox::DrawGlyph{QPointF(0.0, 0.0), text, font, 1.0});
        return box;
    }

    LatexBox mathGlyph(const QString& text, double pixelSize) {
        return glyphBox(text, mathFontFamilies(), pixelSize);
    }

    LatexBox textGlyph(const QString& text, double pixelSize) {
        return glyphBox(text, textFontFamilies(), pixelSize);
    }

    LatexBox layoutNode(const Node& node, const Style& style, int depth = 0) {
        if (depth > MAX_LAYOUT_DEPTH) {
            m_overflow = true;
            return emptyBox();
        }
        return std::visit(
            [&](const auto& n) -> LatexBox {
                using T = std::decay_t<decltype(n)>;
                if constexpr (std::is_same_v<T, AtomNode>) {
                    return mathGlyph(n.text, style.size);
                } else if constexpr (std::is_same_v<T, TextNode>) {
                    return textGlyph(n.text, style.size);
                } else if constexpr (std::is_same_v<T, SpaceNode>) {
                    LatexBox b;
                    b.width = n.em * style.size;
                    return b;
                } else if constexpr (std::is_same_v<T, RowNode>) {
                    return layoutRow(n.nodes, style, false, depth + 1);
                } else if constexpr (std::is_same_v<T, FracNode>) {
                    return layoutFraction(n, style, depth + 1);
                } else if constexpr (std::is_same_v<T, RootNode>) {
                    return layoutRoot(n, style, depth + 1);
                } else if constexpr (std::is_same_v<T, ScriptsNode>) {
                    return layoutScripts(n, style, depth + 1);
                } else if constexpr (std::is_same_v<T, OpNode>) {
                    if (n.isSymbol) {
                        const bool integral = isIntegralSymbol(n.name);
                        const double scale =
                            style.display ? (integral ? 1.75 : 1.45) : (integral ? 1.25 : 1.1);
                        return centeredGlyph(n.name, style.size * scale, style.axis());
                    }
                    return textGlyph(n.name, style.size);
                } else if constexpr (std::is_same_v<T, FencedNode>) {
                    LatexBox content = n.inner ? layoutNode(*n.inner, style, depth + 1) : emptyBox();
                    LatexBox opening = delimiterAround(n.left, content, style);
                    LatexBox closing = delimiterAround(n.right, content, style);
                    const double gap = style.size * 0.04;
                    const double openW = opening.width;
                    const double contentW = content.width;
                    const double totalW = openW + contentW + closing.width + gap * 2.0;
                    std::vector<PlacedPart> parts;
                    parts.reserve(3);
                    parts.push_back({std::move(opening), 0.0, 0.0});
                    parts.push_back({std::move(content), openW + gap, 0.0});
                    parts.push_back({std::move(closing), openW + gap * 2.0 + contentW, 0.0});
                    return place(std::move(parts), totalW);
                } else if constexpr (std::is_same_v<T, AccentNode>) {
                    return layoutAccent(n, style, depth + 1);
                } else if constexpr (std::is_same_v<T, TableNode>) {
                    return layoutTable(n, style, depth + 1);
                } else {
                    return emptyBox();
                }
            },
            node.value);
    }

private:
    double xHeight(const QStringList& families, double pixelSize, const QFontMetricsF& fm) {
        const QString key = families.first() + u':' + QString::number(std::lround(pixelSize * 100.0));
        if (const auto it = m_xHeights.find(key); it != m_xHeights.end()) return it->second;
        const QRectF ink = fm.tightBoundingRect(QStringLiteral("x"));
        const double val = std::max(ink.height() > 0.0 ? -ink.top() : fm.xHeight(), pixelSize * 0.4);
        m_xHeights.emplace(key, val);
        return val;
    }

    LatexBox centeredGlyph(const QString& text, double pixelSize, double axis) {
        LatexBox box = mathGlyph(text, pixelSize);
        const double shift = axis - (box.ascent - box.descent) / 2.0;
        const double w = box.width;
        std::vector<PlacedPart> parts;
        parts.push_back({std::move(box), 0.0, shift});
        return place(std::move(parts), w);
    }

    LatexBox layoutRow(const std::vector<Node>& nodes, const Style& style, bool afterOrd, int depth) {
        std::vector<AtomClass> classes;
        classes.reserve(nodes.size());
        AtomClass previous = afterOrd ? AtomClass::Ord : AtomClass::None;
        for (const Node& node : nodes) {
            AtomClass cls = nodeClass(node);
            if (cls == AtomClass::None) {
                classes.emplace_back(AtomClass::None);
                continue;
            }
            if (cls == AtomClass::Bin && (previous == AtomClass::None || isBinAfter(previous)))
                cls = AtomClass::Ord;
            classes.emplace_back(cls);
            previous = cls;
        }
        for (std::size_t idx = classes.size(); idx > 0; --idx) {
            if (classes[idx - 1] != AtomClass::None) {
                if (classes[idx - 1] == AtomClass::Bin) classes[idx - 1] = AtomClass::Ord;
                break;
            }
        }

        std::vector<PlacedPart> parts;
        parts.reserve(nodes.size());
        double x = 0.0;
        previous = afterOrd ? AtomClass::Ord : AtomClass::None;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            const AtomClass cls = classes[i];
            if (cls != AtomClass::None && previous != AtomClass::None) {
                const int gap = texSpacing(previous, cls);
                if (gap > 0 || !style.script) x += std::abs(gap) / 18.0 * style.size;
            }
            LatexBox box = layoutNode(nodes[i], style, depth);
            const double w = box.width;
            parts.push_back({std::move(box), x, 0.0});
            x += w;
            if (cls != AtomClass::None) previous = cls;
        }
        return place(std::move(parts), x);
    }

    LatexBox layoutFraction(const FracNode& frac, const Style& style, int depth) {
        const Style inner = style.fractionStyle();
        LatexBox top = frac.num ? layoutNode(*frac.num, inner, depth) : emptyBox();
        LatexBox bottom = frac.den ? layoutNode(*frac.den, inner, depth) : emptyBox();
        const double rule = frac.bar ? style.rule() : 0.0;
        const double gap = style.size * (style.display ? 0.16 : 0.11) + (frac.bar ? 0.0 : style.size * 0.1);
        const double pad = style.size * 0.12;
        const double width = std::max(top.width, bottom.width) + pad * 2.0;
        const double up = style.axis() + rule / 2.0 + gap + top.descent;
        const double down = rule / 2.0 + gap + bottom.ascent - style.axis();
        const double topX = (width - top.width) / 2.0;
        const double bottomX = (width - bottom.width) / 2.0;

        std::vector<PlacedPart> parts;
        parts.reserve(3);
        parts.push_back({std::move(top), topX, up});
        if (frac.bar) {
            LatexBox barBox;
            barBox.width = width;
            barBox.ops.emplace_back(
                LatexBox::DrawRect{QRectF(pad * 0.5, -style.axis() - rule / 2.0, width - pad, rule)});
            parts.push_back({std::move(barBox), 0.0, 0.0});
        }
        parts.push_back({std::move(bottom), bottomX, -down});
        return place(std::move(parts), width);
    }

    LatexBox layoutRoot(const RootNode& root, const Style& style, int depth) {
        LatexBox body = root.radicand ? layoutNode(*root.radicand, style, depth) : emptyBox();
        const double rule = style.rule();
        const double s = style.size;
        const double gap = s * (style.display ? 0.16 : 0.1);
        const double top = std::max(body.ascent, s * 0.7) + gap;
        const double bottom = -std::max(body.descent, s * 0.05) - s * 0.04;
        const double sign = s * 0.6;

        std::optional<LatexBox> indexBox;
        if (root.index) {
            const Style idxStyle{std::max(s * 0.5, style.base * 0.45), style.base, false, true};
            indexBox = layoutNode(*root.index, idxStyle, depth);
        }
        const double lead = std::max((indexBox ? indexBox->width : 0.0) - sign * 0.45, 0.0);
        const double height = top - bottom;

        auto pt = [&](double dx, double dy) { return QPointF(lead + dx, -dy); };

        LatexBox shape;
        shape.width = lead + sign + body.width + s * 0.12;
        shape.ascent = top + rule;
        shape.descent = -bottom;

        QPainterPath p1;
        p1.moveTo(pt(s * 0.04, bottom + height * 0.42));
        p1.lineTo(pt(s * 0.16, bottom + height * 0.5));
        shape.ops.emplace_back(LatexBox::DrawPath{std::move(p1), rule});

        QPainterPath p2;
        p2.moveTo(pt(s * 0.16, bottom + height * 0.5));
        p2.lineTo(pt(sign * 0.5, bottom));
        shape.ops.emplace_back(LatexBox::DrawPath{std::move(p2), rule * 1.9});

        QPainterPath p3;
        p3.moveTo(pt(sign * 0.5, bottom));
        p3.lineTo(pt(sign, top + rule / 2.0));
        p3.lineTo(pt(sign + body.width + s * 0.1, top + rule / 2.0));
        shape.ops.emplace_back(LatexBox::DrawPath{std::move(p3), rule});

        const double totalW = shape.width;
        std::vector<PlacedPart> parts;
        parts.reserve(3);
        parts.push_back({std::move(shape), 0.0, 0.0});
        parts.push_back({std::move(body), lead + sign + s * 0.04, 0.0});
        if (indexBox) {
            const double idxX = std::max(lead + sign * 0.45 - indexBox->width, 0.0);
            const double idxY = bottom + height * 0.56 + indexBox->descent;
            parts.push_back({std::move(*indexBox), idxX, idxY});
        }
        return place(std::move(parts), totalW);
    }

    LatexBox layoutScripts(const ScriptsNode& sc, const Style& style, int depth) {
        const Style small = style.scriptStyle();
        const double s = style.size;
        const auto* baseOp = sc.base ? std::get_if<OpNode>(&sc.base->value) : nullptr;

        // Bornes dessus et dessous (∑, lim) en display.
        if (baseOp && baseOp->limits && style.display) {
            LatexBox op = layoutNode(*sc.base, style, depth);
            std::optional<LatexBox> upper =
                sc.sup ? std::optional(layoutNode(*sc.sup, small, depth)) : std::nullopt;
            std::optional<LatexBox> lower =
                sc.sub ? std::optional(layoutNode(*sc.sub, small, depth)) : std::nullopt;
            const double width = std::max({op.width, upper ? upper->width : 0.0, lower ? lower->width : 0.0});
            const double opAsc = op.ascent;
            const double opDesc = op.descent;
            const double opX = (width - op.width) / 2.0;
            std::vector<PlacedPart> parts;
            parts.reserve(3);
            parts.push_back({std::move(op), opX, 0.0});
            if (upper) {
                const double ux = (width - upper->width) / 2.0;
                const double uy = opAsc + s * 0.12 + upper->descent;
                parts.push_back({std::move(*upper), ux, uy});
            }
            if (lower) {
                const double lx = (width - lower->width) / 2.0;
                const double ly = -(opDesc + s * 0.1 + lower->ascent);
                parts.push_back({std::move(*lower), lx, ly});
            }
            return place(std::move(parts), width);
        }

        LatexBox box = sc.base ? layoutNode(*sc.base, style, depth) : emptyBox();
        std::optional<LatexBox> upper =
            sc.sup ? std::optional(layoutNode(*sc.sup, small, depth)) : std::nullopt;
        std::optional<LatexBox> lower =
            sc.sub ? std::optional(layoutNode(*sc.sub, small, depth)) : std::nullopt;

        double up = std::max(s * 0.36, box.ascent - s * 0.28);
        double down = std::max(s * 0.2, box.descent + (box.descent > s * 0.3 ? s * 0.05 : 0.0));
        if (upper) up = std::max(up, upper->descent + s * 0.12);
        if (lower) down = std::max(down, lower->ascent - s * 0.4);
        if (upper && lower) {
            const double clash = s * 0.18 - ((up - upper->descent) - (lower->ascent - down));
            if (clash > 0.0) down += clash;
        }

        // Les intégrales penchent : leur exposant part plus loin que leur indice.
        const double supKern =
            (baseOp && baseOp->isSymbol && isIntegralSymbol(baseOp->name)) ? s * 0.12 : 0.0;
        const double x = box.width + s * 0.04;
        const double upperW = upper ? upper->width : 0.0;
        const double lowerW = lower ? lower->width : 0.0;
        const double width = x + std::max(upperW + supKern, lowerW - supKern * 0.6) + s * 0.04;

        std::vector<PlacedPart> parts;
        parts.reserve(3);
        parts.push_back({std::move(box), 0.0, 0.0});
        if (upper) parts.push_back({std::move(*upper), x + supKern, up});
        if (lower) parts.push_back({std::move(*lower), x - supKern * 0.6, -down});
        return place(std::move(parts), width);
    }

    LatexBox layoutAccent(const AccentNode& acc, const Style& style, int depth) {
        LatexBox box = acc.base ? layoutNode(*acc.base, style, depth) : emptyBox();
        const double s = style.size;
        const double rule = style.rule();

        double skew = 0.0;
        if (acc.base) {
            if (const auto* atom = std::get_if<AtomNode>(&acc.base->value);
                atom && atom->cls == AtomClass::Ord && codePointCount(atom->text) == 1) {
                skew = s * 0.06;
            }
        }

        const double boxW = box.width;
        const double boxAsc = box.ascent;
        const double boxDesc = box.descent;

        if (acc.kind == u"bar" || acc.kind == u"overline") {
            const double inset = (acc.kind == u"bar") ? boxW * 0.08 : 0.0;
            const double y = boxAsc + s * 0.1;
            LatexBox barBox;
            barBox.width = boxW;
            barBox.ascent = y + rule;
            barBox.ops.emplace_back(
                LatexBox::DrawRect{QRectF(inset + skew, -y - rule, boxW - inset * 2.0, rule)});
            std::vector<PlacedPart> parts;
            parts.push_back({std::move(box), 0.0, 0.0});
            parts.push_back({std::move(barBox), 0.0, 0.0});
            return place(std::move(parts), boxW);
        }

        if (acc.kind == u"underline") {
            const double y = -boxDesc - s * 0.12;
            LatexBox underBox;
            underBox.width = boxW;
            underBox.descent = -y + rule;
            underBox.ops.emplace_back(LatexBox::DrawRect{QRectF(0.0, -y, boxW, rule)});
            std::vector<PlacedPart> parts;
            parts.push_back({std::move(box), 0.0, 0.0});
            parts.push_back({std::move(underBox), 0.0, 0.0});
            return place(std::move(parts), boxW);
        }

        if (acc.kind == u"vec" || acc.kind == u"overrightarrow") {
            const double y = boxAsc + s * 0.16;
            const double width = std::max(boxW, s * 0.45);
            const double x0 = (boxW - width) / 2.0 + skew;
            const double x1 = x0 + width;
            const double yy = -y;

            QPainterPath arrow;
            arrow.moveTo(x0, yy);
            arrow.lineTo(x1, yy);
            arrow.moveTo(x1 - s * 0.12, yy - s * 0.08);
            arrow.lineTo(x1, yy);
            arrow.lineTo(x1 - s * 0.12, yy + s * 0.08);

            LatexBox arrowBox;
            arrowBox.width = width;
            arrowBox.ascent = y + s * 0.1;
            arrowBox.ops.emplace_back(LatexBox::DrawPath{std::move(arrow), rule});

            std::vector<PlacedPart> parts;
            parts.push_back({std::move(box), 0.0, 0.0});
            parts.push_back({std::move(arrowBox), 0.0, 0.0});
            return place(std::move(parts), boxW);
        }

        const QString markText = accentMarkGlyph(acc.kind);
        const QFont font = makeFont(mathFontFamilies(), s);
        const QFontMetricsF fm(font);
        const QRectF ink = fm.tightBoundingRect(markText);
        const bool hasInk = ink.width() > 0.0 && ink.height() > 0.0;
        const double minY = hasInk ? -ink.bottom() : 0.0;
        const double maxY = hasInk ? -ink.top() : 0.0;
        const double inkW = hasInk ? ink.width() : 0.0;
        const double markAdvance = fm.horizontalAdvance(markText);

        const double stretch =
            acc.kind.startsWith(u"wide") ? std::max(boxW * 0.9 / std::max(inkW, 1.0), 1.0) : 1.0;
        const double dy = boxAsc + s * 0.06 - minY;
        const double width = markAdvance * stretch;

        LatexBox markBox;
        markBox.width = width;
        markBox.ascent = dy + maxY;
        markBox.ops.emplace_back(
            LatexBox::DrawGlyph{QPointF((boxW - width) / 2.0 + skew, -dy), markText, font, stretch});

        std::vector<PlacedPart> parts;
        parts.push_back({std::move(box), 0.0, 0.0});
        parts.push_back({std::move(markBox), 0.0, 0.0});
        return place(std::move(parts), boxW);
    }

    LatexBox delimiterAround(const QString& d, const LatexBox& content, const Style& style) {
        const double h =
            2.0 * std::max(content.ascent - style.axis(), content.descent + style.axis()) + style.size * 0.12;
        return layoutDelimiter(d, h, style);
    }

    LatexBox layoutDelimiter(const QString& d, double height, const Style& style) {
        if (d.isEmpty()) {
            LatexBox b;
            b.width = style.size * 0.06;
            return b;
        }
        const double s = style.size;
        if (height <= s * 1.15) return centeredGlyph(d, s, style.axis());

        const double rule = style.rule() * 1.1;
        const double width = s * ((d == u"{" || d == u"}") ? 0.5 : (d == u"|" || d == u"‖") ? 0.3 : 0.4);
        const double half = height / 2.0;
        const double axis = style.axis();

        const double top = -axis - half;
        const double bottom = -axis + half;
        const double mid = -axis;

        QPainterPath path;
        double stroke = rule;

        if (d == u"(" || d == u")") {
            const double right = width * 0.82;
            const double outer = width * 0.12;
            path.moveTo(right, top);
            path.quadTo(2.0 * outer - right, mid, right, bottom);
            path.quadTo(2.0 * (outer + rule * 1.2) - right, mid, right, top);
            path.closeSubpath();
            stroke = 0.0; // rempli
        } else if (d == u"[" || d == u"]" || d == u"⌊" || d == u"⌋" || d == u"⌈" || d == u"⌉") {
            const double stem = width * 0.3;
            path.moveTo(stem, top);
            path.lineTo(stem, bottom);
            if (d != u"⌈" && d != u"⌉") {
                path.moveTo(stem, bottom);
                path.lineTo(width * 0.85, bottom);
            }
            if (d != u"⌊" && d != u"⌋") {
                path.moveTo(stem, top);
                path.lineTo(width * 0.85, top);
            }
        } else if (d == u"{" || d == u"}") {
            const double right = width * 0.85;
            const double stem = width * 0.5;
            const double tip = width * 0.12;
            const double r = std::min(s * 0.18, half * 0.3);
            path.moveTo(right, top);
            path.quadTo(stem, top, stem, top + r);
            path.lineTo(stem, mid - r);
            path.quadTo(stem, mid, tip, mid);
            path.quadTo(stem, mid, stem, mid + r);
            path.lineTo(stem, bottom - r);
            path.quadTo(stem, bottom, right, bottom);
        } else if (d == u"⟨" || d == u"⟩") {
            path.moveTo(width * 0.8, top);
            path.lineTo(width * 0.2, mid);
            path.lineTo(width * 0.8, bottom);
        } else if (d == u"‖") {
            for (const double stem : {width * 0.3, width * 0.7}) {
                path.moveTo(stem, top);
                path.lineTo(stem, bottom);
            }
        } else {
            path.moveTo(width / 2.0, top);
            path.lineTo(width / 2.0, bottom);
        }

        // Les délimiteurs de droite sont ceux de gauche en miroir.
        if (d == u")" || d == u"]" || d == u"}" || d == u"⟩" || d == u"⌋" || d == u"⌉") {
            QTransform mirror;
            mirror.translate(width, 0.0);
            mirror.scale(-1.0, 1.0);
            path = mirror.map(path);
        }

        LatexBox box;
        box.width = width;
        box.ascent = axis + half;
        box.descent = half - axis;
        box.ops.emplace_back(LatexBox::DrawPath{std::move(path), stroke});
        return box;
    }

    LatexBox layoutTable(const TableNode& tbl, const Style& style, int depth) {
        const Style inner = style.textStyle();
        const double s = style.size;
        std::size_t count = 0;
        for (const auto& r : tbl.rows)
            count = std::max(count, r.size());
        if (count == 0) return emptyBox();

        const bool aligned = (tbl.columnGap == 0.0) && (tbl.align.size() > 1);

        std::vector<std::vector<LatexBox>> boxes;
        boxes.reserve(tbl.rows.size());
        for (const auto& cells : tbl.rows) {
            std::vector<LatexBox> line;
            line.reserve(count);
            for (std::size_t col = 0; col < count; ++col) {
                if (col >= cells.size()) {
                    line.emplace_back(emptyBox());
                    continue;
                }
                const Node& cell = cells[col];
                if (aligned && (col % 2 == 1)) {
                    if (const auto* rn = std::get_if<RowNode>(&cell.value)) {
                        line.emplace_back(layoutRow(rn->nodes, inner, true, depth));
                    } else {
                        // Une seule cellule non-RowNode : appliquer l'espacement après Ord.
                        const AtomClass cls = nodeClass(cell);
                        double lead = 0.0;
                        if (cls != AtomClass::None) {
                            const int gap = texSpacing(AtomClass::Ord, cls);
                            if (gap > 0 || !inner.script) lead = std::abs(gap) / 18.0 * inner.size;
                        }
                        LatexBox b = layoutNode(cell, inner, depth);
                        if (lead > 0.0) {
                            const double totalW = lead + b.width;
                            std::vector<PlacedPart> p;
                            p.push_back({std::move(b), lead, 0.0});
                            line.emplace_back(place(std::move(p), totalW));
                        } else {
                            line.emplace_back(std::move(b));
                        }
                    }
                } else {
                    line.emplace_back(layoutNode(cell, inner, depth));
                }
            }
            boxes.emplace_back(std::move(line));
        }

        std::vector<double> widths(count, 0.0);
        for (std::size_t c = 0; c < count; ++c) {
            for (const auto& line : boxes)
                widths[c] = std::max(widths[c], line[c].width);
        }

        std::vector<double> ascents(boxes.size(), s * 0.72);
        std::vector<double> descents(boxes.size(), s * 0.28);
        for (std::size_t r = 0; r < boxes.size(); ++r) {
            for (const auto& b : boxes[r]) {
                ascents[r] = std::max(ascents[r], b.ascent);
                descents[r] = std::max(descents[r], b.descent);
            }
        }

        const bool isCasesAlign =
            tbl.align.size() == 2 && tbl.align[0] == CellAlign::Left && tbl.align[1] == CellAlign::Left;
        const double rowGap = s * ((aligned || isCasesAlign) ? 0.4 : 0.32);

        double height = 0.0;
        for (std::size_t r = 0; r < boxes.size(); ++r)
            height += ascents[r] + descents[r];
        if (boxes.size() > 1) height += rowGap * static_cast<double>(boxes.size() - 1);

        std::vector<double> gaps(count, 0.0);
        for (std::size_t c = 1; c < count; ++c) {
            if (aligned)
                gaps[c] = (c % 2 == 0) ? s * 1.6 : 0.0;
            else
                gaps[c] = tbl.columnGap * s;
        }

        LatexBox opening = layoutDelimiter(tbl.left, height + s * 0.2, style);
        LatexBox closing = layoutDelimiter(tbl.right, height + s * 0.2, style);
        const double pad = (tbl.left.isEmpty() && tbl.right.isEmpty()) ? 0.0 : s * 0.12;
        const double openW = opening.width;
        const double closeW = closing.width;

        std::vector<PlacedPart> parts;
        parts.reserve(boxes.size() * count + 2);
        parts.push_back({std::move(opening), 0.0, 0.0});

        double y = style.axis() + height / 2.0;
        for (std::size_t r = 0; r < boxes.size(); ++r) {
            y -= ascents[r];
            double x = openW + pad;
            for (std::size_t c = 0; c < count; ++c) {
                x += gaps[c];
                LatexBox& box = boxes[r][c];
                const CellAlign mode = c < tbl.align.size()
                                           ? tbl.align[c]
                                           : (tbl.align.empty() ? CellAlign::Center : tbl.align.back());
                double dx = 0.0;
                if (mode == CellAlign::Center)
                    dx = (widths[c] - box.width) / 2.0;
                else if (mode == CellAlign::Right)
                    dx = widths[c] - box.width;
                parts.push_back({std::move(box), x + dx, y});
                x += widths[c];
            }
            y -= descents[r] + rowGap;
        }

        double contentWidth = 0.0;
        for (std::size_t c = 0; c < count; ++c)
            contentWidth += widths[c] + gaps[c];
        parts.push_back({std::move(closing), openW + pad * 2.0 + contentWidth, 0.0});
        return place(std::move(parts), openW + pad * 2.0 + contentWidth + closeW);
    }

    double m_dpi = 96.0;
    bool m_overflow = false;
    std::unordered_map<QString, double> m_xHeights;
};

} // namespace

QStringList mathFontFamilies() {
    return {QStringLiteral("STIX Two Math"), QStringLiteral("Latin Modern Math"),
            QStringLiteral("DejaVu Math TeX Gyre"), QStringLiteral("Noto Sans Math"),
            QStringLiteral("serif")};
}

QStringList textFontFamilies() {
    return {QStringLiteral("STIX Two Text"), QStringLiteral("Latin Modern Roman"),
            QStringLiteral("DejaVu Serif"), QStringLiteral("serif")};
}

void LatexBox::paint(QPainter& painter, double x, double baselineY) const {
    if (ops.empty()) return;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    const QColor ink = painter.pen().color();
    painter.translate(x, baselineY);

    for (const DrawOp& op : ops) {
        std::visit(
            [&](const auto& item) {
                using T = std::decay_t<decltype(item)>;
                if constexpr (std::is_same_v<T, DrawGlyph>) {
                    painter.setPen(ink);
                    painter.setFont(item.font);
                    if (std::abs(item.scaleX - 1.0) > 1e-4) {
                        painter.save();
                        painter.translate(item.pos);
                        painter.scale(item.scaleX, 1.0);
                        painter.drawText(QPointF(0.0, 0.0), item.text);
                        painter.restore();
                    } else {
                        painter.drawText(item.pos, item.text);
                    }
                } else if constexpr (std::is_same_v<T, DrawRect>) {
                    painter.fillRect(item.rect, ink);
                } else if constexpr (std::is_same_v<T, DrawPath>) {
                    if (item.strokeWidth > 0.0) {
                        QPen pen(ink, item.strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
                        painter.setPen(pen);
                        painter.setBrush(Qt::NoBrush);
                    } else {
                        painter.setPen(Qt::NoPen);
                        painter.setBrush(ink);
                    }
                    painter.drawPath(item.path);
                }
            },
            op);
    }

    painter.restore();
}

LatexBox layout(QStringView source, const QFont& baseFont, bool display) {
    const QString trimmed = source.trimmed().toString();
    if (trimmed.isEmpty()) return emptyBox();

    const double dpi = logicalDpi();
    const double px = fontPixelSize(baseFont, dpi);
    Layouter layouter(dpi);

    auto makeFallback = [&]() {
        QFont mono = baseFont;
        mono.setPointSizeF(std::max(px, 1.0) * 72.0 / dpi);
        mono.setHintingPreference(QFont::PreferNoHinting);
        const QFontMetricsF fm(mono);
        LatexBox fb;
        fb.width = std::max(fm.horizontalAdvance(trimmed), 1.0);
        fb.ascent = std::max(fm.ascent(), px * 0.7);
        fb.descent = std::max(fm.descent(), 0.0);
        fb.fallback = true;
        fb.ops.emplace_back(LatexBox::DrawGlyph{QPointF(0.0, 0.0), trimmed, mono, 1.0});
        return fb;
    };

    const ParseResult parsed = parse(source);
    if (parsed.overflow) return makeFallback();

    LatexBox box = layouter.layoutNode(parsed.root, Style{px, px, display, false});
    if (layouter.overflow() || box.width <= 0.0) return makeFallback();
    return box;
}

} // namespace hello::latex
