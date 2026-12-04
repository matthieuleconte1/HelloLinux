#include "features/colors/colors.hpp"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QJsonArray>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "core/json_store.hpp"

namespace hello {

namespace {

constexpr const char* PORTAL_BUS = "org.freedesktop.portal.Desktop";
constexpr const char* PORTAL_PATH = "/org/freedesktop/portal/desktop";
constexpr const char* PORTAL_SCREENSHOT = "org.freedesktop.portal.Screenshot";
constexpr const char* PORTAL_REQUEST = "org.freedesktop.portal.Request";

// Arrondi au pair le plus proche (identique à round() en Python).
int roundHalfToEven(double value) {
    const double floored = std::floor(value);
    const double diff = value - floored;
    constexpr double EPS = 1e-12;
    if (diff < 0.5 - EPS) return static_cast<int>(floored);
    if (diff > 0.5 + EPS) return static_cast<int>(floored) + 1;
    const int low = static_cast<int>(floored);
    return (low % 2 == 0) ? low : low + 1;
}

bool isKnownColorKey(const QString& key) {
    static const std::array<QLatin1StringView, 5> KNOWN = {
        QLatin1StringView("id"), QLatin1StringView("r"),    QLatin1StringView("g"),
        QLatin1StringView("b"),  QLatin1StringView("date"),
    };
    return std::ranges::any_of(KNOWN, [&](QLatin1StringView k) { return key == k; });
}

class PickColorRequest : public QObject {
    Q_OBJECT

public:
    PickColorRequest(QString expectedHandle, ColorPicker::Callback callback, QObject* parent)
        : QObject(parent), m_handle(std::move(expectedHandle)), m_callback(std::move(callback)) {}

    void subscribe(QDBusConnection& bus, const QString& path) {
        m_handle = path;
        bus.connect(QString::fromLatin1(PORTAL_BUS), m_handle, QString::fromLatin1(PORTAL_REQUEST),
                    QStringLiteral("Response"), this, SLOT(onResponse(uint, QVariantMap)));
    }

    void fail() {
        if (m_finished) return;
        m_finished = true;
        auto cb = std::move(m_callback);
        deleteLater();
        if (cb) cb(std::nullopt);
    }

    const QString& handle() const { return m_handle; }
    bool finished() const { return m_finished; }

public slots:
    void onResponse(uint code, const QVariantMap& results) {
        if (m_finished) return;
        m_finished = true;
        std::optional<std::array<double, 3>> out;
        if (code == 0 && results.contains(QStringLiteral("color"))) {
            const QVariant v = results.value(QStringLiteral("color"));
            if (v.canConvert<QDBusArgument>()) {
                const auto arg = v.value<QDBusArgument>();
                if (arg.currentType() == QDBusArgument::StructureType) {
                    double r = 0.0;
                    double g = 0.0;
                    double b = 0.0;
                    arg.beginStructure();
                    arg >> r >> g >> b;
                    arg.endStructure();
                    out = std::array<double, 3>{std::clamp(r, 0.0, 1.0), std::clamp(g, 0.0, 1.0),
                                                std::clamp(b, 0.0, 1.0)};
                }
            }
        }
        auto cb = std::move(m_callback);
        deleteLater();
        if (cb) cb(out);
    }

private:
    QString m_handle;
    ColorPicker::Callback m_callback;
    bool m_finished = false;
};

} // namespace

std::array<int, 3> StoredColor::bytes() const {
    return {
        std::clamp(roundHalfToEven(r * 255.0), 0, 255),
        std::clamp(roundHalfToEven(g * 255.0), 0, 255),
        std::clamp(roundHalfToEven(b * 255.0), 0, 255),
    };
}

QString StoredColor::hex() const {
    const auto [rb, gb, bb] = bytes();
    std::array<char, 8> buf{};
    std::snprintf(buf.data(), buf.size(), "#%02X%02X%02X", rb, gb, bb);
    return QString::fromLatin1(buf.data());
}

QString StoredColor::rgb() const {
    const auto [rb, gb, bb] = bytes();
    return QStringLiteral("rgb(%1, %2, %3)").arg(rb).arg(gb).arg(bb);
}

QString StoredColor::hsl() const {
    const double mx = std::max({r, g, b});
    const double mn = std::min({r, g, b});
    const double lum = (mx + mn) / 2.0;
    const double d = mx - mn;
    double h = 0.0;
    double s = 0.0;
    if (d > 0.0) {
        s = lum > 0.5 ? d / (2.0 - mx - mn) : d / (mx + mn);
        if (mx == r)
            h = (g - b) / d + (g < b ? 6.0 : 0.0);
        else if (mx == g)
            h = (b - r) / d + 2.0;
        else
            h = (r - g) / d + 4.0;
        h *= 60.0;
    }
    return QStringLiteral("hsl(%1, %2%, %3%)")
        .arg(roundHalfToEven(h))
        .arg(roundHalfToEven(s * 100.0))
        .arg(roundHalfToEven(lum * 100.0));
}

std::vector<ColorFormat> StoredColor::formats() const {
    const QString h = hex();
    const auto [rb, gb, bb] = bytes();
    return {
        {QStringLiteral("HEX"), h},
        {QStringLiteral("RGB"), rgb()},
        {QStringLiteral("HSL"), hsl()},
        {QStringLiteral("GdkRGBA"),
         QStringLiteral("Gdk.RGBA(red=%1, green=%2, blue=%3)")
             .arg(QString::number(r, 'f', 3), QString::number(g, 'f', 3), QString::number(b, 'f', 3))},
        {QStringLiteral("Qt"), QStringLiteral("QColor(%1, %2, %3)").arg(rb).arg(gb).arg(bb)},
        {QStringLiteral("Tailwind"), QStringLiteral("[%1]").arg(h)},
    };
}

std::optional<StoredColor> StoredColor::fromHex(QStringView text) {
    QStringView t = text.trimmed();
    if (t.startsWith(u'#')) t = t.sliced(1);
    const auto isHex = [](QChar c) {
        const char16_t u = c.unicode();
        return (u >= u'0' && u <= u'9') || (u >= u'a' && u <= u'f') || (u >= u'A' && u <= u'F');
    };
    QString expanded;
    if (t.size() == 3) {
        if (!std::ranges::all_of(t, isHex)) return std::nullopt;
        expanded.reserve(6);
        for (const QChar c : t) {
            expanded.append(c);
            expanded.append(c);
        }
        t = expanded;
    }
    if (t.size() != 6 || !std::ranges::all_of(t, isHex)) return std::nullopt;
    bool ok = false;
    const unsigned int v = t.toUInt(&ok, 16);
    if (!ok) return std::nullopt;
    return fromRgb(static_cast<int>((v >> 16) & 0xFFu), static_cast<int>((v >> 8) & 0xFFu),
                   static_cast<int>(v & 0xFFu));
}

std::optional<StoredColor> StoredColor::fromRgb(int r, int g, int b) {
    if (r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255) return std::nullopt;
    StoredColor c;
    c.r = static_cast<double>(r) / 255.0;
    c.g = static_cast<double>(g) / 255.0;
    c.b = static_cast<double>(b) / 255.0;
    return c;
}

std::optional<StoredColor> StoredColor::parseRgb(QStringView text) {
    static const QRegularExpression RE(
        QStringLiteral(R"(^\s*rgb\s*\(\s*(\d{1,3})\s*,\s*(\d{1,3})\s*,\s*(\d{1,3})\s*\)\s*$)"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = RE.matchView(text);
    if (!m.hasMatch()) return std::nullopt;
    return fromRgb(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt());
}

std::optional<StoredColor> StoredColor::fromHsl(double hDegrees, double sPercent, double lPercent) {
    if (!std::isfinite(hDegrees) || !std::isfinite(sPercent) || !std::isfinite(lPercent)) return std::nullopt;
    if (sPercent < 0.0 || sPercent > 100.0 || lPercent < 0.0 || lPercent > 100.0) return std::nullopt;
    double h = std::fmod(hDegrees, 360.0);
    if (h < 0.0) h += 360.0;
    const double s = sPercent / 100.0;
    const double l = lPercent / 100.0;
    const double c = (1.0 - std::abs(2.0 * l - 1.0)) * s;
    const double x = c * (1.0 - std::abs(std::fmod(h / 60.0, 2.0) - 1.0));
    const double m = l - c / 2.0;

    double r1 = 0.0;
    double g1 = 0.0;
    double b1 = 0.0;
    if (h < 60.0) {
        r1 = c;
        g1 = x;
    } else if (h < 120.0) {
        r1 = x;
        g1 = c;
    } else if (h < 180.0) {
        g1 = c;
        b1 = x;
    } else if (h < 240.0) {
        g1 = x;
        b1 = c;
    } else if (h < 300.0) {
        r1 = x;
        b1 = c;
    } else {
        r1 = c;
        b1 = x;
    }
    StoredColor out;
    out.r = std::clamp(r1 + m, 0.0, 1.0);
    out.g = std::clamp(g1 + m, 0.0, 1.0);
    out.b = std::clamp(b1 + m, 0.0, 1.0);
    return out;
}

std::optional<StoredColor> StoredColor::parseHsl(QStringView text) {
    static const QRegularExpression RE(
        QStringLiteral(
            R"(^\s*hsl\s*\(\s*(-?\d+(?:\.\d+)?)\s*,\s*(\d+(?:\.\d+)?)%\s*,\s*(\d+(?:\.\d+)?)%\s*\)\s*$)"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = RE.matchView(text);
    if (!m.hasMatch()) return std::nullopt;
    return fromHsl(m.captured(1).toDouble(), m.captured(2).toDouble(), m.captured(3).toDouble());
}

std::optional<StoredColor> StoredColor::parse(QStringView text) {
    if (auto c = fromHex(text)) return c;
    if (auto c = parseRgb(text)) return c;
    return parseHsl(text);
}

std::optional<StoredColor> StoredColor::fromJson(const QJsonObject& obj) {
    if (!obj.contains(QStringLiteral("r")) || !obj.contains(QStringLiteral("g")) ||
        !obj.contains(QStringLiteral("b")))
        return std::nullopt;
    StoredColor c;
    c.id = obj.value(QStringLiteral("id")).toString();
    if (c.id.isEmpty()) c.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    c.r = std::clamp(obj.value(QStringLiteral("r")).toDouble(), 0.0, 1.0);
    c.g = std::clamp(obj.value(QStringLiteral("g")).toDouble(), 0.0, 1.0);
    c.b = std::clamp(obj.value(QStringLiteral("b")).toDouble(), 0.0, 1.0);
    c.date = obj.value(QStringLiteral("date")).toDouble(0.0);
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (!isKnownColorKey(it.key())) c.extra.insert(it.key(), it.value());
    }
    return c;
}

QJsonObject StoredColor::toJson() const {
    QJsonObject obj = extra;
    obj.insert(QStringLiteral("id"), id);
    obj.insert(QStringLiteral("r"), r);
    obj.insert(QStringLiteral("g"), g);
    obj.insert(QStringLiteral("b"), b);
    obj.insert(QStringLiteral("date"), date);
    return obj;
}

ColorStore::ColorStore(QString path, Clock clock, QObject* parent)
    : QObject(parent), m_path(std::move(path)), m_clock(std::move(clock)) {
    if (const auto loaded = JsonStore::load(m_path); loaded && loaded->isArray()) {
        const QJsonArray arr = loaded->toArray();
        m_items.reserve(static_cast<std::size_t>(arr.size()));
        for (const QJsonValue& v : arr) {
            if (!v.isObject()) continue;
            if (auto c = StoredColor::fromJson(v.toObject())) m_items.emplace_back(std::move(*c));
        }
    }
}

double ColorStore::now() const {
    return m_clock ? m_clock() : static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
}

const StoredColor* ColorStore::findById(const QString& id) const {
    const auto it = std::ranges::find(m_items, id, &StoredColor::id);
    return it != m_items.end() ? &*it : nullptr;
}

StoredColor ColorStore::add(double r, double g, double b) {
    StoredColor stored;
    stored.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    stored.r = std::clamp(r, 0.0, 1.0);
    stored.g = std::clamp(g, 0.0, 1.0);
    stored.b = std::clamp(b, 0.0, 1.0);
    stored.date = now();

    const QString targetHex = stored.hex();
    std::erase_if(m_items, [&](const StoredColor& c) { return c.hex() == targetHex; });
    if (m_items.size() >= MAX_ITEMS) m_items.resize(MAX_ITEMS - 1);
    m_items.insert(m_items.begin(), stored);
    save();
    emit colorsChanged();
    return stored;
}

bool ColorStore::remove(const QString& id) {
    const auto erased = std::erase_if(m_items, [&](const StoredColor& c) { return c.id == id; });
    if (erased == 0) return false;
    save();
    emit colorsChanged();
    return true;
}

void ColorStore::save() const {
    QJsonArray arr;
    for (const StoredColor& c : m_items)
        arr.append(c.toJson());
    JsonStore::save(m_path, arr);
}

ColorPicker::ColorPicker(QObject* parent) : QObject(parent) {}

void ColorPicker::pick(Callback done) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        if (done) done(std::nullopt);
        return;
    }

    const QString token = QStringLiteral("hello_") + QUuid::createUuid().toString(QUuid::Id128).left(12);
    QString sender = bus.baseService();
    if (sender.startsWith(u':')) sender.remove(0, 1);
    sender.replace(u'.', u'_');
    const QString expectedHandle =
        QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);

    auto* req = new PickColorRequest(expectedHandle, std::move(done), this);
    req->subscribe(bus, expectedHandle);

    QDBusMessage msg =
        QDBusMessage::createMethodCall(QString::fromLatin1(PORTAL_BUS), QString::fromLatin1(PORTAL_PATH),
                                       QString::fromLatin1(PORTAL_SCREENSHOT), QStringLiteral("PickColor"));
    QVariantMap options;
    options.insert(QStringLiteral("handle_token"), token);
    msg << QString() << options;

    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), req);
    connect(watcher, &QDBusPendingCallWatcher::finished, req, [req, watcher](QDBusPendingCallWatcher*) {
        const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            req->fail();
            return;
        }
        const QString actualPath = reply.value().path();
        if (!actualPath.isEmpty() && actualPath != req->handle() && !req->finished()) {
            QDBusConnection session = QDBusConnection::sessionBus();
            req->subscribe(session, actualPath);
        }
    });
}

} // namespace hello

#include "colors.moc"
