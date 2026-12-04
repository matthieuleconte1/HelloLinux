#pragma once

#include <QAbstractListModel>
#include <QColor>
#include <QFont>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <cstddef>
#include <functional>
#include <list>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "text/latex_layout.hpp"
#include "text/markdown.hpp"

namespace hello {
class ApplicationContext;
void registerText(ApplicationContext& ctx);
} // namespace hello

namespace hello::text {

// Cache LRU borné pour la mise en page LaTeX : (source, taille de police, display) -> LatexBox.
// Possédé par ApplicationContext (aucun état global mutable).
class LatexCache : public QObject {
    Q_OBJECT

public:
    static constexpr std::size_t DEFAULT_CAPACITY = 400;
    using LayoutFn = std::function<latex::LatexBox(QStringView, const QFont&, bool)>;

    explicit LatexCache(std::size_t capacity = DEFAULT_CAPACITY, LayoutFn layouter = {},
                        QObject* parent = nullptr);

    [[nodiscard]] latex::LatexBox layout(QStringView source, const QFont& baseFont, bool display = true);
    [[nodiscard]] std::size_t size() const { return m_entries.size(); }
    void clear();

private:
    struct Key {
        QString source;
        int fontSizeCentipx = 0;
        bool display = true;
        bool operator==(const Key&) const = default;
    };

    struct KeyHash {
        std::size_t operator()(const Key& k) const noexcept;
    };

    using Entry = std::pair<Key, latex::LatexBox>;

    std::size_t m_capacity = DEFAULT_CAPACITY;
    LayoutFn m_layouter;
    std::list<Entry> m_entries;
    std::unordered_map<Key, std::list<Entry>::iterator, KeyHash> m_index;
};

// Formule LaTeX isolée, centrée. Clic droit : copie la source LaTeX dans le presse-papiers.
class FormulaItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY styleChanged)
    Q_PROPERTY(qreal pixelSize READ pixelSize WRITE setPixelSize NOTIFY styleChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(bool display READ display WRITE setDisplay NOTIFY displayChanged)
    Q_PROPERTY(hello::text::LatexCache* cache READ cache WRITE setCache NOTIFY cacheChanged)
    Q_PROPERTY(bool fallback READ isFallback NOTIFY boxChanged)
    Q_PROPERTY(qreal formulaWidth READ formulaWidth NOTIFY boxChanged)
    Q_PROPERTY(qreal formulaHeight READ formulaHeight NOTIFY boxChanged)
    Q_PROPERTY(qreal formulaBaseline READ formulaBaseline NOTIFY boxChanged)

public:
    explicit FormulaItem(QQuickItem* parent = nullptr);

    Q_INVOKABLE void copyLatex();

    [[nodiscard]] QString source() const { return m_source; }
    void setSource(const QString& source);

    [[nodiscard]] QString fontFamily() const { return m_fontFamily; }
    void setFontFamily(const QString& family);

    [[nodiscard]] qreal pixelSize() const { return m_pixelSize; }
    void setPixelSize(qreal size);

    [[nodiscard]] QColor color() const { return m_color; }
    void setColor(const QColor& color);

    [[nodiscard]] bool display() const { return m_display; }
    void setDisplay(bool display);

    [[nodiscard]] LatexCache* cache() const { return m_cache.data(); }
    void setCache(LatexCache* cache);

    [[nodiscard]] bool isFallback() const { return m_box.fallback; }
    [[nodiscard]] qreal formulaWidth() const { return m_box.width; }
    [[nodiscard]] qreal formulaHeight() const { return m_box.height(); }
    [[nodiscard]] qreal formulaBaseline() const { return m_box.ascent; }

    void paint(QPainter* painter) override;

signals:
    void sourceChanged();
    void styleChanged();
    void colorChanged();
    void displayChanged();
    void cacheChanged();
    void boxChanged();
    void copyRequested(const QString& latex);

protected:
    void mousePressEvent(QMouseEvent* event) override;

private:
    void rebuild();

    QString m_source;
    QString m_fontFamily;
    qreal m_pixelSize = 16.0;
    QColor m_color = Qt::white;
    bool m_display = true;
    QPointer<LatexCache> m_cache;
    latex::LatexBox m_box;
};

struct InlineLayout;

// Paragraphe riche : Markdown en ligne (gras, italique, barré, code, liens) + formules LaTeX
// (Unicode simple ou boîte composée posée sur la ligne de base). Renvoie à la ligne sur `width`.
class RichTextItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY styleChanged)
    Q_PROPERTY(QString monoFamily READ monoFamily WRITE setMonoFamily NOTIFY styleChanged)
    Q_PROPERTY(qreal pixelSize READ pixelSize WRITE setPixelSize NOTIFY styleChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(QColor linkColor READ linkColor WRITE setLinkColor NOTIFY colorChanged)
    Q_PROPERTY(QColor codeBackground READ codeBackground WRITE setCodeBackground NOTIFY colorChanged)
    Q_PROPERTY(
        int horizontalAlignment READ horizontalAlignment WRITE setHorizontalAlignment NOTIFY alignmentChanged)
    Q_PROPERTY(bool bold READ bold WRITE setBold NOTIFY styleChanged)
    Q_PROPERTY(bool strikeout READ strikeout WRITE setStrikeout NOTIFY styleChanged)
    Q_PROPERTY(bool plainMode READ plainMode WRITE setPlainMode NOTIFY styleChanged)
    Q_PROPERTY(hello::text::LatexCache* cache READ cache WRITE setCache NOTIFY cacheChanged)
    Q_PROPERTY(qreal firstBaseline READ firstBaseline NOTIFY layoutChanged)
    Q_PROPERTY(qreal naturalWidth READ naturalWidth NOTIFY layoutChanged)
    Q_PROPERTY(bool hasFormulas READ hasFormulas NOTIFY layoutChanged)

public:
    explicit RichTextItem(QQuickItem* parent = nullptr);
    ~RichTextItem() override;

    [[nodiscard]] QString text() const { return m_text; }
    void setText(const QString& text);

    [[nodiscard]] QString fontFamily() const { return m_fontFamily; }
    void setFontFamily(const QString& family);

    [[nodiscard]] QString monoFamily() const { return m_monoFamily; }
    void setMonoFamily(const QString& family);

    [[nodiscard]] qreal pixelSize() const { return m_pixelSize; }
    void setPixelSize(qreal size);

    [[nodiscard]] QColor color() const { return m_color; }
    void setColor(const QColor& color);

    [[nodiscard]] QColor linkColor() const { return m_linkColor; }
    void setLinkColor(const QColor& color);

    [[nodiscard]] QColor codeBackground() const { return m_codeBackground; }
    void setCodeBackground(const QColor& color);

    [[nodiscard]] int horizontalAlignment() const { return m_alignment; }
    void setHorizontalAlignment(int align);

    [[nodiscard]] bool bold() const { return m_bold; }
    void setBold(bool bold);

    [[nodiscard]] bool strikeout() const { return m_strikeout; }
    void setStrikeout(bool strikeout);

    [[nodiscard]] bool plainMode() const { return m_plainMode; }
    void setPlainMode(bool plain);

    [[nodiscard]] LatexCache* cache() const { return m_cache.data(); }
    void setCache(LatexCache* cache);

    [[nodiscard]] qreal firstBaseline() const { return m_firstBaseline; }
    [[nodiscard]] qreal naturalWidth() const { return m_naturalWidth; }
    [[nodiscard]] bool hasFormulas() const;

    void paint(QPainter* painter) override;

signals:
    void textChanged();
    void styleChanged();
    void colorChanged();
    void alignmentChanged();
    void cacheChanged();
    void layoutChanged();
    void linkActivated(const QString& url);
    void copyRequested(const QString& latex);

protected:
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void mousePressEvent(QMouseEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;

private:
    void rebuildTokens();
    void relayout();

    QString m_text;
    QString m_fontFamily;
    QString m_monoFamily = QStringLiteral("monospace");
    qreal m_pixelSize = 13.5;
    QColor m_color = Qt::white;
    QColor m_linkColor = QColor(QStringLiteral("#CBA6F7"));
    QColor m_codeBackground;
    int m_alignment = Qt::AlignLeft;
    bool m_bold = false;
    bool m_strikeout = false;
    bool m_plainMode = false;
    QPointer<LatexCache> m_cache;
    qreal m_firstBaseline = 0.0;
    qreal m_naturalWidth = 0.0;
    std::unique_ptr<InlineLayout> m_layout;
};

// Tableau Markdown à coins arrondis, en-tête teinté, filets fins et formules LaTeX dans les cellules.
class MarkdownTableItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QStringList header READ header WRITE setHeader NOTIFY dataChanged)
    Q_PROPERTY(QVariantList align READ align WRITE setAlign NOTIFY dataChanged)
    Q_PROPERTY(QVariantList rows READ rows WRITE setRows NOTIFY dataChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY styleChanged)
    Q_PROPERTY(QString monoFamily READ monoFamily WRITE setMonoFamily NOTIFY styleChanged)
    Q_PROPERTY(qreal pixelSize READ pixelSize WRITE setPixelSize NOTIFY styleChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(QColor linkColor READ linkColor WRITE setLinkColor NOTIFY colorChanged)
    Q_PROPERTY(hello::text::LatexCache* cache READ cache WRITE setCache NOTIFY cacheChanged)

public:
    explicit MarkdownTableItem(QQuickItem* parent = nullptr);
    ~MarkdownTableItem() override;

    [[nodiscard]] QStringList header() const { return m_header; }
    void setHeader(const QStringList& header);

    [[nodiscard]] QVariantList align() const { return m_align; }
    void setAlign(const QVariantList& align);

    [[nodiscard]] QVariantList rows() const { return m_rows; }
    void setRows(const QVariantList& rows);

    [[nodiscard]] QString fontFamily() const { return m_fontFamily; }
    void setFontFamily(const QString& family);

    [[nodiscard]] QString monoFamily() const { return m_monoFamily; }
    void setMonoFamily(const QString& family);

    [[nodiscard]] qreal pixelSize() const { return m_pixelSize; }
    void setPixelSize(qreal size);

    [[nodiscard]] QColor color() const { return m_color; }
    void setColor(const QColor& color);

    [[nodiscard]] QColor linkColor() const { return m_linkColor; }
    void setLinkColor(const QColor& color);

    [[nodiscard]] LatexCache* cache() const { return m_cache.data(); }
    void setCache(LatexCache* cache);

    void paint(QPainter* painter) override;

signals:
    void dataChanged();
    void styleChanged();
    void colorChanged();
    void cacheChanged();
    void linkActivated(const QString& url);
    void copyRequested(const QString& latex);

protected:
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void mousePressEvent(QMouseEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;

private:
    struct CellData;
    void rebuildCells();
    void relayout();

    QStringList m_header;
    QVariantList m_align;
    QVariantList m_rows;
    QString m_fontFamily;
    QString m_monoFamily = QStringLiteral("monospace");
    qreal m_pixelSize = 12.5;
    QColor m_color = Qt::white;
    QColor m_linkColor = QColor(QStringLiteral("#CBA6F7"));
    QPointer<LatexCache> m_cache;
    int m_columns = 0;
    std::vector<double> m_colWidths;
    std::vector<double> m_rowHeights;
    std::vector<std::vector<std::unique_ptr<CellData>>> m_cells;
};

// Modèle incrémental des blocs Markdown : pendant le streaming IA, le préfixe inchangé est conservé.
class MarkdownBlocksModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(bool plain READ plain WRITE setPlain NOTIFY plainChanged)
    Q_PROPERTY(bool monospace READ monospace WRITE setMonospace NOTIFY monospaceChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        KindRole = Qt::UserRole + 1,
        TextRole,
        LevelRole,
        IndentRole,
        MarkerRole,
        DoneRole,
        LanguageRole,
        MonospaceRole,
        TableHeaderRole,
        TableAlignRole,
        TableRowsRole,
    };

    explicit MarkdownBlocksModel(QObject* parent = nullptr);

    Q_INVOKABLE QString plainText() const;

    [[nodiscard]] QString text() const { return m_text; }
    void setText(const QString& text);

    [[nodiscard]] bool plain() const { return m_plain; }
    void setPlain(bool plain);

    [[nodiscard]] bool monospace() const { return m_monospace; }
    void setMonospace(bool monospace);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

signals:
    void textChanged();
    void plainChanged();
    void monospaceChanged();
    void countChanged();

private:
    struct PlainEntry {
        QString text;
        bool monospace = false;
        bool operator==(const PlainEntry&) const = default;
    };
    using Entry = std::variant<markdown::Block, PlainEntry>;

    void rebuild();

    QString m_text;
    bool m_plain = false;
    bool m_monospace = false;
    std::vector<Entry> m_entries;
};

} // namespace hello::text
