#include "features/focus/focus_command.hpp"

#include "core/launcher_model.hpp"
#include "core/settings.hpp"
#include "search/fuzzy.hpp"
#include "search/usage.hpp"

namespace hello {

namespace {

constexpr int KEYWORD_MATCH_SCORE = 520;

} // namespace

FocusCommandSource::FocusCommandSource(Settings& settings, Usage& usage, LauncherModel& launcher)
    : m_settings(settings), m_usage(usage), m_launcher(launcher) {}

void FocusCommandSource::collect(const RootQuery& query, std::vector<Scored>& out) {
    const bool focus = m_settings.value(QStringLiteral("focusMode")).toBool();
    const QString title =
        focus ? QStringLiteral("Désactiver le mode focus") : QStringLiteral("Activer le mode focus");
    const QString keywords = QStringLiteral("focus minimal epure barre recherche seule spotlight");

    const QString foldedTitle = fuzzy::fold(title);
    std::optional<int> s = fuzzy::score(query.folded, foldedTitle);
    if (!s && fuzzy::wordsMatch(query.folded, foldedTitle + u' ' + keywords)) s = KEYWORD_MATCH_SCORE;
    if (!s) return;

    const int total = *s + m_usage.boost(QStringLiteral("cmd.focus"), query.folded);
    out.push_back({total, [this, focus, title, q = query.trimmed] {
                       Item item;
                       item.id = QStringLiteral("cmd.focus");
                       item.title = title;
                       item.subtitle = QStringLiteral("À l'ouverture, seulement la barre de recherche");
                       item.icon =
                           Icon::symbol(QStringLiteral("hello-focus-symbolic"), QStringLiteral("#2190A4"));
                       item.kind = ItemKind::Setting;
                       item.accessory = QStringLiteral("Commande");
                       item.primary = Action{
                           focus ? QStringLiteral("Désactiver") : QStringLiteral("Activer"), [this, q] {
                               const bool next = !m_settings.value(QStringLiteral("focusMode")).toBool();
                               m_settings.setValue(QStringLiteral("focusMode"), next);
                               m_usage.record(QStringLiteral("cmd.focus"), q);
                               m_launcher.setQuery(QString());
                               m_launcher.showFlash(next ? QStringLiteral("Mode focus activé")
                                                         : QStringLiteral("Mode focus désactivé"));
                           }};
                       return item;
                   }});
}

} // namespace hello
