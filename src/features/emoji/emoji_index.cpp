#include "features/emoji/emoji_index.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <algorithm>
#include <ranges>

#include "core/json_store.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace {

constexpr char32_t VARIATION_SELECTOR_16 = 0xFE0F;

std::vector<Glyph> loadGlyphArray(const QString& path, bool isEmoji) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray()) return {};
    const QJsonArray arr = doc.array();
    std::vector<Glyph> out;
    out.reserve(static_cast<std::size_t>(arr.size()));
    for (const QJsonValue& item : arr) {
        const QJsonArray row = item.toArray();
        if (row.size() < 4) continue;
        out.emplace_back(Glyph{
            .id = row[0].toString(),
            .ch = row[1].toString(),
            .name = row[2].toString(),
            .key = row[3].toString(),
            .isEmoji = isEmoji,
        });
    }
    return out;
}

std::vector<std::pair<QString, std::vector<QString>>> loadAliases(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) return {};
    const QJsonObject obj = doc.object();
    std::vector<std::pair<QString, std::vector<QString>>> out;
    out.reserve(static_cast<std::size_t>(obj.size()));
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        const QJsonArray arr = it.value().toArray();
        std::vector<QString> values;
        values.reserve(static_cast<std::size_t>(arr.size()));
        for (const QJsonValue& v : arr)
            values.emplace_back(v.toString());
        out.emplace_back(it.key(), std::move(values));
    }
    return out;
}

} // namespace

QString Glyph::code() const {
    const QList<uint> codePoints = ch.toUcs4();
    QStringList parts;
    parts.reserve(codePoints.size());
    for (const uint cp : codePoints) {
        if (cp == VARIATION_SELECTOR_16) continue;
        parts.append(QStringLiteral("U+%1").arg(cp, 4, 16, u'0').toUpper());
    }
    return parts.join(u' ');
}

EmojiIndex::EmojiIndex(QString recentsPath, QString dataDir)
    : m_recentsPath(std::move(recentsPath)), m_dataDir(std::move(dataDir)) {
    if (const auto loaded = JsonStore::load(m_recentsPath); loaded && loaded->isArray()) {
        const QJsonArray arr = loaded->toArray();
        m_recents.reserve(static_cast<std::size_t>(arr.size()));
        for (const QJsonValue& v : arr)
            if (v.isString()) m_recents.emplace_back(v.toString());
    }
}

void EmojiIndex::warm() {
    if (m_loaded) return;
    m_loaded = true;
    m_emoji = loadGlyphArray(m_dataDir + QStringLiteral("/emoji.json"), true);
    m_symbols = loadGlyphArray(m_dataDir + QStringLiteral("/symbols.json"), false);
    m_aliases = loadAliases(m_dataDir + QStringLiteral("/aliases.json"));

    m_byChar.reserve(m_emoji.size() + m_symbols.size());
    for (std::size_t i = 0; i < m_emoji.size(); ++i)
        m_byChar.try_emplace(m_emoji[i].ch, true, i);
    for (std::size_t i = 0; i < m_symbols.size(); ++i)
        m_byChar.try_emplace(m_symbols[i].ch, false, i);
}

std::vector<QString> EmojiIndex::expandAlias(const QString& token) const {
    if (token.size() < 2) return {};
    std::vector<QString> out;
    for (const auto& [key, values] : m_aliases) {
        if (key == token || (token.size() >= 3 && key.startsWith(token))) {
            out.reserve(out.size() + values.size());
            for (const QString& v : values)
                out.emplace_back(v);
        }
    }
    return out;
}

std::vector<Glyph> EmojiIndex::search(const QString& query, GlyphFilter filter) {
    warm();

    const auto lookupByChar = [this](const QString& c) -> const Glyph* {
        const auto it = m_byChar.find(c);
        if (it == m_byChar.end()) return nullptr;
        const auto [isEmoji, idx] = it->second;
        return isEmoji ? &m_emoji[idx] : &m_symbols[idx];
    };

    const auto forEachPool = [&](auto&& fn) {
        std::size_t index = 0;
        if (filter == GlyphFilter::All || filter == GlyphFilter::Emoji) {
            for (const Glyph& g : m_emoji)
                fn(index++, g);
        }
        if (filter == GlyphFilter::All || filter == GlyphFilter::Symbols) {
            for (const Glyph& g : m_symbols)
                fn(index++, g);
        }
    };

    const QString q = fuzzy::fold(query).trimmed();
    if (q.isEmpty()) {
        std::vector<Glyph> out;
        const std::size_t poolSize = (filter == GlyphFilter::All)
                                         ? (m_emoji.size() + m_symbols.size())
                                         : (filter == GlyphFilter::Emoji ? m_emoji.size() : m_symbols.size());
        out.reserve(m_recents.size() + poolSize);
        for (const QString& ch : m_recents) {
            const Glyph* g = lookupByChar(ch);
            if (!g) continue;
            if (filter == GlyphFilter::All || g->isEmoji == (filter == GlyphFilter::Emoji)) {
                out.emplace_back(Glyph{
                    .id = QStringLiteral("recent-") + g->id,
                    .ch = g->ch,
                    .name = g->name,
                    .key = g->key,
                    .isEmoji = g->isEmoji,
                });
            }
        }
        forEachPool([&](std::size_t, const Glyph& g) { out.emplace_back(g); });
        return out;
    }

    const QStringList rawTokens = q.split(u' ', Qt::SkipEmptyParts);
    std::vector<std::vector<QString>> tokens;
    tokens.reserve(static_cast<std::size_t>(rawTokens.size()));
    for (const QString& t : rawTokens) {
        std::vector<QString> alts;
        alts.emplace_back(t);
        for (QString& a : expandAlias(t))
            alts.emplace_back(std::move(a));
        tokens.emplace_back(std::move(alts));
    }

    const QString spaceQuery = QStringLiteral(" ") + q;
    struct Hit {
        int rank;
        std::size_t order;
        const Glyph* glyph;
    };
    std::vector<Hit> hits;

    forEachPool([&](std::size_t i, const Glyph& g) {
        const bool matched = std::ranges::all_of(tokens, [&](const std::vector<QString>& alts) {
            return std::ranges::any_of(alts, [&](const QString& alt) { return g.key.contains(alt); });
        });
        if (!matched) return;
        const int rank = g.key.startsWith(q) ? 0 : (g.key.contains(spaceQuery) ? 1 : 2);
        hits.emplace_back(Hit{rank, i, &g});
    });

    std::ranges::sort(hits, [](const Hit& a, const Hit& b) {
        return a.rank != b.rank ? a.rank < b.rank : a.order < b.order;
    });

    std::vector<Glyph> result;
    result.reserve(hits.size() + 1);
    for (const Hit& h : hits)
        result.emplace_back(*h.glyph);

    // On a tapé / collé le caractère lui-même : on l'affiche en premier.
    const QString raw = query.trimmed();
    const Glyph* exact = lookupByChar(raw);
    if (!exact) exact = lookupByChar(raw + QChar(0xFE0F));
    if (exact && std::ranges::none_of(result, [&](const Glyph& g) { return g.id == exact->id; })) {
        result.insert(result.begin(), *exact);
    }
    return result;
}

void EmojiIndex::recordRecent(const QString& ch) {
    if (ch.isEmpty()) return;
    std::erase(m_recents, ch);
    m_recents.insert(m_recents.begin(), ch);
    if (m_recents.size() > MAX_RECENTS) m_recents.resize(MAX_RECENTS);
    saveRecents();
}

void EmojiIndex::clearRecents() {
    m_recents.clear();
    saveRecents();
}

void EmojiIndex::saveRecents() const {
    QJsonArray arr;
    for (const QString& ch : m_recents)
        arr.append(ch);
    JsonStore::save(m_recentsPath, arr);
}

QString EmojiIndex::filterKey(GlyphFilter filter) {
    switch (filter) {
    case GlyphFilter::All:
        return QStringLiteral("all");
    case GlyphFilter::Emoji:
        return QStringLiteral("emoji");
    case GlyphFilter::Symbols:
        return QStringLiteral("symbols");
    }
    return QStringLiteral("all");
}

QString EmojiIndex::filterTitle(GlyphFilter filter) {
    switch (filter) {
    case GlyphFilter::All:
        return QStringLiteral("Tout");
    case GlyphFilter::Emoji:
        return QStringLiteral("Emoji");
    case GlyphFilter::Symbols:
        return QStringLiteral("Symboles");
    }
    return QStringLiteral("Tout");
}

GlyphFilter EmojiIndex::filterFromKey(QStringView key) {
    if (key == QLatin1String("emoji")) return GlyphFilter::Emoji;
    if (key == QLatin1String("symbols")) return GlyphFilter::Symbols;
    return GlyphFilter::All;
}

GlyphFilter EmojiIndex::nextFilter(GlyphFilter filter) {
    switch (filter) {
    case GlyphFilter::All:
        return GlyphFilter::Emoji;
    case GlyphFilter::Emoji:
        return GlyphFilter::Symbols;
    case GlyphFilter::Symbols:
        return GlyphFilter::All;
    }
    return GlyphFilter::All;
}

} // namespace hello
