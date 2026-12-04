#include "text/markdown_view.hpp"

#include <QClipboard>
#include <QCursor>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QScreen>
#include <QtQml>
#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "core/application_context.hpp"
#include "text/latex_parser.hpp"

namespace hello {

void registerText(ApplicationContext& ctx) {
    auto& cache = ctx.addService(std::make_unique<text::LatexCache>());
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "LatexCache", &cache);
    qmlRegisterType<text::MarkdownBlocksModel>("Hello.Core", 1, 0, "MarkdownBlocksModel");
    qmlRegisterType<text::FormulaItem>("Hello.Core", 1, 0, "FormulaItem");
    qmlRegisterType<text::RichTextItem>("Hello.Core", 1, 0, "RichTextItem");
    qmlRegisterType<text::MarkdownTableItem>("Hello.Core", 1, 0, "MarkdownTableItem");
}

} // namespace hello

namespace hello::text {

namespace {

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

QFont makePixelFont(const QStringList& families, double pixelSize, bool bold = false, bool italic = false) {
    QFont f;
    if (!families.isEmpty()) f.setFamilies(families);
    const double dpi = logicalDpi();
    f.setPointSizeF(std::max(pixelSize, 1.0) * 72.0 / dpi);
    f.setBold(bold);
    f.setItalic(italic);
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}

QFont makeSingleFamilyFont(const QString& family, double pixelSize, bool bold = false, bool italic = false) {
    QStringList families;
    if (!family.isEmpty()) families.append(family);
    return makePixelFont(families, pixelSize, bold, italic);
}

void copyToClipboard(const QString& text) {
    if (QClipboard* cb = QGuiApplication::clipboard()) cb->setText(text);
}

QString unescapeEntities(QStringView s) {
    QString out;
    out.reserve(s.size());
    qsizetype i = 0;
    while (i < s.size()) {
        if (s[i] == u'&') {
            if (s.sliced(i).startsWith(u"&lt;")) {
                out += u'<';
                i += 4;
                continue;
            }
            if (s.sliced(i).startsWith(u"&gt;")) {
                out += u'>';
                i += 4;
                continue;
            }
            if (s.sliced(i).startsWith(u"&amp;")) {
                out += u'&';
                i += 5;
                continue;
            }
            if (s.sliced(i).startsWith(u"&quot;")) {
                out += u'"';
                i += 6;
                continue;
            }
            if (s.sliced(i).startsWith(u"&#x27;")) {
                out += u'\'';
                i += 6;
                continue;
            }
        }
        out += s[i++];
    }
    return out;
}

struct InlineToken {
    enum class Kind { Text, Space, Newline, Formula };
    Kind kind = Kind::Text;
    QString text;
    QFont font;
    double width = 0.0;
    double ascent = 0.0;
    double descent = 0.0;
    bool strikeout = false;
    bool isCode = false;
    bool isLink = false;
    QString linkUrl;
    QString formulaSource; // renseigné pour toute formule (Unicode simple ou composée)
    latex::LatexBox box;
};

struct PlacedToken {
    const InlineToken* token = nullptr;
    double x = 0.0;
};

struct WrappedLine {
    std::vector<PlacedToken> tokens;
    double width = 0.0;
    double ascent = 0.0;
    double descent = 0.0;
    double baselineY = 0.0;
};

struct HitRect {
    QRectF rect;
    QString payload;
};

} // namespace

struct InlineLayout {
    std::vector<InlineToken> tokens;
    std::vector<InlineToken> splitChunks; // sous-fragments générés lors d'un repli caractère par caractère
    std::vector<WrappedLine> lines;
    std::vector<HitRect> linkRects;
    std::vector<HitRect> formulaRects;
    std::vector<QString> formulaSources;
    double totalHeight = 0.0;
    double firstBaseline = 0.0;
    double naturalWidth = 0.0;
    double baseAscent = 0.0;
    double baseDescent = 0.0;
    double lineSpacing = 2.0;

    void build(QStringView rawText, const QString& fontFamily, const QString& monoFamily, double pixelSize,
               bool baseBold, bool baseStrike, bool plainMode, LatexCache* cache = nullptr) {
        tokens.clear();
        formulaSources.clear();

        const QFont baseFont = makeSingleFamilyFont(fontFamily, pixelSize, baseBold, false);
        const QFontMetricsF baseFm(baseFont);
        baseAscent = baseFm.ascent();
        baseDescent = baseFm.descent();
        lineSpacing = std::max(pixelSize * 0.16, 2.0);

        auto appendTextRuns = [&](const QString& text, const QFont& font, bool strike, bool isCode,
                                  const QString& linkUrl, const QString& formulaSrc) {
            const QFontMetricsF fm(font);
            const double asc = fm.ascent();
            const double desc = fm.descent();
            qsizetype i = 0;
            while (i < text.size()) {
                if (text[i] == u'\n') {
                    InlineToken tk;
                    tk.kind = InlineToken::Kind::Newline;
                    tk.ascent = asc;
                    tk.descent = desc;
                    tokens.emplace_back(std::move(tk));
                    ++i;
                    continue;
                }
                if (text[i].isSpace()) {
                    const qsizetype start = i;
                    while (i < text.size() && text[i] != u'\n' && text[i].isSpace())
                        ++i;
                    const QString sp = text.sliced(start, i - start);
                    InlineToken tk;
                    tk.kind = InlineToken::Kind::Space;
                    tk.text = sp;
                    tk.font = font;
                    tk.width = fm.horizontalAdvance(sp);
                    tk.ascent = asc;
                    tk.descent = desc;
                    tk.strikeout = strike;
                    tk.isCode = isCode;
                    tk.isLink = !linkUrl.isEmpty();
                    tk.linkUrl = linkUrl;
                    tk.formulaSource = formulaSrc;
                    tokens.emplace_back(std::move(tk));
                    continue;
                }
                const qsizetype start = i;
                while (i < text.size() && !text[i].isSpace())
                    ++i;
                const QString word = text.sliced(start, i - start);
                InlineToken tk;
                tk.kind = InlineToken::Kind::Text;
                tk.text = word;
                tk.font = font;
                tk.width = fm.horizontalAdvance(word) + (isCode ? 6.0 : 0.0);
                tk.ascent = asc;
                tk.descent = desc;
                tk.strikeout = strike;
                tk.isCode = isCode;
                tk.isLink = !linkUrl.isEmpty();
                tk.linkUrl = linkUrl;
                tk.formulaSource = formulaSrc;
                tokens.emplace_back(std::move(tk));
            }
        };

        if (plainMode) {
            appendTextRuns(rawText.toString(), baseFont, baseStrike, false, {}, {});
            computeNaturalWidth();
            return;
        }

        const auto pieces = markdown::split(rawText);
        for (const auto& piece : pieces) {
            if (const auto* md = std::get_if<markdown::InlineMarkdown>(&piece)) {
                const QString markup = markdown::inlineMarkup(md->text);
                int boldDepth = baseBold ? 1 : 0;
                int italicDepth = 0;
                int strikeDepth = baseStrike ? 1 : 0;
                int codeDepth = 0;
                QString currentLink;

                qsizetype pos = 0;
                while (pos < markup.size()) {
                    const qsizetype lt = markup.indexOf(u'<', pos);
                    const qsizetype textEnd = (lt < 0) ? markup.size() : lt;
                    if (textEnd > pos) {
                        const QString chunk =
                            unescapeEntities(QStringView(markup).sliced(pos, textEnd - pos));
                        const QFont f = codeDepth > 0 ? makeSingleFamilyFont(monoFamily, pixelSize * 0.92,
                                                                             boldDepth > 0, italicDepth > 0)
                                                      : makeSingleFamilyFont(fontFamily, pixelSize,
                                                                             boldDepth > 0, italicDepth > 0);
                        appendTextRuns(chunk, f, strikeDepth > 0, codeDepth > 0, currentLink, {});
                    }
                    if (lt < 0) break;
                    const qsizetype gt = markup.indexOf(u'>', lt);
                    if (gt < 0) break;
                    const QStringView tag = QStringView(markup).sliced(lt + 1, gt - lt - 1);
                    if (tag == u"b")
                        ++boldDepth;
                    else if (tag == u"/b")
                        boldDepth = std::max(0, boldDepth - 1);
                    else if (tag == u"i")
                        ++italicDepth;
                    else if (tag == u"/i")
                        italicDepth = std::max(0, italicDepth - 1);
                    else if (tag == u"s")
                        ++strikeDepth;
                    else if (tag == u"/s")
                        strikeDepth = std::max(0, strikeDepth - 1);
                    else if (tag == u"tt")
                        ++codeDepth;
                    else if (tag == u"/tt")
                        codeDepth = std::max(0, codeDepth - 1);
                    else if (tag.startsWith(u"a href=\"")) {
                        const qsizetype urlStart = 8;
                        const qsizetype urlEnd = tag.indexOf(u'"', urlStart);
                        if (urlEnd > urlStart)
                            currentLink = unescapeEntities(tag.sliced(urlStart, urlEnd - urlStart));
                    } else if (tag == u"/a") {
                        currentLink.clear();
                    }
                    pos = gt + 1;
                }
            } else if (const auto* math = std::get_if<markdown::InlineMath>(&piece)) {
                const QString trimmedSrc = math->latex.trimmed();
                if (!trimmedSrc.isEmpty()) formulaSources.emplace_back(trimmedSrc);
                if (!math->display) {
                    if (const auto simple = latex::plain(math->latex)) {
                        const QFont mathFont =
                            makePixelFont(latex::mathFontFamilies(), pixelSize * 1.12, baseBold, false);
                        appendTextRuns(*simple, mathFont, baseStrike, false, {}, trimmedSrc);
                        continue;
                    }
                }
                const QFont mathBase = makeSingleFamilyFont(fontFamily, pixelSize * 1.1);
                latex::LatexBox box = cache ? cache->layout(math->latex, mathBase, math->display)
                                            : latex::layout(math->latex, mathBase, math->display);
                if (box.isEmpty() || box.fallback) {
                    const QFont monoFont = makeSingleFamilyFont(monoFamily, pixelSize * 0.92);
                    appendTextRuns(math->latex, monoFont, baseStrike, true, {}, trimmedSrc);
                } else {
                    InlineToken tk;
                    tk.kind = InlineToken::Kind::Formula;
                    tk.width = box.width + 2.0;
                    tk.ascent = box.ascent + 1.0;
                    tk.descent = box.descent + 1.0;
                    tk.strikeout = baseStrike;
                    tk.formulaSource = trimmedSrc;
                    tk.box = std::move(box);
                    tokens.emplace_back(std::move(tk));
                }
            }
        }
        computeNaturalWidth();
    }

    void computeNaturalWidth() {
        double maxW = 0.0;
        double curW = 0.0;
        for (const InlineToken& tk : tokens) {
            if (tk.kind == InlineToken::Kind::Newline) {
                maxW = std::max(maxW, curW);
                curW = 0.0;
            } else {
                curW += tk.width;
            }
        }
        naturalWidth = std::max(maxW, curW);
    }

    void wrap(double maxWidth, int alignment, bool preserveIndent = false) {
        lines.clear();
        splitChunks.clear();
        linkRects.clear();
        formulaRects.clear();
        const double limit = maxWidth > 0.0 ? maxWidth : 1e9;

        // Pré-découpe les mots trop longs (repli WORD_CHAR) pour ne jamais déborder d'une colonne.
        std::vector<const InlineToken*> stream;
        stream.reserve(tokens.size());
        for (const InlineToken& tk : tokens) {
            if (tk.kind == InlineToken::Kind::Text && tk.width > limit && tk.text.size() > 1) {
                const QFontMetricsF fm(tk.font);
                const double pad = tk.isCode ? 6.0 : 0.0;
                qsizetype start = 0;
                while (start < tk.text.size()) {
                    qsizetype end = start + 1;
                    if (tk.text[start].isHighSurrogate() && end < tk.text.size()) ++end;
                    while (end < tk.text.size()) {
                        qsizetype nextEnd = end + 1;
                        if (tk.text[end].isHighSurrogate() && nextEnd < tk.text.size()) ++nextEnd;
                        if (fm.horizontalAdvance(tk.text.sliced(start, nextEnd - start)) + pad > limit) {
                            break;
                        }
                        end = nextEnd;
                    }
                    InlineToken chunk = tk;
                    chunk.text = tk.text.sliced(start, end - start);
                    chunk.width = fm.horizontalAdvance(chunk.text) + pad;
                    splitChunks.emplace_back(std::move(chunk));
                    start = end;
                }
            }
        }

        std::size_t chunkIdx = 0;
        for (const InlineToken& tk : tokens) {
            if (tk.kind == InlineToken::Kind::Text && tk.width > limit && tk.text.size() > 1) {
                qsizetype consumed = 0;
                while (chunkIdx < splitChunks.size() && consumed < tk.text.size()) {
                    consumed += splitChunks[chunkIdx].text.size();
                    stream.push_back(&splitChunks[chunkIdx++]);
                }
            } else {
                stream.push_back(&tk);
            }
        }

        WrappedLine cur;
        cur.ascent = baseAscent;
        cur.descent = baseDescent;
        bool atExplicitLineStart = true;

        auto flushLine = [&](bool explicitBreak) {
            if (!preserveIndent) {
                while (!cur.tokens.empty() && cur.tokens.back().token->kind == InlineToken::Kind::Space) {
                    cur.width -= cur.tokens.back().token->width;
                    cur.tokens.pop_back();
                }
            }
            lines.emplace_back(std::move(cur));
            cur = WrappedLine{};
            cur.ascent = baseAscent;
            cur.descent = baseDescent;
            atExplicitLineStart = explicitBreak;
        };

        for (const InlineToken* tkPtr : stream) {
            const InlineToken& tk = *tkPtr;
            if (tk.kind == InlineToken::Kind::Newline) {
                flushLine(true);
                continue;
            }
            if (tk.kind == InlineToken::Kind::Space && cur.tokens.empty() &&
                !(preserveIndent && atExplicitLineStart)) {
                continue;
            }
            if (!cur.tokens.empty() && tk.kind != InlineToken::Kind::Space && cur.width + tk.width > limit) {
                flushLine(false);
            }
            cur.tokens.push_back({tkPtr, cur.width});
            cur.width += tk.width;
            cur.ascent = std::max(cur.ascent, tk.ascent);
            cur.descent = std::max(cur.descent, tk.descent);
        }
        if (!cur.tokens.empty() || lines.empty()) flushLine(true);

        double y = 0.0;
        for (std::size_t li = 0; li < lines.size(); ++li) {
            WrappedLine& line = lines[li];
            if (li > 0) y += lineSpacing;
            line.baselineY = y + line.ascent;
            const double offsetX = (alignment & Qt::AlignHCenter)
                                       ? std::max((maxWidth - line.width) / 2.0, 0.0)
                                   : (alignment & Qt::AlignRight) ? std::max(maxWidth - line.width, 0.0)
                                                                  : 0.0;
            for (PlacedToken& pt : line.tokens) {
                pt.x += offsetX;
                const InlineToken& tk = *pt.token;
                const QRectF rect(pt.x, line.baselineY - tk.ascent, tk.width, tk.ascent + tk.descent);
                if (tk.isLink) linkRects.push_back({rect, tk.linkUrl});
                if (!tk.formulaSource.isEmpty()) formulaRects.push_back({rect, tk.formulaSource});
            }
            y += line.ascent + line.descent;
        }
        totalHeight = y;
        firstBaseline = lines.empty() ? baseAscent : lines.front().baselineY;
    }

    void paint(QPainter& painter, const QPointF& origin, const QColor& color, const QColor& linkColor,
               const QColor& codeBg) const {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        painter.translate(origin);

        const QColor resolvedCodeBg =
            codeBg.isValid() ? codeBg : QColor::fromRgbF(color.redF(), color.greenF(), color.blueF(), 0.08);

        for (const WrappedLine& line : lines) {
            for (const PlacedToken& pt : line.tokens) {
                const InlineToken& tk = *pt.token;
                if (tk.kind == InlineToken::Kind::Formula) {
                    painter.setPen(color);
                    tk.box.paint(painter, pt.x + 1.0, line.baselineY);
                    if (tk.strikeout) {
                        const double sy = line.baselineY - baseAscent * 0.35;
                        painter.setPen(QPen(color, 1.0));
                        painter.drawLine(QPointF(pt.x, sy), QPointF(pt.x + tk.width, sy));
                    }
                    continue;
                }
                if (tk.kind == InlineToken::Kind::Space && !tk.strikeout && !tk.isLink) continue;

                const QColor drawColor = tk.isLink ? linkColor : color;
                if (tk.isCode && tk.kind == InlineToken::Kind::Text) {
                    const QRectF pill(pt.x, line.baselineY - tk.ascent - 1.0, tk.width,
                                      tk.ascent + tk.descent + 2.0);
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(resolvedCodeBg);
                    painter.drawRoundedRect(pill, 4.0, 4.0);
                }
                QFont f = tk.font;
                if (tk.isLink) f.setUnderline(true);
                painter.setFont(f);
                painter.setPen(drawColor);
                const double textX = pt.x + (tk.isCode && tk.kind == InlineToken::Kind::Text ? 3.0 : 0.0);
                painter.drawText(QPointF(textX, line.baselineY), tk.text);

                if (tk.strikeout) {
                    const double sy = line.baselineY - tk.ascent * 0.35;
                    painter.setPen(QPen(drawColor, 1.0));
                    painter.drawLine(QPointF(pt.x, sy), QPointF(pt.x + tk.width, sy));
                }
            }
        }
        painter.restore();
    }

    std::optional<QString> linkAt(const QPointF& p) const {
        for (const HitRect& hr : linkRects) {
            if (hr.rect.contains(p)) return hr.payload;
        }
        return std::nullopt;
    }

    std::optional<QString> formulaAt(const QPointF& p) const {
        for (const HitRect& hr : formulaRects) {
            if (hr.rect.adjusted(-4.0, -4.0, 4.0, 4.0).contains(p)) return hr.payload;
        }
        if (!formulaSources.empty()) {
            QString all;
            for (std::size_t i = 0; i < formulaSources.size(); ++i) {
                if (i > 0) all += u'\n';
                all += formulaSources[i];
            }
            return all;
        }
        return std::nullopt;
    }
};

// MARK: - LatexCache

std::size_t LatexCache::KeyHash::operator()(const Key& k) const noexcept {
    const std::size_t h1 = static_cast<std::size_t>(qHash(k.source));
    const std::size_t h2 = std::hash<int>{}(k.fontSizeCentipx);
    const std::size_t h3 = std::hash<bool>{}(k.display);
    return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2)) ^ (h3 << 1);
}

LatexCache::LatexCache(std::size_t capacity, LayoutFn layouter, QObject* parent)
    : QObject(parent), m_capacity(capacity), m_layouter(std::move(layouter)) {}

latex::LatexBox LatexCache::layout(QStringView source, const QFont& baseFont, bool display) {
    const QString trimmed = source.trimmed().toString();
    if (trimmed.isEmpty()) return {};

    const double px = fontPixelSize(baseFont, logicalDpi());
    const Key key{trimmed, static_cast<int>(std::llround(px * 100.0)), display};
    if (const auto it = m_index.find(key); it != m_index.end()) {
        m_entries.splice(m_entries.begin(), m_entries, it->second);
        return it->second->second;
    }

    latex::LatexBox box =
        m_layouter ? m_layouter(source, baseFont, display) : latex::layout(source, baseFont, display);
    if (m_capacity > 0) {
        if (m_entries.size() >= m_capacity) {
            m_index.erase(m_entries.back().first);
            m_entries.pop_back();
        }
        m_entries.emplace_front(key, box);
        m_index.emplace(m_entries.front().first, m_entries.begin());
    }
    return box;
}

void LatexCache::clear() {
    m_index.clear();
    m_entries.clear();
}

// MARK: - FormulaItem

FormulaItem::FormulaItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::RightButton);
    setAntialiasing(true);
}

void FormulaItem::copyLatex() {
    const QString trimmed = m_source.trimmed();
    if (trimmed.isEmpty()) return;
    copyToClipboard(trimmed);
    emit copyRequested(trimmed);
}

void FormulaItem::setSource(const QString& source) {
    if (m_source == source) return;
    m_source = source;
    emit sourceChanged();
    rebuild();
}

void FormulaItem::setFontFamily(const QString& family) {
    if (m_fontFamily == family) return;
    m_fontFamily = family;
    emit styleChanged();
    rebuild();
}

void FormulaItem::setPixelSize(qreal size) {
    if (qFuzzyCompare(m_pixelSize, size)) return;
    m_pixelSize = size;
    emit styleChanged();
    rebuild();
}

void FormulaItem::setColor(const QColor& color) {
    if (m_color == color) return;
    m_color = color;
    emit colorChanged();
    update();
}

void FormulaItem::setDisplay(bool display) {
    if (m_display == display) return;
    m_display = display;
    emit displayChanged();
    rebuild();
}

void FormulaItem::setCache(LatexCache* cache) {
    if (m_cache == cache) return;
    m_cache = cache;
    emit cacheChanged();
}

void FormulaItem::rebuild() {
    const QFont f = makeSingleFamilyFont(m_fontFamily, m_pixelSize);
    m_box = m_cache ? m_cache->layout(m_source, f, m_display) : latex::layout(m_source, f, m_display);
    setImplicitWidth(m_box.isEmpty() ? 0.0 : std::ceil(m_box.width + 4.0));
    setImplicitHeight(m_box.isEmpty() ? 0.0 : std::ceil(m_box.ascent + m_box.descent + 6.0));
    emit boxChanged();
    update();
}

void FormulaItem::paint(QPainter* painter) {
    if (!painter || m_box.isEmpty()) return;
    painter->setPen(m_color);
    const double x = std::max((width() - m_box.width) / 2.0, 2.0);
    m_box.paint(*painter, x, 3.0 + m_box.ascent);
}

void FormulaItem::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::RightButton) {
        copyLatex();
        event->accept();
        return;
    }
    event->ignore();
}

// MARK: - RichTextItem

RichTextItem::RichTextItem(QQuickItem* parent)
    : QQuickPaintedItem(parent), m_layout(std::make_unique<InlineLayout>()) {
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setAntialiasing(true);
}

RichTextItem::~RichTextItem() = default;

void RichTextItem::setText(const QString& text) {
    if (m_text == text) return;
    m_text = text;
    emit textChanged();
    rebuildTokens();
}

void RichTextItem::setFontFamily(const QString& family) {
    if (m_fontFamily == family) return;
    m_fontFamily = family;
    emit styleChanged();
    rebuildTokens();
}

void RichTextItem::setMonoFamily(const QString& family) {
    if (m_monoFamily == family) return;
    m_monoFamily = family;
    emit styleChanged();
    rebuildTokens();
}

void RichTextItem::setPixelSize(qreal size) {
    if (qFuzzyCompare(m_pixelSize, size)) return;
    m_pixelSize = size;
    emit styleChanged();
    rebuildTokens();
}

void RichTextItem::setColor(const QColor& color) {
    if (m_color == color) return;
    m_color = color;
    emit colorChanged();
    update();
}

void RichTextItem::setLinkColor(const QColor& color) {
    if (m_linkColor == color) return;
    m_linkColor = color;
    emit colorChanged();
    update();
}

void RichTextItem::setCodeBackground(const QColor& color) {
    if (m_codeBackground == color) return;
    m_codeBackground = color;
    emit colorChanged();
    update();
}

void RichTextItem::setHorizontalAlignment(int align) {
    if (m_alignment == align) return;
    m_alignment = align;
    emit alignmentChanged();
    relayout();
}

void RichTextItem::setBold(bool bold) {
    if (m_bold == bold) return;
    m_bold = bold;
    emit styleChanged();
    rebuildTokens();
}

void RichTextItem::setStrikeout(bool strikeout) {
    if (m_strikeout == strikeout) return;
    m_strikeout = strikeout;
    emit styleChanged();
    rebuildTokens();
}

void RichTextItem::setPlainMode(bool plain) {
    if (m_plainMode == plain) return;
    m_plainMode = plain;
    emit styleChanged();
    rebuildTokens();
}

void RichTextItem::setCache(LatexCache* cache) {
    if (m_cache == cache) return;
    m_cache = cache;
    emit cacheChanged();
}

bool RichTextItem::hasFormulas() const {
    return !m_layout->formulaSources.empty();
}

void RichTextItem::rebuildTokens() {
    m_layout->build(m_text, m_fontFamily, m_monoFamily, m_pixelSize, m_bold, m_strikeout, m_plainMode,
                    m_cache.data());
    m_naturalWidth = std::ceil(m_layout->naturalWidth);
    setImplicitWidth(m_naturalWidth);
    relayout();
}

void RichTextItem::relayout() {
    const double avail = width() > 0.0 ? width() : m_naturalWidth;
    m_layout->wrap(avail, m_alignment, m_plainMode);
    m_firstBaseline = m_layout->firstBaseline;
    setImplicitHeight(std::ceil(m_layout->totalHeight));
    emit layoutChanged();
    update();
}

void RichTextItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (!qFuzzyCompare(newGeometry.width(), oldGeometry.width())) relayout();
}

void RichTextItem::paint(QPainter* painter) {
    if (!painter) return;
    m_layout->paint(*painter, QPointF(0.0, 0.0), m_color, m_linkColor, m_codeBackground);
}

void RichTextItem::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (const auto url = m_layout->linkAt(event->position())) {
            emit linkActivated(*url);
            event->accept();
            return;
        }
    } else if (event->button() == Qt::RightButton) {
        if (const auto latexSrc = m_layout->formulaAt(event->position())) {
            copyToClipboard(*latexSrc);
            emit copyRequested(*latexSrc);
            event->accept();
            return;
        }
    }
    event->ignore();
}

void RichTextItem::hoverMoveEvent(QHoverEvent* event) {
    if (m_layout->linkAt(event->position()).has_value())
        setCursor(Qt::PointingHandCursor);
    else
        unsetCursor();
}

// MARK: - MarkdownTableItem

struct MarkdownTableItem::CellData {
    InlineLayout layout;
    int align = Qt::AlignLeft;
    bool header = false;
    QRectF rect;
    QPointF contentOrigin;
};

MarkdownTableItem::MarkdownTableItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setAntialiasing(true);
}

MarkdownTableItem::~MarkdownTableItem() = default;

void MarkdownTableItem::setHeader(const QStringList& header) {
    if (m_header == header) return;
    m_header = header;
    emit dataChanged();
    rebuildCells();
}

void MarkdownTableItem::setAlign(const QVariantList& align) {
    if (m_align == align) return;
    m_align = align;
    emit dataChanged();
    rebuildCells();
}

void MarkdownTableItem::setRows(const QVariantList& rows) {
    if (m_rows == rows) return;
    m_rows = rows;
    emit dataChanged();
    rebuildCells();
}

void MarkdownTableItem::setFontFamily(const QString& family) {
    if (m_fontFamily == family) return;
    m_fontFamily = family;
    emit styleChanged();
    rebuildCells();
}

void MarkdownTableItem::setMonoFamily(const QString& family) {
    if (m_monoFamily == family) return;
    m_monoFamily = family;
    emit styleChanged();
    rebuildCells();
}

void MarkdownTableItem::setPixelSize(qreal size) {
    if (qFuzzyCompare(m_pixelSize, size)) return;
    m_pixelSize = size;
    emit styleChanged();
    rebuildCells();
}

void MarkdownTableItem::setColor(const QColor& color) {
    if (m_color == color) return;
    m_color = color;
    emit colorChanged();
    update();
}

void MarkdownTableItem::setLinkColor(const QColor& color) {
    if (m_linkColor == color) return;
    m_linkColor = color;
    emit colorChanged();
    update();
}

void MarkdownTableItem::setCache(LatexCache* cache) {
    if (m_cache == cache) return;
    m_cache = cache;
    emit cacheChanged();
}

void MarkdownTableItem::rebuildCells() {
    m_cells.clear();
    m_columns = static_cast<int>(m_header.size());
    for (const QVariant& r : m_rows)
        m_columns = std::max(m_columns, static_cast<int>(r.toStringList().size()));
    if (m_columns == 0) {
        setImplicitHeight(0.0);
        update();
        return;
    }

    auto colAlign = [&](int c) {
        if (c < m_align.size()) return m_align[c].toInt();
        return static_cast<int>(Qt::AlignLeft);
    };

    auto makeRow = [&](const QStringList& values, bool isHeader) {
        std::vector<std::unique_ptr<CellData>> row;
        row.reserve(static_cast<std::size_t>(m_columns));
        for (int c = 0; c < m_columns; ++c) {
            auto cell = std::make_unique<CellData>();
            cell->align = colAlign(c);
            cell->header = isHeader;
            const QString text = (c < values.size()) ? values[c] : QString();
            cell->layout.build(text, m_fontFamily, m_monoFamily, m_pixelSize, isHeader, false, false,
                               m_cache.data());
            row.emplace_back(std::move(cell));
        }
        m_cells.emplace_back(std::move(row));
    };

    makeRow(m_header, true);
    for (const QVariant& r : m_rows)
        makeRow(r.toStringList(), false);

    relayout();
}

void MarkdownTableItem::relayout() {
    if (m_columns == 0 || m_cells.empty()) {
        setImplicitHeight(0.0);
        update();
        return;
    }

    constexpr double PAD_X = 10.0;
    constexpr double PAD_Y = 6.0;
    const double totalW = width() > 0.0 ? width() : 500.0;

    std::vector<double> natWidths(static_cast<std::size_t>(m_columns), 40.0);
    for (const auto& row : m_cells) {
        for (int c = 0; c < m_columns; ++c) {
            natWidths[c] = std::max(natWidths[c], row[c]->layout.naturalWidth + PAD_X * 2.0);
        }
    }

    double sumNat = 0.0;
    for (double w : natWidths)
        sumNat += w;

    m_colWidths.assign(static_cast<std::size_t>(m_columns), 0.0);
    if (sumNat <= totalW) {
        // Répartit l'excédent équitablement tout en respectant la largeur naturelle de chaque colonne.
        const double extra = (totalW - sumNat) / static_cast<double>(m_columns);
        for (int c = 0; c < m_columns; ++c)
            m_colWidths[c] = natWidths[c] + extra;
    } else {
        for (int c = 0; c < m_columns; ++c)
            m_colWidths[c] = std::max(natWidths[c] * (totalW / sumNat), PAD_X * 2.0 + 24.0);
    }

    m_rowHeights.assign(m_cells.size(), 0.0);
    double y = 0.0;
    for (std::size_t r = 0; r < m_cells.size(); ++r) {
        double rowH = 0.0;
        for (int c = 0; c < m_columns; ++c) {
            CellData& cell = *m_cells[r][c];
            const double innerW = std::max(m_colWidths[c] - PAD_X * 2.0, 10.0);
            cell.layout.wrap(innerW, cell.align);
            rowH = std::max(rowH, cell.layout.totalHeight + PAD_Y * 2.0);
        }
        m_rowHeights[r] = rowH;
        double x = 0.0;
        for (int c = 0; c < m_columns; ++c) {
            CellData& cell = *m_cells[r][c];
            cell.rect = QRectF(x, y, m_colWidths[c], rowH);
            const double top = y + std::max((rowH - cell.layout.totalHeight) / 2.0, PAD_Y);
            cell.contentOrigin = QPointF(x + PAD_X, top);
            x += m_colWidths[c];
        }
        y += rowH;
    }

    setImplicitHeight(std::ceil(y));
    update();
}

void MarkdownTableItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (!qFuzzyCompare(newGeometry.width(), oldGeometry.width())) relayout();
}

void MarkdownTableItem::paint(QPainter* painter) {
    if (!painter || m_cells.empty() || m_rowHeights.empty()) return;

    const double w = width();
    const double h = height();
    if (w <= 0.0 || h <= 0.0) return;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QPainterPath clip;
    clip.addRoundedRect(QRectF(0.5, 0.5, w - 1.0, h - 1.0), 8.0, 8.0);
    painter->setClipPath(clip);

    // Fond de la ligne d'en-tête (.hello-md-cell.head : rgba(ink, 0.05)).
    const QColor headBg = QColor::fromRgbF(m_color.redF(), m_color.greenF(), m_color.blueF(), 0.05);
    painter->fillRect(QRectF(0.0, 0.0, w, m_rowHeights[0]), headBg);

    // Filets horizontaux : 0.20 sous l'en-tête (.first), 0.06 entre les lignes.
    const QColor firstBorder = QColor::fromRgbF(m_color.redF(), m_color.greenF(), m_color.blueF(), 0.20);
    const QColor rowBorder = QColor::fromRgbF(m_color.redF(), m_color.greenF(), m_color.blueF(), 0.06);
    double y = 0.0;
    for (std::size_t r = 0; r < m_cells.size(); ++r) {
        if (r > 0) {
            painter->setPen(QPen(r == 1 ? firstBorder : rowBorder, 1.0));
            painter->drawLine(QPointF(0.0, y + 0.5), QPointF(w, y + 0.5));
        }
        for (int c = 0; c < m_columns; ++c) {
            const CellData& cell = *m_cells[r][c];
            cell.layout.paint(*painter, cell.contentOrigin, m_color, m_linkColor, QColor());
        }
        y += m_rowHeights[r];
    }

    painter->setClipping(false);
    // Bordure extérieure (.hello-md-table : rgba(ink, 0.14), radius 8).
    const QColor outerBorder = QColor::fromRgbF(m_color.redF(), m_color.greenF(), m_color.blueF(), 0.14);
    painter->setPen(QPen(outerBorder, 1.0));
    painter->setBrush(Qt::NoBrush);
    painter->drawRoundedRect(QRectF(0.5, 0.5, w - 1.0, h - 1.0), 8.0, 8.0);

    painter->restore();
}

void MarkdownTableItem::mousePressEvent(QMouseEvent* event) {
    const QPointF pos = event->position();
    for (const auto& row : m_cells) {
        for (const auto& cell : row) {
            if (!cell->rect.contains(pos)) continue;
            const QPointF local = pos - cell->contentOrigin;
            if (event->button() == Qt::LeftButton) {
                if (const auto url = cell->layout.linkAt(local)) {
                    emit linkActivated(*url);
                    event->accept();
                    return;
                }
            } else if (event->button() == Qt::RightButton) {
                if (const auto latexSrc = cell->layout.formulaAt(local)) {
                    copyToClipboard(*latexSrc);
                    emit copyRequested(*latexSrc);
                    event->accept();
                    return;
                }
            }
        }
    }
    event->ignore();
}

void MarkdownTableItem::hoverMoveEvent(QHoverEvent* event) {
    const QPointF pos = event->position();
    for (const auto& row : m_cells) {
        for (const auto& cell : row) {
            if (cell->rect.contains(pos) && cell->layout.linkAt(pos - cell->contentOrigin).has_value()) {
                setCursor(Qt::PointingHandCursor);
                return;
            }
        }
    }
    unsetCursor();
}

// MARK: - MarkdownBlocksModel

MarkdownBlocksModel::MarkdownBlocksModel(QObject* parent) : QAbstractListModel(parent) {}

QString MarkdownBlocksModel::plainText() const {
    if (m_plain) return m_text;
    QString out;
    bool first = true;
    auto addLine = [&](const QString& line) {
        if (!first) out += u'\n';
        out += line;
        first = false;
    };
    for (const Entry& entry : m_entries) {
        if (const auto* block = std::get_if<markdown::Block>(&entry)) {
            std::visit(
                [&](const auto& b) {
                    using T = std::decay_t<decltype(b)>;
                    if constexpr (std::is_same_v<T, markdown::Heading> ||
                                  std::is_same_v<T, markdown::Paragraph> ||
                                  std::is_same_v<T, markdown::Quote>) {
                        addLine(markdown::plainText(b.text));
                    } else if constexpr (std::is_same_v<T, markdown::Bullet>) {
                        addLine(b.marker + u' ' + markdown::plainText(b.text));
                    } else if constexpr (std::is_same_v<T, markdown::Task>) {
                        addLine((b.done ? QStringLiteral("☑ ") : QStringLiteral("☐ ")) +
                                markdown::plainText(b.text));
                    } else if constexpr (std::is_same_v<T, markdown::Code>) {
                        addLine(b.content);
                    } else if constexpr (std::is_same_v<T, markdown::MathBlock>) {
                        addLine(b.latex.trimmed());
                    } else if constexpr (std::is_same_v<T, markdown::Table>) {
                        QStringList hdr;
                        for (const QString& c : b.header)
                            hdr.append(markdown::plainText(c));
                        addLine(hdr.join(QStringLiteral(" | ")));
                        for (const auto& row : b.rows) {
                            QStringList cells;
                            for (const QString& c : row)
                                cells.append(markdown::plainText(c));
                            addLine(cells.join(QStringLiteral(" | ")));
                        }
                    } else if constexpr (std::is_same_v<T, markdown::Rule>) {
                        addLine(QStringLiteral("---"));
                    }
                },
                *block);
        } else if (const auto* pl = std::get_if<PlainEntry>(&entry)) {
            addLine(pl->text);
        }
    }
    return out;
}

void MarkdownBlocksModel::setText(const QString& text) {
    if (m_text == text) return;
    m_text = text;
    emit textChanged();
    rebuild();
}

void MarkdownBlocksModel::setPlain(bool plain) {
    if (m_plain == plain) return;
    m_plain = plain;
    emit plainChanged();
    rebuild();
}

void MarkdownBlocksModel::setMonospace(bool monospace) {
    if (m_monospace == monospace) return;
    m_monospace = monospace;
    emit monospaceChanged();
    rebuild();
}

int MarkdownBlocksModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_entries.size());
}

QHash<int, QByteArray> MarkdownBlocksModel::roleNames() const {
    return {
        {KindRole, "kind"},
        {TextRole, "blockText"},
        {LevelRole, "level"},
        {IndentRole, "indent"},
        {MarkerRole, "marker"},
        {DoneRole, "done"},
        {LanguageRole, "language"},
        {MonospaceRole, "monospace"},
        {TableHeaderRole, "tableHeader"},
        {TableAlignRole, "tableAlign"},
        {TableRowsRole, "tableRows"},
    };
}

QVariant MarkdownBlocksModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_entries.size())) return {};
    const Entry& entry = m_entries[static_cast<std::size_t>(index.row())];

    auto defaultForRole = [role]() -> QVariant {
        switch (role) {
        case KindRole:
        case TextRole:
        case MarkerRole:
        case LanguageRole:
            return QString();
        case LevelRole:
        case IndentRole:
            return 0;
        case DoneRole:
        case MonospaceRole:
            return false;
        case TableHeaderRole:
            return QStringList();
        case TableAlignRole:
        case TableRowsRole:
            return QVariantList();
        default:
            return {};
        }
    };

    if (const auto* pl = std::get_if<PlainEntry>(&entry)) {
        switch (role) {
        case KindRole:
            return QStringLiteral("plain");
        case TextRole:
            return pl->text;
        case MonospaceRole:
            return pl->monospace;
        default:
            return defaultForRole();
        }
    }

    const auto& block = std::get<markdown::Block>(entry);
    QVariant result = std::visit(
        [role](const auto& b) -> QVariant {
            using T = std::decay_t<decltype(b)>;
            if constexpr (std::is_same_v<T, markdown::Heading>) {
                if (role == KindRole) return QStringLiteral("heading");
                if (role == TextRole) return b.text;
                if (role == LevelRole) return b.level;
            } else if constexpr (std::is_same_v<T, markdown::Bullet>) {
                if (role == KindRole) return QStringLiteral("bullet");
                if (role == TextRole) return b.text;
                if (role == IndentRole) return b.indent;
                if (role == MarkerRole) return b.marker;
            } else if constexpr (std::is_same_v<T, markdown::Task>) {
                if (role == KindRole) return QStringLiteral("task");
                if (role == TextRole) return b.text;
                if (role == IndentRole) return b.indent;
                if (role == DoneRole) return b.done;
            } else if constexpr (std::is_same_v<T, markdown::Quote>) {
                if (role == KindRole) return QStringLiteral("quote");
                if (role == TextRole) return b.text;
            } else if constexpr (std::is_same_v<T, markdown::Code>) {
                if (role == KindRole) return QStringLiteral("code");
                if (role == TextRole) return b.content;
                if (role == LanguageRole) return b.language.toLower();
            } else if constexpr (std::is_same_v<T, markdown::MathBlock>) {
                if (role == KindRole) return QStringLiteral("math");
                if (role == TextRole) return b.latex;
            } else if constexpr (std::is_same_v<T, markdown::Table>) {
                if (role == KindRole) return QStringLiteral("table");
                if (role == TableHeaderRole) {
                    QStringList hdr;
                    for (const QString& h : b.header)
                        hdr.append(h);
                    return hdr;
                }
                if (role == TableAlignRole) {
                    QVariantList al;
                    for (const markdown::Alignment a : b.align) {
                        al.append(a == markdown::Alignment::Center     ? static_cast<int>(Qt::AlignHCenter)
                                  : a == markdown::Alignment::Trailing ? static_cast<int>(Qt::AlignRight)
                                                                       : static_cast<int>(Qt::AlignLeft));
                    }
                    return al;
                }
                if (role == TableRowsRole) {
                    QVariantList rows;
                    for (const auto& r : b.rows) {
                        QStringList cells;
                        for (const QString& c : r)
                            cells.append(c);
                        rows.append(cells);
                    }
                    return rows;
                }
            } else if constexpr (std::is_same_v<T, markdown::Rule>) {
                if (role == KindRole) return QStringLiteral("rule");
            } else if constexpr (std::is_same_v<T, markdown::Paragraph>) {
                if (role == KindRole) return QStringLiteral("paragraph");
                if (role == TextRole) return b.text;
            }
            return {};
        },
        block);
    return result.isValid() ? result : defaultForRole();
}

void MarkdownBlocksModel::rebuild() {
    std::vector<Entry> next;
    if (m_plain) {
        if (!m_text.isEmpty()) next.emplace_back(PlainEntry{m_text, m_monospace});
    } else {
        auto parsed = markdown::parse(m_text);
        next.reserve(parsed.size());
        for (auto& b : parsed)
            next.emplace_back(std::move(b));
    }

    std::size_t keep = 0;
    while (keep < m_entries.size() && keep < next.size() && m_entries[keep] == next[keep])
        ++keep;

    if (keep == m_entries.size() && keep == next.size()) return;

    // Cas fréquent en streaming : seul le dernier bloc change de contenu en gardant son type.
    if (m_entries.size() == next.size() && keep + 1 == next.size() &&
        m_entries[keep].index() == next[keep].index()) {
        const bool sameBlockKind = !std::holds_alternative<markdown::Block>(m_entries[keep]) ||
                                   std::get<markdown::Block>(m_entries[keep]).index() ==
                                       std::get<markdown::Block>(next[keep]).index();
        if (sameBlockKind) {
            m_entries[keep] = std::move(next[keep]);
            const QModelIndex idx = index(static_cast<int>(keep));
            emit dataChanged(idx, idx);
            return;
        }
    }

    const int oldCount = static_cast<int>(m_entries.size());
    if (keep < m_entries.size()) {
        beginRemoveRows(QModelIndex(), static_cast<int>(keep), static_cast<int>(m_entries.size()) - 1);
        m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(keep), m_entries.end());
        endRemoveRows();
    }
    if (keep < next.size()) {
        beginInsertRows(QModelIndex(), static_cast<int>(keep), static_cast<int>(next.size()) - 1);
        for (std::size_t i = keep; i < next.size(); ++i)
            m_entries.emplace_back(std::move(next[i]));
        endInsertRows();
    }
    if (oldCount != static_cast<int>(m_entries.size())) emit countChanged();
}

} // namespace hello::text
