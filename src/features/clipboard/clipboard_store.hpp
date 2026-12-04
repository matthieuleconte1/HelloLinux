#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>
#include <array>
#include <functional>
#include <optional>
#include <unordered_map>
#include <vector>

#include "core/item.hpp"

namespace hello {

class Settings;

// Entrée de l'historique du presse-papiers (format compatible clipboard.json de Hello 2.1.4).
struct ClipEntry {
    enum class Kind { Text, Image, Files };

    QString id;
    Kind kind = Kind::Text;
    QString text;
    std::vector<QString> files;
    QString image;
    QString size;
    double date = 0.0;
    QString source;
    bool pinned = false;
    QJsonObject extra;

    QString title() const;
    QString detail() const;
    QString imagePath(const QString& clipDir) const;
    QString trimmed() const;
    std::optional<std::array<double, 3>> hexColor() const;
    QString hexColorString() const;
    bool isLink() const;
    bool looksLikeCode() const;
    ItemKind itemKind() const;
    bool sameContent(const ClipEntry& other) const;

    static std::optional<ClipEntry> fromJson(const QJsonObject& obj);
    QJsonObject toJson() const;
};

// Historique persistant du presse-papiers : dédoublonnage, limite, rétention, épinglés et images.
class ClipboardStore : public QObject {
    Q_OBJECT

public:
    using Clock = std::function<double()>;

    ClipboardStore(QString indexPath, QString clipDir, Settings& settings, Clock clock = {},
                   QObject* parent = nullptr);
    ~ClipboardStore() override;

    const std::vector<ClipEntry>& entries() const { return m_entries; }
    const QString& clipDir() const { return m_clipDir; }
    const ClipEntry* findById(const QString& id) const;

    std::optional<QString> addText(const QString& text, const QString& source = {});
    std::optional<QString> addFiles(std::vector<QString> files, const QString& source = {});
    std::optional<QString> addImage(const QByteArray& pngData, const QString& source = {});

    bool setPinned(const QString& id, bool pinned);
    bool togglePinned(const QString& id);
    bool touch(const QString& id);
    bool remove(const QString& id);
    void clear(bool keepPinned = false);
    void prune();
    void flush();

    QString searchKey(const ClipEntry& entry) const;

signals:
    void entriesChanged();

private:
    double now() const;
    QString insertEntry(ClipEntry entry);
    bool pruneInternal();
    void discardEntry(const ClipEntry& entry);
    void markDirty();

    QString m_indexPath;
    QString m_clipDir;
    Settings& m_settings;
    Clock m_clock;
    std::vector<ClipEntry> m_entries;
    mutable std::unordered_map<QString, QString> m_keys;
    QTimer m_saveTimer;
    bool m_dirty = false;
};

} // namespace hello
