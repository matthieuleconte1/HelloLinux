#pragma once

#include <QString>
#include <vector>

#include "core/registries.hpp"

namespace hello::agent {

class AgentService;

// Mode « chats » : les conversations passées.
class ChatsMode : public Mode {
    Q_OBJECT

public:
    explicit ChatsMode(AgentService& service, QObject* parent = nullptr);

    QString id() const override { return QStringLiteral("chats"); }
    QString title() const override { return QStringLiteral("Conversations"); }
    QString icon() const override { return QStringLiteral("hello-chats-symbolic"); }
    QString placeholder() const override {
        return QStringLiteral("Rechercher dans les conversations avec l'IA…");
    }
    QString emptyText() const override {
        return QStringLiteral("Aucune conversation avec l'IA pour l'instant");
    }
    std::vector<Item> items(const QString& query) override;

private:
    AgentService& m_service;
};

} // namespace hello::agent
