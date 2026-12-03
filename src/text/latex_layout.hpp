#pragma once

#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <variant>
#include <vector>

namespace hello::latex {

// Polices mathématiques et texte (ordre de priorité identique à hello/latex.py).
QStringList mathFontFamilies();
QStringList textFontFamilies();

// Une boîte à la TeX : largeur, hauteur au-dessus de la ligne de base, profondeur en dessous,
// et primitives vectorielles peintes depuis son origine (x, ligne de base y ; y vers le bas).
struct LatexBox {
    struct DrawGlyph {
        QPointF pos;
        QString text;
        QFont font;
        double scaleX = 1.0;
    };

    struct DrawRect {
        QRectF rect;
    };

    struct DrawPath {
        QPainterPath path;
        double strokeWidth = 0.0; // 0 = remplissage, > 0 = trait arrondi
    };

    using DrawOp = std::variant<DrawGlyph, DrawRect, DrawPath>;

    double width = 0.0;
    double ascent = 0.0;
    double descent = 0.0;
    bool fallback = false;
    std::vector<DrawOp> ops;

    [[nodiscard]] double height() const { return ascent + descent; }
    [[nodiscard]] bool isEmpty() const { return width <= 0.0 && ascent <= 0.0 && descent <= 0.0; }

    void paint(QPainter& painter, double x, double baselineY) const;
    void paint(QPainter& painter, const QPointF& baselineOrigin) const {
        paint(painter, baselineOrigin.x(), baselineOrigin.y());
    }
};

// Compose une formule LaTeX en boîte peinte par QPainter.
// Une entrée invalide ne plante jamais : repli sur le texte brut (fallback = true).
LatexBox layout(QStringView source, const QFont& baseFont, bool display = true);

} // namespace hello::latex
