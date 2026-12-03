#pragma once

#include <QQuickImageProvider>

namespace hello {

// image://hello/<genre>/<nom> : theme/<nom ou chemin>, symbol/<couleur>/<nom>, file/<chemin>, image/<chemin>.
// Les segments peuvent être encodés en pourcentage (encodeURIComponent côté QML).
class IconProvider : public QQuickImageProvider {
public:
    static constexpr const char* ID = "hello";
    static constexpr int DEFAULT_SIZE = 64;

    IconProvider();
    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) override;
};

} // namespace hello
