#include "core/launcher_model.hpp"

#include <algorithm>
#include <iterator>
#include <ranges>

#include "core/kind_icons.hpp"
#include "core/registries.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace {

const QString ROOT = QStringLiteral("root");
const QString ROOT_PLACEHOLDER = QStringLiteral("Tape pour chercher…");
const QString ROOT_TITLE = QStringLiteral("Hello");
const QString RECENTS = QStringLiteral("Récents");

QVariantMap describe(const QString& kind, const QString& title, const QString& shortcut) {
    return {{QStringLiteral("kind"), kind},
            {QStringLiteral("title"), title},
            {QStringLiteral("shortcut"), shortcut}};
}

void append(std::vector<Item>& out, std::vector<Item> more) {
    out.reserve(out.size() + more.size());
    std::ranges::move(more, std::back_inserter(out));
}

} // namespace

LauncherModel::LauncherModel(Registries& registries, QObject* parent)
    : QObject(parent), m_registries(registries), m_items(this) {
    m_flashTimer.setSingleShot(true);
    m_flashTimer.setInterval(FLASH_MS);
    connect(&m_flashTimer, &QTimer::timeout, this, [this] {
        m_flash.clear();
        emit flashChanged();
    });
}

QString LauncherModel::mode() const {
    return m_mode ? m_mode->id() : ROOT;
}

QString LauncherModel::placeholder() const {
    return m_mode ? m_mode->placeholder() : ROOT_PLACEHOLDER;
}

QString LauncherModel::emptyText() const {
    return m_mode ? m_mode->emptyText() : QString();
}

QUrl LauncherModel::view() const {
    return m_mode ? m_mode->view() : QUrl();
}

QString LauncherModel::title() const {
    return m_mode ? m_mode->title() : ROOT_TITLE;
}

QVariantList LauncherModel::actions() const {
    if (m_mode)
        if (auto own = m_mode->actions()) return std::move(*own);
    const Item* item = selectedItem();
    if (!item) return {};
    QVariantList out;
    out.append(describe(QStringLiteral("primary"), item->primary.title, QStringLiteral("↵")));
    if (item->secondary)
        out.append(describe(QStringLiteral("secondary"), item->secondary->title, QStringLiteral("Ctrl ↵")));
    if (item->tertiary)
        out.append(describe(QStringLiteral("tertiary"), item->tertiary->title, QStringLiteral("Alt ↵")));
    if (item->copyText)
        out.append(describe(QStringLiteral("copy"), QStringLiteral("Copier"), QStringLiteral("⇧ ↵")));
    if (item->remove)
        out.append(describe(QStringLiteral("remove"), item->remove->title, QStringLiteral("⇧ Suppr")));
    return out;
}

QVariantMap LauncherModel::current() const {
    const Item* item = selectedItem();
    if (!item) return {};
    return {{QStringLiteral("kindIcon"), kindIcon(item->kind)},
            {QStringLiteral("kindLabel"), kindLabel(item->kind)},
            {QStringLiteral("glyph"), rowGlyph(*item)}};
}

int LauncherModel::tileCount() const {
    if (m_mode || !m_query.trimmed().isEmpty()) return 0;
    const auto& items = m_items.items();
    const auto end = std::ranges::find_if(items, [](const Item& item) { return item.section != RECENTS; });
    return static_cast<int>(std::distance(items.begin(), end));
}

void LauncherModel::setQuery(const QString& query) {
    const bool changed = query != m_query;
    m_query = query;
    m_selected = 0;
    if (changed) emit queryChanged();
    refresh();
}

void LauncherModel::switchTo(Mode* mode, const QString& query) {
    if (m_mode && m_mode != mode) m_mode->onLeave();
    disconnect(m_modeConnection);
    m_mode = mode;
    if (m_mode) m_modeConnection = connect(m_mode, &Mode::itemsChanged, this, &LauncherModel::refresh);
    emit modeChanged();
    setQuery(query);
}

void LauncherModel::enter(const QString& id) {
    Mode* next = m_registries.mode(id);
    if (!next || next == m_mode) return;
    m_stack.push_back({m_mode, m_query});
    switchTo(next, QString());
}

bool LauncherModel::handleKey(int key, int modifiers, bool repeat) {
    if (m_mode && m_mode->handleKey(key, modifiers)) return true;
    const auto mods = Qt::KeyboardModifiers::fromInt(modifiers);
    return std::ranges::any_of(m_keyFilters,
                               [&](const KeyFilter& filter) { return filter(key, mods, repeat); });
}

bool LauncherModel::back() {
    if (!m_query.isEmpty()) {
        setQuery(QString());
        return true;
    }
    if (m_mode && m_mode->handleBack()) return true;
    if (m_stack.empty()) return false;
    Frame previous = m_stack.back();
    m_stack.pop_back();
    switchTo(previous.mode, previous.query);
    return true;
}

void LauncherModel::move(int delta) {
    const int count = m_items.rowCount();
    if (count == 0) return;
    select(std::clamp(m_selected + delta, 0, count - 1));
}

void LauncherModel::select(int index) {
    const int count = m_items.rowCount();
    const int next = count == 0 ? 0 : std::clamp(index, 0, count - 1);
    if (next == m_selected) return;
    m_selected = next;
    emit selectedChanged();
}

void LauncherModel::activate(const QString& kind) {
    if (m_mode && m_mode->handleActivate(kind)) return;
    const Item* item = selectedItem();
    if (!item) return;
    if (kind == QLatin1String("copy") && item->copyText) {
        emit copyRequested(*item->copyText);
        emit requestHide(false);
        return;
    }
    const auto pick = [](const std::optional<Action>& action) { return action ? &*action : nullptr; };
    const Action* action = &item->primary;
    if (kind == QLatin1String("secondary"))
        action = pick(item->secondary);
    else if (kind == QLatin1String("tertiary"))
        action = pick(item->tertiary);
    else if (kind == QLatin1String("remove"))
        action = pick(item->remove);
    if (!action || !action->run) return;
    // L'action peut reconstruire la liste (et invalider `item`) : on la copie avant de l'appeler.
    const std::function<void()> run = action->run;
    run();
}

void LauncherModel::complete() {
    if (m_mode && m_mode->onComplete()) return;
    const Item* item = selectedItem();
    if (item && item->completion) setQuery(*item->completion);
}

void LauncherModel::addKeyFilter(KeyFilter filter) {
    m_keyFilters.emplace_back(std::move(filter));
}

void LauncherModel::showFlash(const QString& text) {
    m_flash = text;
    if (text.isEmpty())
        m_flashTimer.stop();
    else
        m_flashTimer.start();
    emit flashChanged();
}

void LauncherModel::resetToRoot() {
    m_stack.clear();
    switchTo(nullptr, QString());
}

void LauncherModel::refresh() {
    m_items.setItems(m_mode ? m_mode->items(m_query) : rootItems());
    const int count = m_items.rowCount();
    m_selected = count == 0 ? 0 : std::clamp(m_selected, 0, count - 1);
    emit selectedChanged();
}

std::vector<Item> LauncherModel::rootItems() const {
    const QString trimmed = m_query.trimmed();
    const RootQuery query{m_query, trimmed, fuzzy::fold(trimmed)};
    using Placement = RootSource::Placement;
    const auto& sources = m_registries.rootSources();
    const auto placed = [&sources](Placement placement) {
        return sources | std::views::filter([placement](const std::unique_ptr<RootSource>& s) {
                   return s->placement() == placement;
               });
    };

    for (const auto& source : placed(Placement::Intercept))
        if (auto items = source->intercept(query)) return std::move(*items);
    if (trimmed.isEmpty()) return {};

    std::vector<Item> out;
    for (const auto& source : placed(Placement::Leading))
        append(out, source->items(query, out));

    std::vector<Scored> scored;
    for (const auto& source : placed(Placement::Scored))
        source->collect(query, scored);
    std::ranges::stable_sort(scored, std::greater{}, &Scored::score);
    const std::size_t kept = std::min(scored.size(), static_cast<std::size_t>(SCORED_LIMIT));
    out.reserve(out.size() + kept);
    for (std::size_t i = 0; i < kept; ++i)
        out.emplace_back(scored[i].build());

    for (const auto& source : placed(Placement::Fallback))
        append(out, source->items(query, out));
    for (const auto& source : placed(Placement::Trailing)) {
        std::vector<Item> more = source->items(query, out);
        if (source->leads(query, out))
            out.insert(out.begin(), std::make_move_iterator(more.begin()),
                       std::make_move_iterator(more.end()));
        else
            append(out, std::move(more));
    }
    return out;
}

} // namespace hello
