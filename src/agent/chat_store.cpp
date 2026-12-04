#include "agent/chat_store.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QUuid>
#include <algorithm>
#include <ranges>

#include "core/json_store.hpp"

namespace hello::agent {

namespace {

constexpr qsizetype TRANSCRIPT_TURNS = 8;
constexpr qsizetype ANSWER_LIMIT = 1500;

QString uuid() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// Les `limit` premiers caractères (points de code, comme en Python).
QString leftPoints(const QString& s, qsizetype limit, bool& cut) {
    qsizetype points = 0;
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (points == limit) {
            cut = true;
            return s.left(i);
        }
        if (s[i].isHighSurrogate() && i + 1 < s.size() && s[i + 1].isLowSurrogate()) ++i;
        ++points;
    }
    cut = false;
    return s;
}

QJsonArray strings(const QStringList& list) {
    QJsonArray out;
    for (const QString& s : list)
        out.append(s);
    return out;
}

} // namespace

QJsonObject newTurn(int level, const QString& request, const QString& answer, const QString& kind,
                    const QStringList& steps, const QStringList& attachments,
                    const std::optional<QString>& sessionId, const QString& engine) {
    constexpr double MS = 1000.0;
    return {{QStringLiteral("id"), uuid()},
            {QStringLiteral("date"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / MS},
            {QStringLiteral("level"), level},
            {QStringLiteral("request"), request},
            {QStringLiteral("answer"), answer},
            {QStringLiteral("kind"), kind},
            {QStringLiteral("steps"), strings(steps)},
            {QStringLiteral("attachments"), strings(attachments)},
            {QStringLiteral("sessionID"), sessionId ? QJsonValue(*sessionId) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("engine"), engine}};
}

Conversation::Conversation() : id(uuid()) {}

Conversation Conversation::load(const QJsonObject& data) {
    Conversation c;
    if (const QJsonValue id = data.value(QStringLiteral("id")); id.isString() && !id.toString().isEmpty())
        c.id = id.toString();
    for (const QJsonValue& t : data.value(QStringLiteral("turns")).toArray()) {
        const QJsonObject turn = t.toObject();
        // Comme la 2.1 : un échange sans demande est écarté.
        if (t.isObject() && turn.contains(QStringLiteral("request")) &&
            !turn.value(QStringLiteral("request")).isNull())
            c.turns.push_back(turn);
    }
    c.extra = data;
    c.extra.remove(QStringLiteral("id"));
    c.extra.remove(QStringLiteral("turns"));
    return c;
}

QJsonObject Conversation::dump() const {
    QJsonObject out = extra;
    out.insert(QStringLiteral("id"), id);
    QJsonArray list;
    for (const QJsonObject& t : turns)
        list.append(t);
    out.insert(QStringLiteral("turns"), list);
    return out;
}

QString Conversation::title() const {
    return turns.empty() ? QString() : turns.front().value(QStringLiteral("request")).toString();
}

double Conversation::updated() const {
    return turns.empty() ? 0.0 : turns.back().value(QStringLiteral("date")).toDouble();
}

QString Conversation::transcript() const {
    QStringList parts;
    const auto start = turns.size() > TRANSCRIPT_TURNS ? turns.end() - TRANSCRIPT_TURNS : turns.begin();
    for (const QJsonObject& turn : std::ranges::subrange(start, turns.end())) {
        bool cut = false;
        QString answer = leftPoints(turn.value(QStringLiteral("answer")).toString(), ANSWER_LIMIT, cut);
        if (cut) answer += QStringLiteral("…");
        QStringList files;
        for (const QJsonValue& f : turn.value(QStringLiteral("attachments")).toArray())
            files.append(f.toString());
        const QString attached =
            files.isEmpty() ? QString()
                            : QStringLiteral("\n(attached: %1)").arg(files.join(QStringLiteral(", ")));
        const QString what = turn.value(QStringLiteral("kind")).toString() == u"code"
                                 ? QStringLiteral("sent to a coding session in the terminal")
                                 : QStringLiteral("answered");
        parts.append(QStringLiteral("User: ") + turn.value(QStringLiteral("request")).toString() + attached +
                     QStringLiteral("\nAssistant (") + what + QStringLiteral("): ") + answer);
    }
    return parts.join(QStringLiteral("\n\n"));
}

ChatStore::ChatStore(QString path, QObject* parent) : QObject(parent), m_path(std::move(path)) {
    const auto data = JsonStore::load(m_path);
    if (!data || !data->isArray()) return;
    for (const QJsonValue& c : data->toArray())
        if (c.isObject())
            m_conversations.push_back(std::make_shared<Conversation>(Conversation::load(c.toObject())));
}

void ChatStore::save(const std::shared_ptr<Conversation>& conversation) {
    if (!conversation || conversation->turns.empty()) return;
    std::erase_if(m_conversations, [&](const auto& c) { return c->id == conversation->id; });
    m_conversations.insert(m_conversations.begin(), conversation);
    if (m_conversations.size() > LIMIT) m_conversations.resize(LIMIT);
    write();
}

void ChatStore::remove(const QString& id) {
    if (std::erase_if(m_conversations, [&](const auto& c) { return c->id == id; }) > 0) write();
}

void ChatStore::clear() {
    m_conversations.clear();
    write();
}

std::vector<std::shared_ptr<Conversation>> ChatStore::search(const QString& query) const {
    const QString q = query.trimmed().toLower();
    if (q.isEmpty()) return m_conversations;
    std::vector<std::shared_ptr<Conversation>> out;
    for (const auto& c : m_conversations) {
        const bool found = std::ranges::any_of(c->turns, [&q](const QJsonObject& t) {
            return t.value(QStringLiteral("request")).toString().toLower().contains(q) ||
                   t.value(QStringLiteral("answer")).toString().toLower().contains(q);
        });
        if (found) out.push_back(c);
    }
    return out;
}

void ChatStore::write() {
    QJsonArray out;
    for (const auto& c : m_conversations)
        out.append(c->dump());
    JsonStore::save(m_path, out, true);
    emit changed();
}

} // namespace hello::agent
