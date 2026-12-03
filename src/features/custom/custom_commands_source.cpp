#include "features/custom/custom_commands_source.hpp"

#include <QVariantList>
#include <QVariantMap>

#include "core/launcher_model.hpp"
#include "core/settings.hpp"
#include "features/shell/desktop_actions.hpp"
#include "features/shell/output_host.hpp"
#include "search/fuzzy.hpp"
#include "search/usage.hpp"

namespace hello {

namespace {

constexpr int ARG_MATCH_SCORE = 1200;
constexpr int KEYWORD_PREFIX_SCORE = 950;

QString modeAccessory(const QString& mode) {
    if (mode == QLatin1String("app")) return QStringLiteral("Dans Hello");
    if (mode == QLatin1String("terminal")) return QStringLiteral("Dans le terminal");
    if (mode == QLatin1String("silent")) return QStringLiteral("En silence");
    return {};
}

} // namespace

CustomCommandsSource::CustomCommandsSource(Settings& settings, Usage& usage, LauncherModel& launcher,
                                           DesktopActions& desktop, OutputHost& outputHost)
    : m_settings(settings), m_usage(usage), m_launcher(launcher), m_desktop(desktop),
      m_outputHost(outputHost) {}

std::vector<CustomCommandSpec> CustomCommandsSource::loadSpecs(const Settings& settings) {
    const QVariantList list = settings.value(QStringLiteral("customCommands")).toList();
    std::vector<CustomCommandSpec> out;
    out.reserve(static_cast<std::size_t>(list.size()));
    for (const QVariant& entry : list) {
        const QVariantMap map = entry.toMap();
        CustomCommandSpec spec;
        spec.id = map.value(QStringLiteral("id")).toString();
        spec.name = map.value(QStringLiteral("name")).toString();
        spec.keyword = map.value(QStringLiteral("keyword")).toString();
        spec.command = map.value(QStringLiteral("command")).toString();
        spec.mode = map.value(QStringLiteral("mode")).toString();
        if (!spec.name.isEmpty() && !spec.command.isEmpty()) out.emplace_back(std::move(spec));
    }
    return out;
}

void CustomCommandsSource::collect(const RootQuery& query, std::vector<Scored>& out) {
    const QString lowerTrimmed = query.trimmed.toLower();
    for (const CustomCommandSpec& spec : loadSpecs(m_settings)) {
        const QString keyword = spec.keyword.toLower();
        if (spec.command.contains(QLatin1String("{}")) && !keyword.isEmpty() &&
            lowerTrimmed.startsWith(keyword + u' ')) {
            const QString argument = query.trimmed.mid(keyword.size() + 1);
            out.push_back(
                {ARG_MATCH_SCORE, [this, spec, argument] { return makeCustomItem(spec, argument); }});
            continue;
        }

        const QString foldedName = fuzzy::fold(spec.name);
        std::optional<int> s;
        if (!keyword.isEmpty() && !query.folded.isEmpty() && keyword.startsWith(query.folded)) {
            s = KEYWORD_PREFIX_SCORE;
        } else {
            s = fuzzy::score(query.folded, foldedName);
        }
        if (!s) continue;
        const int total = *s + m_usage.boost(QStringLiteral("custom:") + spec.id, query.folded);
        out.push_back({total, [this, spec] { return makeCustomItem(spec, std::nullopt); }});
    }
}

Item CustomCommandsSource::makeCustomItem(const CustomCommandSpec& spec,
                                          const std::optional<QString>& argument) const {
    QString command = spec.command;
    if (argument) command.replace(QLatin1String("{}"), *argument);
    const bool needsArgument = !argument.has_value() && spec.command.contains(QLatin1String("{}"));
    const QString usageId = QStringLiteral("custom:") + spec.id;

    Item item;
    item.id = QStringLiteral("custom:%1%2").arg(spec.id, argument.value_or(QString()));
    item.title = argument ? QStringLiteral("%1 : %2").arg(spec.name, *argument) : spec.name;
    item.subtitle =
        needsArgument ? QStringLiteral("Tape « %1 … » · %2").arg(spec.keyword, spec.command) : command;
    item.icon = Icon::symbol(QStringLiteral("hello-terminal-symbolic"), QStringLiteral("#2190A4"));
    item.kind = ItemKind::Custom;
    if (const QString acc = modeAccessory(spec.mode); !acc.isEmpty()) item.accessory = acc;

    item.primary = Action{needsArgument ? QStringLiteral("Compléter") : QStringLiteral("Exécuter"),
                          [this, spec, command, needsArgument, usageId] {
                              if (needsArgument) {
                                  m_launcher.setQuery(spec.keyword + u' ');
                                  return;
                              }
                              m_usage.record(usageId, m_launcher.query());
                              if (spec.mode == QLatin1String("app")) {
                                  m_outputHost.startRun(command);
                              } else if (spec.mode == QLatin1String("terminal")) {
                                  emit m_launcher.requestHide(false);
                                  m_desktop.runInTerminal(command);
                              } else {
                                  m_outputHost.runSilently(command, spec.name);
                              }
                          }};

    if (!needsArgument) {
        item.secondary = Action{QStringLiteral("Dans le terminal"), [this, command] {
                                    emit m_launcher.requestHide(false);
                                    m_desktop.runInTerminal(command);
                                }};
    }

    if (needsArgument) item.completion = spec.keyword + u' ';
    item.copyText = command;
    return item;
}

} // namespace hello
