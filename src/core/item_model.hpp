#pragma once

#include <QAbstractListModel>
#include <vector>

#include "core/item.hpp"

namespace hello {

class ItemModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        ItemIdRole = Qt::UserRole + 1,
        TitleRole,
        SubtitleRole,
        SectionRole,
        AccessoryRole,
        IconKindRole,
        IconNameRole,
        IconColorRole,
        CheckedRole,
        HasSecondaryRole,
        HasTertiaryRole,
        KindIconRole,
        KindLabelRole,
        KindTitleRole,
        GlyphRole,
    };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setItems(std::vector<Item> items);
    const std::vector<Item>& items() const { return m_items; }
    const Item* at(int row) const;

private:
    std::vector<Item> m_items;
};

} // namespace hello
