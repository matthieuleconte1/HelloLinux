#pragma once

#include <QString>
#include <QUrl>
#include <QVariantList>
#include <optional>
#include <vector>

#include "core/registries.hpp"
#include "features/colors/colors.hpp"

namespace hello {

class ApplicationContext;
class DataControl;
class LauncherModel;

// Mode et view host des couleurs : pipette XDG, historique et conversions HEX / RGB / HSL / Qt / Tailwind.
class ColorMode : public Mode {
    Q_OBJECT
    Q_PROPERTY(bool hasSelectedColor READ hasSelectedColor NOTIFY selectionInfoChanged)
    Q_PROPERTY(QString selectedHex READ selectedHex NOTIFY selectionInfoChanged)
    Q_PROPERTY(QVariantList selectedFormats READ selectedFormats NOTIFY selectionInfoChanged)

public:
    ColorMode(ColorStore& store, ColorPicker& picker, DataControl& dataControl, LauncherModel& launcher,
              QObject* parent = nullptr);

    QString id() const override { return QStringLiteral("colors"); }
    QString title() const override { return QStringLiteral("Couleurs"); }
    QString icon() const override { return QStringLiteral("hello-eyedropper-symbolic"); }
    QString placeholder() const override { return QStringLiteral("Rechercher une couleur…"); }
    QString emptyText() const override { return {}; }
    QUrl view() const override { return QUrl(QStringLiteral("qrc:/qt/qml/Hello/features/ColorView.qml")); }

    std::vector<Item> items(const QString& query) override;

    Q_INVOKABLE void pickColor();
    Q_INVOKABLE void copyFormat(const QString& value);

    bool hasSelectedColor() const { return m_hasSelectedColor; }
    QString selectedHex() const { return m_selectedHex; }
    QVariantList selectedFormats() const { return m_selectedFormats; }

signals:
    void selectionInfoChanged();

private:
    void copyAndClose(const QString& value);
    void updateSelectionInfo();

    ColorStore& m_store;
    ColorPicker& m_picker;
    DataControl& m_dataControl;
    LauncherModel& m_launcher;

    std::optional<StoredColor> m_liveParsed;
    bool m_hasSelectedColor = false;
    QString m_selectedHex;
    QVariantList m_selectedFormats;
};

void registerColors(ApplicationContext& ctx);

} // namespace hello
