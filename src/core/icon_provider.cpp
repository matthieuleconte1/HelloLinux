#include "core/icon_provider.hpp"

#include <QFileInfo>
#include <QIcon>
#include <QImageReader>
#include <QMimeDatabase>
#include <QPainter>
#include <QSvgRenderer>
#include <QUrl>

namespace hello {

namespace {

QPixmap themeIcon(const QString& name, QSize size) {
    if (QFileInfo(name).isAbsolute()) return QIcon(name).pixmap(size);
    QIcon icon = QIcon::fromTheme(name);
    if (icon.isNull()) icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
    return icon.pixmap(size);
}

QPixmap symbolIcon(const QString& name, const QString& color, QSize size) {
    QSvgRenderer renderer(QStringLiteral(":/data/icons/%1.svg").arg(name));
    QPixmap pixmap(size);
    pixmap.fill(Qt::transparent);
    if (!renderer.isValid()) return pixmap;
    QPainter painter(&pixmap);
    renderer.render(&painter);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(pixmap.rect(), QColor(color.isEmpty() ? QStringLiteral("#FFFFFF") : color));
    return pixmap;
}

QPixmap fileIcon(const QString& path, QSize size) {
    const QMimeType mime = QMimeDatabase().mimeTypeForFile(path);
    QIcon icon = QIcon::fromTheme(mime.iconName());
    if (icon.isNull()) icon = QIcon::fromTheme(mime.genericIconName());
    if (icon.isNull()) icon = QIcon::fromTheme(QStringLiteral("text-x-generic"));
    return icon.pixmap(size);
}

QPixmap imageIcon(const QString& path, QSize size) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize full = reader.size();
    if (full.isValid()) reader.setScaledSize(full.scaled(size, Qt::KeepAspectRatioByExpanding));
    return QPixmap::fromImage(reader.read());
}

} // namespace

IconProvider::IconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

QPixmap IconProvider::requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) {
    const QSize target(requestedSize.width() > 0 ? requestedSize.width() : DEFAULT_SIZE,
                       requestedSize.height() > 0 ? requestedSize.height() : DEFAULT_SIZE);
    const qsizetype slash = id.indexOf(u'/');
    const QString kind = id.left(slash);
    QString rest = slash < 0 ? QString() : id.mid(slash + 1);

    QPixmap pixmap;
    if (kind == QLatin1String("symbol")) {
        const qsizetype sep = rest.indexOf(u'/');
        const QString color = QUrl::fromPercentEncoding(rest.left(sep).toUtf8());
        pixmap = symbolIcon(QUrl::fromPercentEncoding(rest.mid(sep + 1).toUtf8()), color, target);
    } else {
        rest = QUrl::fromPercentEncoding(rest.toUtf8());
        if (kind == QLatin1String("theme"))
            pixmap = themeIcon(rest, target);
        else if (kind == QLatin1String("file"))
            pixmap = fileIcon(rest, target);
        else if (kind == QLatin1String("image"))
            pixmap = imageIcon(rest, target);
    }
    if (pixmap.isNull()) {
        pixmap = QPixmap(target);
        pixmap.fill(Qt::transparent);
    }
    if (size) *size = pixmap.size();
    return pixmap;
}

} // namespace hello
