#include "core/json_store.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace hello {

namespace {

void writeString(QByteArray& out, const QString& s) {
    out += '"';
    for (const QChar c : s) {
        switch (c.unicode()) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        default:
            if (c.unicode() < 0x20) {
                std::array<char, 7> buf{};
                std::snprintf(buf.data(), buf.size(), "\\u%04x", c.unicode());
                out += buf.data();
            } else {
                out += QString(c).toUtf8();
            }
        }
    }
    out += '"';
}

void writeNumber(QByteArray& out, double d) {
    constexpr double MAX_EXACT = 9007199254740992.0; // 2^53
    if (!std::isfinite(d)) {
        out += "null";
    } else if (d == std::trunc(d) && std::abs(d) < MAX_EXACT) {
        out += QByteArray::number(static_cast<qint64>(d));
    } else {
        out += QByteArray::number(d, 'g', QLocale::FloatingPointShortest);
    }
}

// Même forme que json.dump(value, indent=1, ensure_ascii=False) en Python.
void writeValue(QByteArray& out, const QJsonValue& v, int depth) {
    const auto newline = [&out](int level) {
        out += '\n';
        out += QByteArray(level, ' ');
    };
    switch (v.type()) {
    case QJsonValue::Null:
    case QJsonValue::Undefined:
        out += "null";
        break;
    case QJsonValue::Bool:
        out += v.toBool() ? "true" : "false";
        break;
    case QJsonValue::Double:
        writeNumber(out, v.toDouble());
        break;
    case QJsonValue::String:
        writeString(out, v.toString());
        break;
    case QJsonValue::Array: {
        const QJsonArray array = v.toArray();
        if (array.isEmpty()) {
            out += "[]";
            break;
        }
        out += '[';
        bool first = true;
        for (const QJsonValue& element : array) {
            if (!first) out += ',';
            first = false;
            newline(depth + 1);
            writeValue(out, element, depth + 1);
        }
        newline(depth);
        out += ']';
        break;
    }
    case QJsonValue::Object: {
        const QJsonObject object = v.toObject();
        if (object.isEmpty()) {
            out += "{}";
            break;
        }
        out += '{';
        bool first = true;
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (!first) out += ',';
            first = false;
            newline(depth + 1);
            writeString(out, it.key());
            out += ": ";
            writeValue(out, it.value(), depth + 1);
        }
        newline(depth);
        out += '}';
        break;
    }
    }
}

} // namespace

std::optional<QJsonValue> JsonStore::load(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError) return std::nullopt;
    if (doc.isObject()) return QJsonValue(doc.object());
    if (doc.isArray()) return QJsonValue(doc.array());
    return std::nullopt;
}

bool JsonStore::save(const QString& path, const QJsonValue& v, bool privateFile) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QByteArray bytes;
    writeValue(bytes, v, 0);

    const QString tmp = path + QStringLiteral(".tmp");
    {
        QFile file(tmp);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        if (privateFile && !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
            file.remove();
            return false;
        }
        if (file.write(bytes) != bytes.size() || !file.flush()) {
            file.remove();
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp.toStdString(), path.toStdString(), ec);
    if (ec) {
        QFile::remove(tmp);
        return false;
    }
    return true;
}

} // namespace hello
