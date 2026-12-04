#pragma once

#include <QHashFunctions>
#include <QString>
#include <QStringView>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hello {

// Emoji ou symbole Unicode (miroir de hello/glyphs.py:Glyph).
struct Glyph {
    QString id;
    QString ch;
    QString name;
    QString key;
    bool isEmoji = false;

    // « U+1F60D » ou « U+1F1E9 U+1F1EA », en ignorant U+FE0F comme glyphs.py.
    QString code() const;
};

enum class GlyphFilter { All, Emoji, Symbols };

// Index paresseux des emoji, symboles, drapeaux et alias fr/en + historique récent (recent_glyphs.json).
class EmojiIndex {
public:
    static constexpr std::size_t MAX_RECENTS = 22;

    explicit EmojiIndex(QString recentsPath, QString dataDir = QStringLiteral(":/data/emoji"));

    void warm();
    std::vector<Glyph> search(const QString& query, GlyphFilter filter);

    void recordRecent(const QString& ch);
    void clearRecents();
    const std::vector<QString>& recents() const { return m_recents; }

    static QString filterKey(GlyphFilter filter);
    static QString filterTitle(GlyphFilter filter);
    static GlyphFilter filterFromKey(QStringView key);
    static GlyphFilter nextFilter(GlyphFilter filter);

private:
    std::vector<QString> expandAlias(const QString& token) const;
    void saveRecents() const;

    QString m_recentsPath;
    QString m_dataDir;
    bool m_loaded = false;
    std::vector<Glyph> m_emoji;
    std::vector<Glyph> m_symbols;
    std::vector<std::pair<QString, std::vector<QString>>> m_aliases;
    std::unordered_map<QString, std::pair<bool, std::size_t>> m_byChar;
    std::vector<QString> m_recents;
};

} // namespace hello
