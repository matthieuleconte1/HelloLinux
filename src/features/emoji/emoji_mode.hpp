#pragma once

#include <QString>
#include <QUrl>
#include <vector>

#include "core/registries.hpp"
#include "features/emoji/emoji_index.hpp"

namespace hello {

class ApplicationContext;
class DataControl;
class LauncherModel;

// Mode et view host de la grille Emoji & Symboles.
class EmojiMode : public Mode {
    Q_OBJECT
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(QString filterTitle READ filterTitle NOTIFY filterChanged)
    Q_PROPERTY(QString selectedChar READ selectedChar NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedName READ selectedName NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedCode READ selectedCode NOTIFY selectionInfoChanged)

public:
    EmojiMode(EmojiIndex& index, DataControl& dataControl, LauncherModel& launcher,
              QObject* parent = nullptr);

    QString id() const override { return QStringLiteral("emoji"); }
    QString title() const override { return QStringLiteral("Emoji & Symboles"); }
    QString icon() const override { return QStringLiteral("hello-emoji-symbolic"); }
    QString placeholder() const override { return QStringLiteral("Rechercher un emoji ou un symbole…"); }
    QString emptyText() const override { return QStringLiteral("Aucun caractère trouvé"); }
    QUrl view() const override { return QUrl(QStringLiteral("qrc:/qt/qml/Hello/features/EmojiGrid.qml")); }

    std::vector<Item> items(const QString& query) override;

    Q_INVOKABLE void setFilter(const QString& key);
    Q_INVOKABLE void cycleFilter();

    QString filter() const;
    QString filterTitle() const;
    QString selectedChar() const { return m_selectedChar; }
    QString selectedName() const { return m_selectedName; }
    QString selectedCode() const { return m_selectedCode; }

signals:
    void filterChanged();
    void selectionInfoChanged();

private:
    void updateSelectionInfo();

    EmojiIndex& m_index;
    DataControl& m_dataControl;
    LauncherModel& m_launcher;
    GlyphFilter m_filter = GlyphFilter::All;

    QString m_selectedChar;
    QString m_selectedName;
    QString m_selectedCode;
};

void registerEmoji(ApplicationContext& ctx);

} // namespace hello
