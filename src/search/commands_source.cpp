#include "search/commands_source.hpp"

#include <QStandardPaths>
#include <algorithm>
#include <array>
#include <map>
#include <ranges>

#include "core/launcher_model.hpp"
#include "core/settings.hpp"
#include "search/app_index.hpp"
#include "search/apps_source.hpp"
#include "search/fuzzy.hpp"
#include "search/usage.hpp"

namespace hello {

namespace {

constexpr int KEYWORD_MATCH_SCORE = 520;
constexpr int TOP_RECENTS_CANDIDATES = 12;
constexpr std::size_t MAX_RECENTS = 6;
constexpr int HINT_RECENTS_THRESHOLD = 3;

struct TerminalDisplay {
    const char* cmd;
    const char* label;
};

constexpr auto TERMINAL_LABELS = std::to_array<TerminalDisplay>({
    {"ghostty", "Ghostty"},
    {"kitty", "kitty"},
    {"wezterm", "WezTerm"},
    {"alacritty", "Alacritty"},
    {"foot", "foot"},
    {"konsole", "Konsole"},
    {"gnome-terminal", "Terminal GNOME"},
    {"ptyxis", "Ptyxis"},
    {"xfce4-terminal", "Terminal Xfce"},
    {"xterm", "XTerm"},
});

QString terminalDisplayName(const Settings& settings) {
    const QString preferred = settings.value(QStringLiteral("terminal")).toString();
    QString firstInstalled;
    for (const TerminalDisplay& t : TERMINAL_LABELS) {
        const QString cmd = QString::fromLatin1(t.cmd);
        if (QStandardPaths::findExecutable(cmd).isEmpty()) continue;
        if (cmd == preferred) return QString::fromUtf8(t.label);
        if (firstInstalled.isEmpty()) firstInstalled = QString::fromUtf8(t.label);
    }
    return firstInstalled.isEmpty() ? QStringLiteral("XTerm") : firstInstalled;
}

} // namespace

Item makeCommandItem(const Command& cmd, const QString& query, Usage& usage) {
    Item item;
    item.id = cmd.id;
    item.title = cmd.title;
    if (!cmd.subtitle.isEmpty()) item.subtitle = cmd.subtitle;
    item.icon = cmd.icon;
    item.kind = ItemKind::Command;
    item.accessory = QStringLiteral("Commande");
    item.primary = Action{cmd.actionTitle, [id = cmd.id, query, action = cmd.action, &usage] {
                              usage.record(id, query);
                              if (action) action();
                          }};
    item.secondary = cmd.secondary;
    return item;
}

CommandsSource::CommandsSource(Registries& registries, Usage& usage)
    : m_registries(registries), m_usage(usage) {}

void CommandsSource::collect(const RootQuery& query, std::vector<Scored>& out) {
    for (const Command& cmd : m_registries.commands()) {
        const QString foldedTitle = fuzzy::fold(cmd.title);
        std::optional<int> s = fuzzy::score(query.folded, foldedTitle);
        if (!s) {
            const QString foldedKeys = foldedTitle + u' ' + fuzzy::fold(cmd.keywords);
            if (fuzzy::wordsMatch(query.folded, foldedKeys)) s = KEYWORD_MATCH_SCORE;
        }
        if (!s) continue;
        const int total = *s + m_usage.boost(cmd.id, query.folded);
        out.push_back({total, [this, cmd, q = query.trimmed] { return makeCommandItem(cmd, q, m_usage); }});
    }
}

SuggestionsSource::SuggestionsSource(AppIndex& apps, Registries& registries, Usage& usage, Settings& settings,
                                     LauncherModel& launcher)
    : m_apps(apps), m_registries(registries), m_usage(usage), m_settings(settings), m_launcher(launcher) {}

std::optional<std::vector<Item>> SuggestionsSource::intercept(const RootQuery& query) {
    if (!query.trimmed.isEmpty()) return std::nullopt;
    if (m_settings.value(QStringLiteral("focusMode")).toBool()) return std::vector<Item>{};

    std::vector<Item> out;

    std::map<QString, const App*> byApp;
    for (const App& app : m_apps.apps())
        byApp.emplace(app.id, &app);

    const auto& commands = m_registries.commands();
    std::map<QString, const Command*> byCmd;
    for (const Command& cmd : commands)
        byCmd.emplace(cmd.id, &cmd);

    const QHash<QString, QList<int>> running = m_apps.running();

    if (m_settings.value(QStringLiteral("showRecents")).toBool()) {
        for (const QString& itemId : m_usage.top(TOP_RECENTS_CANDIDATES)) {
            if (out.size() >= MAX_RECENTS) break;
            if (const auto ait = byApp.find(itemId); ait != byApp.end()) {
                const App& app = *ait->second;
                Item item = makeAppItem(app, running.value(app.desktopId), QString(), m_apps, m_usage,
                                        m_settings, m_launcher);
                item.section = QStringLiteral("Récents");
                out.emplace_back(std::move(item));
            } else if (const auto cit = byCmd.find(itemId); cit != byCmd.end()) {
                Item item = makeCommandItem(*cit->second, QString(), m_usage);
                item.section = QStringLiteral("Récents");
                out.emplace_back(std::move(item));
            }
        }
    }

    for (const Command& cmd : commands) {
        if (!cmd.suggested) continue;
        const bool alreadyPresent =
            std::ranges::any_of(out, [&cmd](const Item& item) { return item.id == cmd.id; });
        if (alreadyPresent) continue;
        Item item = makeCommandItem(cmd, QString(), m_usage);
        item.section = QStringLiteral("Commandes");
        out.emplace_back(std::move(item));
    }

    const auto recentsCount = std::ranges::count_if(
        out, [](const Item& item) { return item.section == QStringLiteral("Récents"); });
    if (recentsCount < HINT_RECENTS_THRESHOLD) {
        Item hint;
        hint.id = QStringLiteral("hint.shell");
        hint.section = QStringLiteral("Terminal");
        hint.title = QStringLiteral("cd ~/dossier   ·   > commande shell");
        hint.subtitle =
            QStringLiteral(
                "« cd ./code » ouvre ~/code dans le gestionnaire de fichiers · Ctrl ↵ l'ouvre dans %1")
                .arg(terminalDisplayName(m_settings));
        hint.icon = Icon::symbol(QStringLiteral("hello-terminal-symbolic"));
        hint.kind = ItemKind::Terminal;
        hint.primary =
            Action{QStringLiteral("Essayer"), [this] { m_launcher.setQuery(QStringLiteral("cd ~/")); }};
        out.emplace_back(std::move(hint));
    }

    return out;
}

} // namespace hello
