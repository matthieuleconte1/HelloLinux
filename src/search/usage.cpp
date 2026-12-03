#include "search/usage.hpp"

#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ranges>

#include "core/json_store.hpp"
#include "core/settings.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace {

constexpr int SAVE_DELAY_MS = 2000;
constexpr std::size_t MAX_RECENT = 60;
constexpr qsizetype MAX_PREFIX_LEN = 8;
constexpr qsizetype MAX_SHORTCUT_LEN = 4;
constexpr double SECONDS_PER_DAY = 86400.0;

constexpr double recencyWeight(double days) {
    if (days < 1.0) return 100.0;
    if (days < 4.0) return 80.0;
    if (days < 14.0) return 60.0;
    if (days < 31.0) return 40.0;
    if (days < 90.0) return 20.0;
    return 10.0;
}

double wallClockSeconds() {
    const auto sinceEpoch = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration<double>(sinceEpoch).count();
}

QDate localDate(double timestamp) {
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(std::floor(timestamp))).date();
}

} // namespace

Usage::Usage(QString path, Settings& settings, std::function<double()> now, QObject* parent)
    : QObject(parent), m_path(std::move(path)), m_settings(settings), m_now(std::move(now)) {
    load();
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(SAVE_DELAY_MS);
    connect(&m_saveTimer, &QTimer::timeout, this, &Usage::flush);
}

Usage::~Usage() {
    flush();
}

double Usage::currentTime() const {
    return m_now ? m_now() : wallClockSeconds();
}

void Usage::load() {
    const auto loaded = JsonStore::load(m_path);
    if (!loaded || !loaded->isObject()) return;

    const QJsonObject root = loaded->toObject();
    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        if (!it.value().isObject()) {
            m_extraRoot.insert(it.key(), it.value());
            continue;
        }
        const QJsonObject obj = it.value().toObject();
        Entry entry;
        entry.count = obj.value(QStringLiteral("count")).toInt(0);
        entry.first = obj.value(QStringLiteral("first")).toDouble(0.0);
        entry.last = obj.value(QStringLiteral("last")).toDouble(0.0);

        const QJsonArray recentArr = obj.value(QStringLiteral("recent")).toArray();
        entry.recent.reserve(static_cast<std::size_t>(recentArr.size()));
        for (const QJsonValue& v : recentArr) {
            if (v.isDouble()) entry.recent.emplace_back(v.toDouble());
        }

        const QJsonObject queriesObj = obj.value(QStringLiteral("queries")).toObject();
        for (auto qit = queriesObj.constBegin(); qit != queriesObj.constEnd(); ++qit) {
            if (qit.value().isDouble()) entry.queries[qit.key()] = qit.value().toInt();
        }

        for (auto fit = obj.constBegin(); fit != obj.constEnd(); ++fit) {
            const QString& k = fit.key();
            if (k != QLatin1String("count") && k != QLatin1String("first") && k != QLatin1String("last") &&
                k != QLatin1String("recent") && k != QLatin1String("queries")) {
                entry.extra.insert(k, fit.value());
            }
        }
        m_entries.emplace(it.key(), std::move(entry));
    }
}

void Usage::scheduleSave() {
    if (!m_saveTimer.isActive()) m_saveTimer.start();
}

void Usage::flush() {
    if (!m_saveTimer.isActive()) return;
    m_saveTimer.stop();

    QJsonObject root = m_extraRoot;
    for (const auto& [id, entry] : m_entries) {
        QJsonObject obj = entry.extra;
        obj.insert(QStringLiteral("count"), entry.count);
        obj.insert(QStringLiteral("first"), entry.first);
        obj.insert(QStringLiteral("last"), entry.last);

        QJsonArray recentArr;
        for (const double ts : entry.recent)
            recentArr.append(ts);
        obj.insert(QStringLiteral("recent"), recentArr);

        QJsonObject queriesObj;
        for (const auto& [prefix, hits] : entry.queries)
            queriesObj.insert(prefix, hits);
        obj.insert(QStringLiteral("queries"), queriesObj);

        root.insert(id, obj);
    }
    JsonStore::save(m_path, root);
}

void Usage::record(const QString& id, const QString& query) {
    const double now = currentTime();
    auto [it, inserted] = m_entries.try_emplace(id);
    Entry& entry = it->second;
    if (inserted) entry.first = now;

    entry.count += 1;
    entry.last = now;
    entry.recent.emplace_back(now);
    if (entry.recent.size() > MAX_RECENT) {
        entry.recent.erase(entry.recent.begin(),
                           entry.recent.begin() +
                               static_cast<std::ptrdiff_t>(entry.recent.size() - MAX_RECENT));
    }

    const QString folded = fuzzy::fold(query.trimmed());
    if (!folded.isEmpty() && m_settings.value(QStringLiteral("learnQueries")).toBool()) {
        const qsizetype maxLen = std::min(folded.size(), MAX_PREFIX_LEN);
        for (qsizetype len = 1; len <= maxLen; ++len)
            entry.queries[folded.left(len)] += 1;
    }

    scheduleSave();
}

double Usage::frecencyAt(const Entry& entry, double now) const {
    if (entry.count <= 0) return 0.0;
    if (entry.recent.empty()) return static_cast<double>(entry.count) * 10.0;
    double weightSum = 0.0;
    for (const double ts : entry.recent)
        weightSum += recencyWeight((now - ts) / SECONDS_PER_DAY);
    return static_cast<double>(entry.count) * weightSum / static_cast<double>(entry.recent.size());
}

double Usage::frecency(const QString& id) const {
    const auto it = m_entries.find(id);
    if (it == m_entries.end()) return 0.0;
    return frecencyAt(it->second, currentTime());
}

int Usage::boost(const QString& id, const QString& folded) const {
    const double f = m_settings.value(QStringLiteral("frecencyRanking")).toBool() ? frecency(id) : 0.0;
    int bonus = f > 0.0 ? std::min(250, static_cast<int>(60.0 * std::log2(1.0 + f / 40.0))) : 0;

    if (m_settings.value(QStringLiteral("learnQueries")).toBool()) {
        if (const auto it = m_entries.find(id); it != m_entries.end()) {
            if (const auto qit = it->second.queries.find(folded);
                qit != it->second.queries.end() && qit->second > 0) {
                bonus += std::min(450, 150 + qit->second * 60);
            }
        }
    }
    return bonus;
}

QStringList Usage::top(int n) const {
    if (n <= 0 || m_entries.empty()) return {};
    const double now = currentTime();
    std::vector<std::pair<double, QString>> scored;
    scored.reserve(m_entries.size());
    for (const auto& [id, entry] : m_entries)
        scored.emplace_back(frecencyAt(entry, now), id);

    std::ranges::sort(scored, [](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first > b.first;
        return a.second > b.second;
    });

    const std::size_t count = std::min(scored.size(), static_cast<std::size_t>(n));
    QStringList out;
    out.reserve(static_cast<qsizetype>(count));
    for (std::size_t i = 0; i < count; ++i)
        out.append(scored[i].second);
    return out;
}

int Usage::launches(const QString& id, int days) const {
    const auto it = m_entries.find(id);
    if (it == m_entries.end()) return 0;
    const double limit = currentTime() - static_cast<double>(days) * SECONDS_PER_DAY;
    return static_cast<int>(
        std::ranges::count_if(it->second.recent, [limit](double ts) { return ts > limit; }));
}

QList<int> Usage::daily(const QString& id, int days) const {
    if (days <= 0) return {};
    QList<int> buckets(days, 0);
    const auto it = m_entries.find(id);
    if (it == m_entries.end()) return buckets;

    const QDate today = localDate(currentTime());
    for (const double ts : it->second.recent) {
        const qint64 diff = localDate(ts).daysTo(today);
        if (diff >= 0 && diff < days) buckets[days - 1 - static_cast<qsizetype>(diff)] += 1;
    }
    return buckets;
}

QStringList Usage::shortcuts(const QString& id, int limit) const {
    if (limit <= 0) return {};
    const auto it = m_entries.find(id);
    if (it == m_entries.end()) return {};

    std::vector<std::pair<QString, int>> shortQueries;
    shortQueries.reserve(it->second.queries.size());
    for (const auto& [q, hits] : it->second.queries) {
        if (q.size() <= MAX_SHORTCUT_LEN) shortQueries.emplace_back(q, hits);
    }

    std::ranges::stable_sort(shortQueries, [](const auto& a, const auto& b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first.size() < b.first.size();
    });

    const std::size_t count = std::min(shortQueries.size(), static_cast<std::size_t>(limit));
    QStringList out;
    out.reserve(static_cast<qsizetype>(count));
    for (std::size_t i = 0; i < count; ++i)
        out.append(shortQueries[i].first);
    return out;
}

int Usage::count(const QString& id) const {
    const auto it = m_entries.find(id);
    return it == m_entries.end() ? 0 : it->second.count;
}

double Usage::last(const QString& id) const {
    const auto it = m_entries.find(id);
    return it == m_entries.end() ? 0.0 : it->second.last;
}

QStringList Usage::ids() const {
    QStringList out;
    out.reserve(static_cast<qsizetype>(m_entries.size()));
    for (const auto& [id, _] : m_entries)
        out.append(id);
    return out;
}

void Usage::forget(const QString& id) {
    if (m_entries.erase(id) > 0) scheduleSave();
}

void Usage::reset() {
    m_entries.clear();
    m_extraRoot = QJsonObject{};
    scheduleSave();
}

} // namespace hello
