#include "core/registries.hpp"

#include <algorithm>

namespace hello {

void Registries::addCommand(Command command) {
    m_commands.emplace_back(std::move(command));
}

void Registries::setCommandSubtitle(const QString& id, const QString& subtitle) {
    const auto it = std::ranges::find_if(m_commands, [&id](const Command& cmd) { return cmd.id == id; });
    if (it != m_commands.end()) it->subtitle = subtitle;
}

const std::vector<Command>& Registries::commands() const {
    return m_commands;
}

void Registries::addRootSource(std::unique_ptr<RootSource> source) {
    const auto placement = source->placement();
    const int priority = source->priority();
    // Gardée triée par placement puis priorité ; à égalité, l'ordre d'ajout.
    const auto pos = std::ranges::upper_bound(
        m_sources, std::pair{placement, priority}, std::less{},
        [](const std::unique_ptr<RootSource>& s) { return std::pair{s->placement(), s->priority()}; });
    m_sources.insert(pos, std::move(source));
}

const std::vector<std::unique_ptr<RootSource>>& Registries::rootSources() const {
    return m_sources;
}

void Registries::addMode(Mode* mode) {
    mode->setParent(&m_modeOwner);
    m_modes.emplace_back(mode);
}

Mode* Registries::mode(const QString& id) const {
    const auto it = std::ranges::find_if(m_modes, [&id](const Mode* m) { return m->id() == id; });
    return it == m_modes.end() ? nullptr : *it;
}

} // namespace hello
