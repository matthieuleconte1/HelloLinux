#include "features/clipboard/clipboard_store.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QStringList>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <filesystem>
#include <system_error>

#include "core/json_store.hpp"
#include "core/settings.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace {

constexpr int SAVE_DELAY_MS = 1500;
constexpr qsizetype MAX_TITLE_CHARS = 140;
constexpr qsizetype MAX_SEARCH_TEXT_CHARS = 4000;
constexpr double SECONDS_PER_DAY = 86400.0;
constexpr std::array<char, 8> PNG_SIGNATURE{'\x89', 'P', 'N', 'G', '\r', '\n', '\x1a', '\n'};

bool isHexDigit(QChar c) {
    const char16_t u = c.unicode();
    return (u >= u'0' && u <= u'9') || (u >= u'a' && u <= u'f') || (u >= u'A' && u <= u'F');
}

int countLines(QStringView text) {
    if (text.isEmpty()) return 1;
    int lines = 0;
    qsizetype i = 0;
    const qsizetype n = text.size();
    while (i < n) {
        ++lines;
        while (i < n && text[i] != u'\n' && text[i] != u'\r')
            ++i;
        if (i < n) {
            if (text[i] == u'\r' && i + 1 < n && text[i + 1] == u'\n')
                i += 2;
            else
                ++i;
        }
    }
    return std::max(lines, 1);
}

QString firstNonEmptyTrimmedLine(QStringView text) {
    qsizetype i = 0;
    const qsizetype n = text.size();
    while (i < n) {
        const qsizetype start = i;
        while (i < n && text[i] != u'\n' && text[i] != u'\r')
            ++i;
        const QString line = text.sliced(start, i - start).trimmed().toString();
        if (!line.isEmpty()) return line.left(MAX_TITLE_CHARS);
        if (i < n) {
            if (text[i] == u'\r' && i + 1 < n && text[i + 1] == u'\n')
                i += 2;
            else
                ++i;
        }
    }
    return {};
}

QString kindToString(ClipEntry::Kind kind) {
    switch (kind) {
    case ClipEntry::Kind::Text:
        return QStringLiteral("text");
    case ClipEntry::Kind::Image:
        return QStringLiteral("image");
    case ClipEntry::Kind::Files:
        return QStringLiteral("files");
    }
    return QStringLiteral("text");
}

std::optional<ClipEntry::Kind> kindFromString(const QString& s) {
    if (s == QLatin1String("text")) return ClipEntry::Kind::Text;
    if (s == QLatin1String("image")) return ClipEntry::Kind::Image;
    if (s == QLatin1String("files")) return ClipEntry::Kind::Files;
    return std::nullopt;
}

bool isKnownKey(const QString& key) {
    static const std::array<QLatin1StringView, 9> KNOWN = {
        QLatin1StringView("id"),    QLatin1StringView("kind"),   QLatin1StringView("text"),
        QLatin1StringView("files"), QLatin1StringView("image"),  QLatin1StringView("size"),
        QLatin1StringView("date"),  QLatin1StringView("source"), QLatin1StringView("pinned"),
    };
    return std::ranges::any_of(KNOWN, [&](QLatin1StringView k) { return key == k; });
}

QString extractPngSize(const QByteArray& data) {
    if (data.size() <= 24) return {};
    if (!std::equal(PNG_SIGNATURE.begin(), PNG_SIGNATURE.end(), data.constData())) return {};
    const quint32 w = qFromBigEndian<quint32>(data.constData() + 16);
    const quint32 h = qFromBigEndian<quint32>(data.constData() + 20);
    return QStringLiteral("%1×%2").arg(w).arg(h);
}

void ensurePrivateDir(const QString& path) {
    namespace fs = std::filesystem;
    const fs::path p = path.toStdString();
    std::error_code ec;
    if (fs::create_directories(p, ec))
        fs::permissions(p, fs::perms::owner_all, fs::perm_options::replace, ec);
}

} // namespace

QString ClipEntry::title() const {
    if (kind == Kind::Text) return firstNonEmptyTrimmedLine(text);
    if (kind == Kind::Image)
        return size.isEmpty() ? QStringLiteral("Image") : QStringLiteral("Image %1").arg(size);
    if (files.size() == 1) return QFileInfo(files.front()).fileName();
    return QStringLiteral("%1 fichiers").arg(files.size());
}

QString ClipEntry::detail() const {
    if (kind == Kind::Text) {
        const int lines = countLines(text);
        return QStringLiteral("%1 caractères · %2 ligne%3")
            .arg(text.size())
            .arg(lines)
            .arg(lines > 1 ? QStringLiteral("s") : QString());
    }
    if (kind == Kind::Image) {
        return size.isEmpty() ? QStringLiteral("Image PNG") : QStringLiteral("Image PNG · %1 px").arg(size);
    }
    return QStringLiteral("%1 élément(s)").arg(files.size());
}

QString ClipEntry::imagePath(const QString& clipDir) const {
    if (image.isEmpty() || image == QLatin1String(".") || image == QLatin1String("..")) return {};
    if (image.contains(u'/') || image.contains(u'\\') || QFileInfo(image).fileName() != image) return {};
    return QDir(clipDir).filePath(image);
}

QString ClipEntry::trimmed() const {
    return text.trimmed();
}

std::optional<std::array<double, 3>> ClipEntry::hexColor() const {
    if (kind != Kind::Text) return std::nullopt;
    const QString t = trimmed();
    QStringView digits(t);
    if (digits.startsWith(u'#')) digits = digits.sliced(1);
    if (digits.size() != 6) return std::nullopt;
    for (const QChar c : digits)
        if (!isHexDigit(c)) return std::nullopt;
    bool ok = false;
    const unsigned int v = digits.toUInt(&ok, 16);
    if (!ok) return std::nullopt;
    return std::array<double, 3>{
        static_cast<double>((v >> 16) & 0xFFu) / 255.0,
        static_cast<double>((v >> 8) & 0xFFu) / 255.0,
        static_cast<double>(v & 0xFFu) / 255.0,
    };
}

QString ClipEntry::hexColorString() const {
    const auto rgb = hexColor();
    if (!rgb) return {};
    const QString t = trimmed();
    const QString digits = t.startsWith(u'#') ? t.mid(1) : t;
    return QStringLiteral("#") + digits.toUpper();
}

bool ClipEntry::isLink() const {
    if (kind != Kind::Text) return false;
    const QString t = trimmed();
    if (!t.startsWith(QLatin1String("http://")) && !t.startsWith(QLatin1String("https://"))) return false;
    return std::ranges::none_of(t, [](QChar c) { return c.isSpace(); });
}

bool ClipEntry::looksLikeCode() const {
    if (kind != Kind::Text) return false;
    return text.contains(u'{') || text.contains(u'\t') || text.contains(QLatin1String(";\n")) ||
           text.contains(QLatin1String("=>")) || text.startsWith(QLatin1String("  "));
}

ItemKind ClipEntry::itemKind() const {
    if (kind == Kind::Image) return ItemKind::Image;
    if (kind == Kind::Files) return ItemKind::File;
    if (hexColor().has_value()) return ItemKind::Color;
    if (isLink()) return ItemKind::Link;
    return ItemKind::Text;
}

bool ClipEntry::sameContent(const ClipEntry& other) const {
    return kind == other.kind && kind != Kind::Image && text == other.text && files == other.files;
}

std::optional<ClipEntry> ClipEntry::fromJson(const QJsonObject& obj) {
    const auto kind = kindFromString(obj.value(QStringLiteral("kind")).toString());
    if (!kind) return std::nullopt;
    ClipEntry e;
    e.id = obj.value(QStringLiteral("id")).toString();
    if (e.id.isEmpty()) e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.kind = *kind;
    e.text = obj.value(QStringLiteral("text")).toString();
    if (const QJsonValue filesVal = obj.value(QStringLiteral("files")); filesVal.isArray()) {
        const QJsonArray arr = filesVal.toArray();
        e.files.reserve(static_cast<std::size_t>(arr.size()));
        for (const QJsonValue& item : arr)
            if (item.isString()) e.files.emplace_back(item.toString());
    }
    e.image = obj.value(QStringLiteral("image")).toString();
    if (const QJsonValue sizeVal = obj.value(QStringLiteral("size")); sizeVal.isString())
        e.size = sizeVal.toString();
    e.date = obj.value(QStringLiteral("date")).toDouble(0.0);
    if (const QJsonValue srcVal = obj.value(QStringLiteral("source")); srcVal.isString())
        e.source = srcVal.toString();
    e.pinned = obj.value(QStringLiteral("pinned")).toBool(false);

    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (!isKnownKey(it.key())) e.extra.insert(it.key(), it.value());
    }
    return e;
}

QJsonObject ClipEntry::toJson() const {
    QJsonObject obj = extra;
    obj.insert(QStringLiteral("id"), id);
    obj.insert(QStringLiteral("kind"), kindToString(kind));
    if (kind == Kind::Text) {
        obj.insert(QStringLiteral("text"), text);
    } else if (kind == Kind::Image) {
        obj.insert(QStringLiteral("image"), image);
        obj.insert(QStringLiteral("size"), size.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(size));
    } else if (kind == Kind::Files) {
        QJsonArray arr;
        for (const QString& f : files)
            arr.append(f);
        obj.insert(QStringLiteral("files"), arr);
    }
    obj.insert(QStringLiteral("date"), date);
    if (!source.isEmpty()) obj.insert(QStringLiteral("source"), source);
    if (pinned) obj.insert(QStringLiteral("pinned"), true);
    return obj;
}

ClipboardStore::ClipboardStore(QString indexPath, QString clipDir, Settings& settings, Clock clock,
                               QObject* parent)
    : QObject(parent), m_indexPath(std::move(indexPath)), m_clipDir(std::move(clipDir)), m_settings(settings),
      m_clock(std::move(clock)) {
    if (const auto loaded = JsonStore::load(m_indexPath); loaded && loaded->isArray()) {
        const QJsonArray arr = loaded->toArray();
        m_entries.reserve(static_cast<std::size_t>(arr.size()));
        for (const QJsonValue& v : arr) {
            if (!v.isObject()) continue;
            if (auto entry = ClipEntry::fromJson(v.toObject())) m_entries.emplace_back(std::move(*entry));
        }
    }
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(SAVE_DELAY_MS);
    connect(&m_saveTimer, &QTimer::timeout, this, &ClipboardStore::flush);
    connect(&m_settings, &Settings::changed, this, [this](const QString& key) {
        if (key == QLatin1String("clipboardLimit") || key == QLatin1String("clipboardRetentionDays")) prune();
    });
}

ClipboardStore::~ClipboardStore() {
    flush();
}

double ClipboardStore::now() const {
    return m_clock ? m_clock() : static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
}

const ClipEntry* ClipboardStore::findById(const QString& id) const {
    const auto it = std::ranges::find(m_entries, id, &ClipEntry::id);
    return it != m_entries.end() ? &*it : nullptr;
}

std::optional<QString> ClipboardStore::addText(const QString& text, const QString& source) {
    if (text.trimmed().isEmpty()) return std::nullopt;
    ClipEntry entry;
    entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    entry.kind = ClipEntry::Kind::Text;
    entry.text = text;
    entry.source = source;
    entry.date = now();
    return insertEntry(std::move(entry));
}

std::optional<QString> ClipboardStore::addFiles(std::vector<QString> files, const QString& source) {
    if (files.empty()) return std::nullopt;
    ClipEntry entry;
    entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    entry.kind = ClipEntry::Kind::Files;
    entry.files = std::move(files);
    entry.source = source;
    entry.date = now();
    return insertEntry(std::move(entry));
}

std::optional<QString> ClipboardStore::addImage(const QByteArray& pngData, const QString& source) {
    if (!m_settings.value(QStringLiteral("clipboardImages")).toBool()) return std::nullopt;
    if (pngData.isEmpty()) return std::nullopt;

    ensurePrivateDir(m_clipDir);
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString filename = id + QStringLiteral(".png");
    const QString path = QDir(m_clipDir).filePath(filename);
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return std::nullopt;
        file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        if (file.write(pngData) != pngData.size() || !file.flush()) {
            file.remove();
            return std::nullopt;
        }
    }

    ClipEntry entry;
    entry.id = id;
    entry.kind = ClipEntry::Kind::Image;
    entry.image = filename;
    entry.size = extractPngSize(pngData);
    entry.source = source;
    entry.date = now();
    return insertEntry(std::move(entry));
}

QString ClipboardStore::insertEntry(ClipEntry entry) {
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
        if (it->sameContent(entry)) {
            if (it->pinned) entry.pinned = true;
            if (entry.extra.isEmpty() && !it->extra.isEmpty()) entry.extra = it->extra;
            m_keys.erase(it->id);
            m_entries.erase(it);
            break;
        }
    }
    const QString id = entry.id;
    m_entries.insert(m_entries.begin(), std::move(entry));
    pruneInternal();
    markDirty();
    emit entriesChanged();
    return id;
}

bool ClipboardStore::setPinned(const QString& id, bool pinned) {
    const auto it = std::ranges::find(m_entries, id, &ClipEntry::id);
    if (it == m_entries.end()) return false;
    if (it->pinned == pinned) return true;
    it->pinned = pinned;
    markDirty();
    emit entriesChanged();
    return true;
}

bool ClipboardStore::togglePinned(const QString& id) {
    const auto it = std::ranges::find(m_entries, id, &ClipEntry::id);
    if (it == m_entries.end()) return false;
    it->pinned = !it->pinned;
    markDirty();
    emit entriesChanged();
    return true;
}

bool ClipboardStore::touch(const QString& id) {
    const auto it = std::ranges::find(m_entries, id, &ClipEntry::id);
    if (it == m_entries.end()) return false;
    ClipEntry moved = std::move(*it);
    m_entries.erase(it);
    moved.date = now();
    m_entries.insert(m_entries.begin(), std::move(moved));
    markDirty();
    emit entriesChanged();
    return true;
}

bool ClipboardStore::remove(const QString& id) {
    const auto it = std::ranges::find(m_entries, id, &ClipEntry::id);
    if (it == m_entries.end()) return false;
    discardEntry(*it);
    m_entries.erase(it);
    markDirty();
    emit entriesChanged();
    return true;
}

void ClipboardStore::clear(bool keepPinned) {
    bool changed = false;
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (keepPinned && it->pinned) {
            ++it;
        } else {
            discardEntry(*it);
            it = m_entries.erase(it);
            changed = true;
        }
    }
    if (changed) {
        markDirty();
        emit entriesChanged();
    }
}

bool ClipboardStore::pruneInternal() {
    bool removed = false;
    const int retentionDays = m_settings.value(QStringLiteral("clipboardRetentionDays")).toInt();
    if (retentionDays > 0) {
        const double cutoff = now() - static_cast<double>(retentionDays) * SECONDS_PER_DAY;
        for (auto it = m_entries.begin(); it != m_entries.end();) {
            if (!it->pinned && it->date < cutoff) {
                discardEntry(*it);
                it = m_entries.erase(it);
                removed = true;
            } else {
                ++it;
            }
        }
    }

    const int limit = std::max(0, m_settings.value(QStringLiteral("clipboardLimit")).toInt());
    while (static_cast<int>(m_entries.size()) > limit) {
        auto rit = std::ranges::find_if(std::views::reverse(m_entries),
                                        [](const ClipEntry& e) { return !e.pinned; });
        if (rit == m_entries.rend()) break;
        auto it = std::prev(rit.base());
        discardEntry(*it);
        m_entries.erase(it);
        removed = true;
    }
    return removed;
}

void ClipboardStore::prune() {
    if (pruneInternal()) {
        markDirty();
        emit entriesChanged();
    }
}

void ClipboardStore::flush() {
    if (!m_dirty) return;
    m_saveTimer.stop();
    QJsonArray arr;
    for (const ClipEntry& e : m_entries)
        arr.append(e.toJson());
    if (JsonStore::save(m_indexPath, arr, /*privateFile=*/true)) m_dirty = false;
}

QString ClipboardStore::searchKey(const ClipEntry& entry) const {
    if (const auto it = m_keys.find(entry.id); it != m_keys.end()) return it->second;
    QString base;
    if (entry.kind == ClipEntry::Kind::Text) {
        base = entry.text.left(MAX_SEARCH_TEXT_CHARS);
    } else if (entry.kind == ClipEntry::Kind::Files) {
        QStringList list;
        list.reserve(static_cast<qsizetype>(entry.files.size()));
        for (const QString& f : entry.files)
            list.append(f);
        base = list.join(u' ');
    } else {
        base = QStringLiteral("image ") + entry.size;
    }
    const QString key = fuzzy::fold(base + u' ' + entry.source);
    m_keys.emplace(entry.id, key);
    return key;
}

void ClipboardStore::discardEntry(const ClipEntry& entry) {
    m_keys.erase(entry.id);
    const QString path = entry.imagePath(m_clipDir);
    if (!path.isEmpty()) QFile::remove(path);
}

void ClipboardStore::markDirty() {
    m_dirty = true;
    if (!m_saveTimer.isActive()) m_saveTimer.start();
}

} // namespace hello
