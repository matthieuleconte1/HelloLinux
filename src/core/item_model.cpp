#include "core/item_model.hpp"

#include "core/kind_icons.hpp"

namespace hello {

namespace {

QVariant optional(const std::optional<QString>& value) {
    return value ? QVariant(*value) : QVariant();
}

} // namespace

int ItemModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

const Item* ItemModel::at(int row) const {
    return row >= 0 && row < static_cast<int>(m_items.size()) ? &m_items[static_cast<std::size_t>(row)]
                                                              : nullptr;
}

QVariant ItemModel::data(const QModelIndex& index, int role) const {
    const Item* item = at(index.row());
    if (!item || index.parent().isValid()) return {};
    switch (role) {
    case ItemIdRole:
        return item->id;
    case Qt::DisplayRole:
    case TitleRole:
        return item->title;
    case SubtitleRole:
        return optional(item->subtitle);
    case SectionRole:
        return item->section.value_or(QString());
    case AccessoryRole:
        return optional(item->accessory);
    case IconKindRole:
        return Icon::kindName(item->icon.kind);
    case IconNameRole:
        return item->icon.name;
    case IconColorRole:
        return item->icon.color;
    case CheckedRole:
        return item->checked ? QVariant(*item->checked) : QVariant();
    case HasSecondaryRole:
        return item->secondary.has_value();
    case HasTertiaryRole:
        return item->tertiary.has_value();
    case KindIconRole:
        return kindIcon(item->kind);
    case KindLabelRole:
        return kindLabel(item->kind);
    case KindTitleRole:
        return kindTitle(item->kind);
    case GlyphRole:
        return rowGlyph(*item);
    default:
        return {};
    }
}

QHash<int, QByteArray> ItemModel::roleNames() const {
    return {
        {ItemIdRole, "itemId"},
        {TitleRole, "title"},
        {SubtitleRole, "subtitle"},
        {SectionRole, "section"},
        {AccessoryRole, "accessory"},
        {IconKindRole, "iconKind"},
        {IconNameRole, "iconName"},
        {IconColorRole, "iconColor"},
        {CheckedRole, "checked"},
        {HasSecondaryRole, "hasSecondary"},
        {HasTertiaryRole, "hasTertiary"},
        {KindIconRole, "kindIcon"},
        {KindLabelRole, "kindLabel"},
        {KindTitleRole, "kindTitle"},
        {GlyphRole, "glyph"},
    };
}

void ItemModel::setItems(std::vector<Item> items) {
    beginResetModel();
    m_items = std::move(items);
    endResetModel();
}

} // namespace hello
