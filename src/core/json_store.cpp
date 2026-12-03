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

void writeEscape(QByteArray& out, char16_t c) {
    std::array<char, 7> buf{};
    std::snprintf(buf.data(), buf.size(), "\\u%04x", static_cast<unsigned>(c));
    out += buf.data();
}

// Échappements de json.dumps(ensure_ascii=False) ; le reste est copié en UTF-8 par plages entières pour
// garder les paires de substitution (emoji). Un demi-caractère isolé s'écrit \uXXXX, comme le ferait Python.
void writeString(QByteArray& out, const QString& s) {
    const QStringView view(s);
    out += '"';
    qsizetype runStart = 0;
    const auto flush = [&](qsizetype end) {
        if (end > runStart) out += view.sliced(runStart, end - runStart).toUtf8();
    };
    for (qsizetype i = 0; i < view.size(); ++i) {
        const char16_t c = view[i].unicode();
        if (QChar::isHighSurrogate(c) && i + 1 < view.size() &&
            QChar::isLowSurrogate(view[i + 1].unicode())) {
            ++i;
            continue;
        }
        const char* escape = nullptr;
        switch (c) {
        case u'"':
            escape = "\\\"";
            break;
        case u'\\':
            escape = "\\\\";
            break;
        case u'\n':
            escape = "\\n";
            break;
        case u'\r':
            escape = "\\r";
            break;
        case u'\t':
            escape = "\\t";
            break;
        case u'\b':
            escape = "\\b";
            break;
        case u'\f':
            escape = "\\f";
            break;
        default:
            if (c >= 0x20 && !QChar::isSurrogate(c)) continue;
        }
        flush(i);
        runStart = i + 1;
        if (escape)
            out += escape;
        else
            writeEscape(out, c);
    }
    flush(view.size());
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
