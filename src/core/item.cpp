#include "core/item.hpp"

namespace hello {

Icon Icon::symbol(QString name, QString color) {
    return Icon{Symbol, std::move(name), std::move(color)};
}

Icon Icon::theme(QString name) {
    return Icon{Theme, std::move(name), {}};
}

QString Icon::kindName(Kind kind) {
    switch (kind) {
    case Symbol:
        return QStringLiteral("symbol");
    case Theme:
        return QStringLiteral("theme");
    case File:
        return QStringLiteral("file");
    case Image:
        return QStringLiteral("image");
    case Text:
        return QStringLiteral("text");
    }
    return {};
}

} // namespace hello
