#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <memory>
#include <optional>
#include <vector>

namespace hello::agent {

// Un échange (chats.py:new_turn) : la demande et ce qui en est sorti. kind : answer | done | code.
QJsonObject newTurn(int level, const QString& request, const QString& answer, const QString& kind,
                    const QStringList& steps, const QStringList& attachments,
                    const std::optional<QString>& sessionId, const QString& engine);

// Une conversation : la première demande et ses questions de suite. Les échanges restent en JSON pour garder
// les clés que la 3.0 ne connaît pas.
struct Conversation {
    Conversation();

    QString id;
    std::vector<QJsonObject> turns;
    QJsonObject extra;

    static Conversation load(const QJsonObject& data);
    QJsonObject dump() const;

    QString title() const;
    double updated() const;
    // Échanges précédents, joints aux prompts (les plus récents, réponses abrégées).
    QString transcript() const;
};

// Historique des conversations, gardé dans chats.json (0600), relisible par Hello 2.1.
class ChatStore : public QObject {
    Q_OBJECT

signals:
    void changed();

public:
    static constexpr std::size_t LIMIT = 200;

    explicit ChatStore(QString path, QObject* parent = nullptr);

    const std::vector<std::shared_ptr<Conversation>>& conversations() const { return m_conversations; }
    // Enregistre la conversation (nouvelle ou prolongée) et la remonte en tête.
    void save(const std::shared_ptr<Conversation>& conversation);
    void remove(const QString& id);
    void clear();
    std::vector<std::shared_ptr<Conversation>> search(const QString& query) const;

private:
    void write();

    QString m_path;
    std::vector<std::shared_ptr<Conversation>> m_conversations;
};

} // namespace hello::agent
