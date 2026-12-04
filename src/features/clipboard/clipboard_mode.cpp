#include "features/clipboard/clipboard_mode.hpp"

#include <QDate>
#include <QDateTime>
#include <QLocale>
#include <QQmlEngine>
#include <QUrl>
#include <algorithm>
#include <array>
#include <memory>

#include "core/application_context.hpp"
#include "core/launcher_model.hpp"
#include "core/paths.hpp"
#include "features/clipboard/clipboard_store.hpp"
#include "features/clipboard/data_control.hpp"
#include "search/fuzzy.hpp"

namespace hello {

namespace {

constexpr qsizetype MAX_PREVIEW_TEXT = 6000;
constexpr std::size_t MAX_PREVIEW_FILES = 8;

struct FilterOption {
    const char* key;
    const char* label;
};

constexpr auto FILTER_OPTIONS = std::to_array<FilterOption>({
    {"all", "Tout"},
    {"text", "Texte"},
    {"link", "Liens"},
    {"image", "Images"},
    {"files", "Fichiers"},
    {"color", "Couleurs"},
});

QString formatDateTimeFr(double timestamp) {
    const QDateTime dt = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(timestamp));
    const QLocale fr(QLocale::French);
    return fr.toString(dt, QStringLiteral("d MMM yyyy, HH:mm"));
}

QString entryKindKey(const ClipEntry& e) {
    if (e.kind == ClipEntry::Kind::Image) return QStringLiteral("image");
    if (e.kind == ClipEntry::Kind::Files) return QStringLiteral("files");
    if (e.hexColor().has_value()) return QStringLiteral("color");
    if (e.isLink()) return QStringLiteral("link");
    return QStringLiteral("text");
}

Icon iconForEntry(const ClipEntry& entry) {
    if (entry.kind == ClipEntry::Kind::Image) return Icon::symbol(QStringLiteral("hello-image-symbolic"));
    if (entry.kind == ClipEntry::Kind::Files) return Icon::symbol(QStringLiteral("hello-file-symbolic"));
    if (entry.hexColor().has_value())
        return Icon::symbol(QStringLiteral("hello-palette-symbolic"), entry.hexColorString());
    if (entry.isLink()) return Icon::symbol(QStringLiteral("hello-link-symbolic"), QStringLiteral("#3584E4"));
    return Icon::symbol(QStringLiteral("hello-text-symbolic"));
}

} // namespace

ClipboardMode::ClipboardMode(ClipboardStore& store, DataControl& dataControl, LauncherModel& launcher,
                             QObject* parent)
    : Mode(parent), m_store(store), m_dataControl(dataControl), m_launcher(launcher) {
    connect(&m_store, &ClipboardStore::entriesChanged, this, [this] {
        emit itemsChanged();
        updateSelectionInfo();
    });
    connect(&m_launcher, &LauncherModel::selectedChanged, this, &ClipboardMode::updateSelectionInfo);
    connect(&m_launcher, &LauncherModel::modeChanged, this, &ClipboardMode::updateSelectionInfo);
}

QString ClipboardMode::daySectionLabel(double timestamp, bool pinned) {
    if (pinned) return QStringLiteral("Épinglés");
    const QDate today = QDate::currentDate();
    const QDate date = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(timestamp)).date();
    const qint64 delta = date.daysTo(today);
    if (delta == 0) return QStringLiteral("Aujourd'hui");
    if (delta == 1) return QStringLiteral("Hier");
    const QLocale fr(QLocale::French);
    if (date.year() == today.year()) return fr.toString(date, QStringLiteral("d MMMM"));
    return fr.toString(date, QStringLiteral("d MMMM yyyy"));
}

QString ClipboardMode::relativeTime(double timestamp) {
    const double now = static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
    const double seconds = std::max(0.0, now - timestamp);
    if (seconds < 60.0) return QStringLiteral("à l'instant");
    if (seconds < 3600.0) return QStringLiteral("il y a %1 min").arg(static_cast<int>(seconds / 60.0));
    if (seconds < 86400.0) return QStringLiteral("il y a %1 h").arg(static_cast<int>(seconds / 3600.0));
    const int days = static_cast<int>(seconds / 86400.0);
    if (days == 1) return QStringLiteral("hier");
    if (days < 7) return QStringLiteral("il y a %1 j").arg(days);
    if (days < 31) return QStringLiteral("il y a %1 sem.").arg(days / 7);
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(timestamp))
        .date()
        .toString(QStringLiteral("dd/MM/yyyy"));
}

QString ClipboardMode::typeFilterLabel() const {
    for (const FilterOption& opt : FILTER_OPTIONS) {
        if (m_typeFilter == QLatin1String(opt.key)) return QString::fromUtf8(opt.label);
    }
    return QStringLiteral("Tout");
}

void ClipboardMode::setTypeFilter(const QString& filter) {
    if (m_typeFilter == filter) return;
    m_typeFilter = filter;
    emit typeFilterChanged();
    emit itemsChanged();
    updateSelectionInfo();
}

void ClipboardMode::cycleTypeFilter() {
    for (std::size_t i = 0; i < FILTER_OPTIONS.size(); ++i) {
        if (m_typeFilter == QLatin1String(FILTER_OPTIONS[i].key)) {
            const std::size_t next = (i + 1) % FILTER_OPTIONS.size();
            setTypeFilter(QString::fromLatin1(FILTER_OPTIONS[next].key));
            return;
        }
    }
    setTypeFilter(QStringLiteral("all"));
}

bool ClipboardMode::matchesFilter(const ClipEntry& entry) const {
    if (m_typeFilter == QLatin1String("all")) return true;
    return entryKindKey(entry) == m_typeFilter;
}

std::vector<Item> ClipboardMode::items(const QString& query) {
    const QString q = fuzzy::fold(query.trimmed());
    const QString pasteTitle = m_dataControl.canPaste() ? QStringLiteral("Coller") : QStringLiteral("Copier");

    std::vector<const ClipEntry*> ordered;
    ordered.reserve(m_store.entries().size());
    for (const ClipEntry& e : m_store.entries())
        if (e.pinned) ordered.emplace_back(&e);
    for (const ClipEntry& e : m_store.entries())
        if (!e.pinned) ordered.emplace_back(&e);

    std::vector<Item> out;
    out.reserve(std::min(ordered.size(), MAX_DISPLAYED));

    for (const ClipEntry* entryPtr : ordered) {
        const ClipEntry& entry = *entryPtr;
        if (!matchesFilter(entry)) continue;
        if (!q.isEmpty() && !m_store.searchKey(entry).contains(q)) continue;

        const QString entryId = entry.id;
        const ClipEntry::Kind entryKind = entry.kind;
        const QString entryText = entry.text;
        const std::vector<QString> entryFiles = entry.files;
        const QString imgPath = entry.imagePath(m_store.clipDir());
        const bool isPinned = entry.pinned;

        auto restore = [this, entryId, entryKind, entryText, entryFiles, imgPath](bool paste) {
            emit m_launcher.requestHide(false);
            if (entryKind == ClipEntry::Kind::Text)
                m_dataControl.copyText(entryText);
            else if (entryKind == ClipEntry::Kind::Image && !imgPath.isEmpty())
                m_dataControl.copyImage(imgPath);
            else if (entryKind == ClipEntry::Kind::Files)
                m_dataControl.copyFiles(entryFiles);
            m_store.touch(entryId);
            if (paste) m_dataControl.pasteFrontmost();
        };

        QString subtitle;
        if (!entry.source.isEmpty())
            subtitle = entry.source + QStringLiteral(" · ") + relativeTime(entry.date);
        else
            subtitle = relativeTime(entry.date);

        Item item;
        item.id = entryId;
        item.title = entry.title();
        item.subtitle = subtitle;
        item.section = daySectionLabel(entry.date, entry.pinned);
        item.icon = iconForEntry(entry);
        item.kind = entry.itemKind();
        if (entry.pinned) item.accessory = QStringLiteral("Épinglé");
        if (entryKind == ClipEntry::Kind::Text) item.copyText = entryText;
        item.primary = Action{pasteTitle, [restore] { restore(true); }};
        item.secondary = Action{QStringLiteral("Copier"), [restore] { restore(false); }};
        if (entryKind == ClipEntry::Kind::Files) {
            item.tertiary = Action{QStringLiteral("Afficher dans le dossier"), [this, entryFiles] {
                                       emit m_launcher.requestHide(false);
                                       m_dataControl.revealFiles(entryFiles);
                                   }};
        } else {
            item.tertiary = Action{isPinned ? QStringLiteral("Désépingler") : QStringLiteral("Épingler"),
                                   [this, entryId] { m_store.togglePinned(entryId); }};
        }
        item.remove = Action{QStringLiteral("Supprimer"), [this, entryId] { m_store.remove(entryId); }};
        out.emplace_back(std::move(item));
        if (out.size() >= MAX_DISPLAYED) break;
    }
    return out;
}

void ClipboardMode::togglePinSelected() {
    if (!m_selectedId.isEmpty()) m_store.togglePinned(m_selectedId);
}

void ClipboardMode::removeSelected() {
    if (!m_selectedId.isEmpty()) m_store.remove(m_selectedId);
}

void ClipboardMode::updateSelectionInfo() {
    if (m_launcher.mode() != QLatin1String("clipboard")) {
        if (m_hasSelection) {
            m_hasSelection = false;
            m_selectedId.clear();
            emit selectionInfoChanged();
        }
        return;
    }

    const Item* item = m_launcher.selectedItem();
    const ClipEntry* entry = item ? m_store.findById(item->id) : nullptr;
    if (!entry) {
        if (m_hasSelection) {
            m_hasSelection = false;
            m_selectedId.clear();
            m_selectedKind.clear();
            m_selectedTitle.clear();
            m_selectedDetail.clear();
            m_selectedDateText.clear();
            m_selectedSource.clear();
            m_selectedText.clear();
            m_selectedLooksLikeCode = false;
            m_selectedImageUrl.clear();
            m_selectedHexColor.clear();
            m_selectedFiles.clear();
            m_selectedPinned = false;
            emit selectionInfoChanged();
        }
        return;
    }

    m_hasSelection = true;
    m_selectedId = entry->id;
    m_selectedKind = entryKindKey(*entry);
    m_selectedTitle = entry->title();
    m_selectedDetail = entry->detail();
    m_selectedDateText = formatDateTimeFr(entry->date);
    m_selectedSource = entry->source;
    m_selectedText = entry->kind == ClipEntry::Kind::Text ? entry->text.left(MAX_PREVIEW_TEXT) : QString();
    m_selectedLooksLikeCode = entry->looksLikeCode();
    m_selectedImageUrl = entry->kind == ClipEntry::Kind::Image
                             ? QUrl::fromLocalFile(entry->imagePath(m_store.clipDir())).toString()
                             : QString();
    m_selectedHexColor = entry->hexColorString();
    m_selectedFiles.clear();
    if (entry->kind == ClipEntry::Kind::Files) {
        const std::size_t count = std::min(entry->files.size(), MAX_PREVIEW_FILES);
        m_selectedFiles.reserve(static_cast<qsizetype>(count));
        for (std::size_t i = 0; i < count; ++i)
            m_selectedFiles.append(entry->files[i]);
    }
    m_selectedPinned = entry->pinned;
    emit selectionInfoChanged();
}

void registerClipboard(ApplicationContext& ctx) {
    auto& store = ctx.addService(std::make_unique<ClipboardStore>(
        Paths::dataDir() + QStringLiteral("/clipboard.json"), Paths::clipDir(), ctx.settings()));
    store.prune();

    auto& dataControl = ctx.addService(std::make_unique<DataControl>(store, ctx.settings()));
    QObject::connect(&ctx.launcher(), &LauncherModel::copyRequested, &dataControl,
                     [&dataControl](const QString&) { dataControl.skipCurrent(); });
    dataControl.start();

    auto* mode = new ClipboardMode(store, dataControl, ctx.launcher());
    ctx.registries().addMode(mode);
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "ClipboardHost", mode);

    ctx.registries().addCommand(Command{
        .id = QStringLiteral("cmd.clipboard"),
        .title = QStringLiteral("Historique du presse-papiers"),
        .subtitle = QStringLiteral("Consulter et coller les éléments copiés"),
        .keywords = QStringLiteral("clipboard presse papiers copier coller historique"),
        .icon = Icon::symbol(QStringLiteral("hello-clipboard-symbolic"), QStringLiteral("#3584E4")),
        .action = [&ctx] { ctx.launcher().enter(QStringLiteral("clipboard")); },
        .suggested = true,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });

    ctx.registries().addCommand(Command{
        .id = QStringLiteral("cmd.clearclip"),
        .title = QStringLiteral("Vider l'historique du presse-papiers"),
        .subtitle = QStringLiteral("Supprime tous les éléments"),
        .keywords = QStringLiteral("clear effacer vider clipboard presse papiers"),
        .icon = Icon::symbol(QStringLiteral("hello-trash-symbolic"), QStringLiteral("#E01B24")),
        .action =
            [&store, &ctx] {
                store.clear();
                ctx.launcher().showFlash(QStringLiteral("Historique vidé"));
                ctx.launcher().refresh();
            },
        .suggested = false,
        .actionTitle = QStringLiteral("Vider"),
        .secondary = std::nullopt,
    });
}

} // namespace hello
