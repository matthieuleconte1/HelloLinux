#include "features/emoji/emoji_mode.hpp"

#include <QQmlEngine>
#include <memory>

#include "core/application_context.hpp"
#include "core/launcher_model.hpp"
#include "core/paths.hpp"
#include "features/clipboard/data_control.hpp"

namespace hello {

EmojiMode::EmojiMode(EmojiIndex& index, DataControl& dataControl, LauncherModel& launcher, QObject* parent)
    : Mode(parent), m_index(index), m_dataControl(dataControl), m_launcher(launcher) {
    connect(&m_launcher, &LauncherModel::selectedChanged, this, &EmojiMode::updateSelectionInfo);
    connect(&m_launcher, &LauncherModel::modeChanged, this, &EmojiMode::updateSelectionInfo);
}

QString EmojiMode::filter() const {
    return EmojiIndex::filterKey(m_filter);
}

QString EmojiMode::filterTitle() const {
    return EmojiIndex::filterTitle(m_filter);
}

void EmojiMode::setFilter(const QString& key) {
    const GlyphFilter next = EmojiIndex::filterFromKey(key);
    if (next == m_filter) return;
    m_filter = next;
    emit filterChanged();
    emit itemsChanged();
    updateSelectionInfo();
}

void EmojiMode::cycleFilter() {
    m_filter = EmojiIndex::nextFilter(m_filter);
    emit filterChanged();
    emit itemsChanged();
    updateSelectionInfo();
}

std::vector<Item> EmojiMode::items(const QString& query) {
    const std::vector<Glyph> found = m_index.search(query, m_filter);
    const QString primaryTitle =
        m_dataControl.canPaste() ? QStringLiteral("Coller") : QStringLiteral("Copier");

    std::vector<Item> out;
    out.reserve(found.size());
    for (const Glyph& g : found) {
        const QString ch = g.ch;
        Item item;
        item.id = g.id;
        item.title = g.name;
        item.subtitle = g.code();
        item.icon = Icon{Icon::Text, ch, {}};
        item.kind = ItemKind::Emoji;
        item.copyText = ch;
        item.primary = Action{primaryTitle, [this, ch] {
                                  m_index.recordRecent(ch);
                                  emit m_launcher.requestHide(false);
                                  m_dataControl.insertText(ch);
                              }};
        item.secondary = Action{QStringLiteral("Copier"), [this, ch] {
                                    m_index.recordRecent(ch);
                                    emit m_launcher.requestHide(false);
                                    m_dataControl.copyText(ch);
                                }};
        out.emplace_back(std::move(item));
    }
    return out;
}

void EmojiMode::updateSelectionInfo() {
    if (m_launcher.mode() != QLatin1String("emoji")) {
        if (!m_selectedChar.isEmpty() || !m_selectedName.isEmpty()) {
            m_selectedChar.clear();
            m_selectedName.clear();
            m_selectedCode.clear();
            emit selectionInfoChanged();
        }
        return;
    }

    const Item* item = m_launcher.selectedItem();
    if (!item) {
        if (!m_selectedChar.isEmpty() || !m_selectedName.isEmpty()) {
            m_selectedChar.clear();
            m_selectedName.clear();
            m_selectedCode.clear();
            emit selectionInfoChanged();
        }
        return;
    }

    m_selectedChar = item->icon.name;
    m_selectedName = item->title;
    m_selectedCode = item->subtitle.value_or(QString());
    emit selectionInfoChanged();
}

void registerEmoji(ApplicationContext& ctx) {
    auto& index = ctx.addService(
        std::make_unique<EmojiIndex>(Paths::dataDir() + QStringLiteral("/recent_glyphs.json")));
    auto& dataControl = ctx.service<DataControl>();

    auto* mode = new EmojiMode(index, dataControl, ctx.launcher());
    ctx.registries().addMode(mode);
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "EmojiHost", mode);

    ctx.registries().addCommand(Command{
        .id = QStringLiteral("cmd.emoji"),
        .title = QStringLiteral("Emoji & Symboles"),
        .subtitle = QStringLiteral("Chercher et insérer emoji et caractères Unicode"),
        .keywords = QStringLiteral("emoji smiley unicode caractere symbole glyphe"),
        .icon = Icon::symbol(QStringLiteral("hello-emoji-symbolic"), QStringLiteral("#FF7800")),
        .action = [&ctx] { ctx.launcher().enter(QStringLiteral("emoji")); },
        .suggested = true,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });
}

} // namespace hello
