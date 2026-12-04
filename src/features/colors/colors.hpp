#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringView>
#include <array>
#include <functional>
#include <optional>
#include <vector>

namespace hello {

struct ColorFormat {
    QString name;
    QString value;
};

// Couleur capturée (miroir de hello/colors.py:StoredColor, r/g/b dans [0, 1]).
struct StoredColor {
    QString id;
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    double date = 0.0;
    QJsonObject extra;

    std::array<int, 3> bytes() const;
    QString hex() const;
    QString rgb() const;
    QString hsl() const;
    std::vector<ColorFormat> formats() const;

    static std::optional<StoredColor> fromHex(QStringView text);
    static std::optional<StoredColor> fromRgb(int r, int g, int b);
    static std::optional<StoredColor> parseRgb(QStringView text);
    static std::optional<StoredColor> fromHsl(double hDegrees, double sPercent, double lPercent);
    static std::optional<StoredColor> parseHsl(QStringView text);
    static std::optional<StoredColor> parse(QStringView text);

    static std::optional<StoredColor> fromJson(const QJsonObject& obj);
    QJsonObject toJson() const;
};

// Historique persistant des couleurs (colors.json, max 40, dédoublonné par HEX).
class ColorStore : public QObject {
    Q_OBJECT

public:
    static constexpr std::size_t MAX_ITEMS = 40;
    using Clock = std::function<double()>;

    explicit ColorStore(QString path, Clock clock = {}, QObject* parent = nullptr);

    const std::vector<StoredColor>& items() const { return m_items; }
    const StoredColor* findById(const QString& id) const;

    StoredColor add(double r, double g, double b);
    bool remove(const QString& id);

signals:
    void colorsChanged();

private:
    double now() const;
    void save() const;

    QString m_path;
    Clock m_clock;
    std::vector<StoredColor> m_items;
};

// Pipette du système via le portail XDG org.freedesktop.portal.Screenshot.PickColor.
class ColorPicker : public QObject {
    Q_OBJECT

public:
    using Callback = std::function<void(std::optional<std::array<double, 3>>)>;

    explicit ColorPicker(QObject* parent = nullptr);
    void pick(Callback done);
};

} // namespace hello
