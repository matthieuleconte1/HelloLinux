#include "agent/chats_mode.hpp"

#include "agent/agent_mode.hpp"

namespace hello::agent {

ChatsMode::ChatsMode(AgentService& service, QObject* parent) : Mode(parent), m_service(service) {}

std::vector<Item> ChatsMode::items(const QString& query) {
    return m_service.chatItems(query);
}

} // namespace hello::agent
