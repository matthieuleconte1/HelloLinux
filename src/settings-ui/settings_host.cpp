#include "settings-ui/settings_host.hpp"

#include <QCoreApplication>

#include <QJsonArray>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTimer>
#include <QUuid>
#include <QVariantMap>
#include <array>
#include <cmath>
#include <utility>

#include "agent/agent_mode.hpp"
#include "agent/agent_run.hpp"
#include "agent/chat_store.hpp"
#include "agent/engines.hpp"
#include "core/desktop_actions.hpp"
#include "core/settings.hpp"
#include "features/clipboard/clipboard_store.hpp"
#include "features/clipboard/data_control.hpp"
#include "features/shell/shell_history.hpp"
#include "search/usage.hpp"
#include "system/autostart.hpp"
#include "system/desktop.hpp"
#include "system/hotkey.hpp"
#include "system/updater.hpp"
#include "system/window_controller.hpp"

namespace hello {

namespace {

struct SectionSpec {
    const char* id;
    const char* title;
    const char* icon;
};

constexpr auto SECTIONS = std::to_array<SectionSpec>({
    {"general", "Général", "hello-general-symbolic"},
    {"appearance", "Apparence", "hello-appearance-symbolic"},
    {"search", "Recherche", "hello-search-symbolic"},
    {"clipboard", "Presse-papiers", "hello-clipboard-symbolic"},
    {"agent", "IA", "hello-sparkle-symbolic"},
});

struct ChoiceSpec {
    const char* value;
    const char* label;
};

constexpr auto PANEL_SIZE_CHOICES = std::to_array<ChoiceSpec>({
    {"compact", "Compact"},
    {"standard", "Standard"},
    {"large", "Grand"},
});

constexpr auto PANEL_POSITION_CHOICES = std::to_array<ChoiceSpec>({
    {"upper", "Tiers supérieur de l'écran"},
    {"center", "Centre de l'écran"},
});

constexpr auto ROW_DENSITY_CHOICES = std::to_array<ChoiceSpec>({
    {"compact", "Compacte"},
    {"standard", "Standard"},
    {"comfortable", "Aérée"},
});

constexpr auto MOTION_INTENSITY_CHOICES = std::to_array<ChoiceSpec>({
    {"subtle", "Subtile"},
    {"normal", "Normale"},
    {"expressive", "Expressive"},
});

constexpr auto CUSTOM_MODE_CHOICES = std::to_array<ChoiceSpec>({
    {"app", "Dans Hello"},
    {"terminal", "Dans le terminal"},
    {"silent", "En silence"},
});

constexpr auto AGENT_STRATEGY_CHOICES = std::to_array<ChoiceSpec>({
    {"auto", "Auto : selon la demande"},
    {"act", "Toujours Recherche & Action"},
    {"delegate", "Toujours Code"},
});

// Clés rétablies par « Rétablir l'apparence d'origine » (toutes les clés exposées dans Apparence).
constexpr auto APPEARANCE_RESET_KEYS = std::to_array<const char*>({
    "panelSize",
    "panelPosition",
    "rowDensity",
    "textScale",
    "cornerRadius",
    "animations",
    "motionIntensity",
    "animationSpeed",
    "launchEffects",
    "asciiDecode",
    "showSubtitles",
    "showAccessories",
    "showHints",
    "focusMode",
});

template <std::size_t N> QVariantList toChoiceList(const std::array<ChoiceSpec, N>& specs) {
    QVariantList out;
    out.reserve(static_cast<qsizetype>(N));
    for (const ChoiceSpec& spec : specs) {
        out.append(QVariantMap{
            {QStringLiteral("value"), QString::fromUtf8(spec.value)},
            {QStringLiteral("label"), QString::fromUtf8(spec.label)},
        });
    }
    return out;
}

QStringList reasoningLevels(const QString& engine) {
    if (engine == QLatin1String("hermes")) {
        return {QStringLiteral("none"),   QStringLiteral("minimal"), QStringLiteral("low"),
                QStringLiteral("medium"), QStringLiteral("high"),    QStringLiteral("xhigh")};
    }
    return {QStringLiteral("low"), QStringLiteral("medium"), QStringLiteral("high"), QStringLiteral("xhigh"),
            QStringLiteral("max")};
}

bool validSection(const QString& section) {
    for (const SectionSpec& spec : SECTIONS)
        if (section == QLatin1String(spec.id)) return true;
    return false;
}

bool isAgentLevelKey(const QString& key) {
    for (int level = 1; level <= 3; ++level) {
        const agent::LevelKeys keys = agent::levelKeys(level);
        if (key == keys.engine || key == keys.provider || key == keys.model || key == keys.reasoning)
            return true;
    }
    return false;
}

struct CustomCommandRow {
    QString id, name, keyword, command, mode;
};

std::vector<CustomCommandRow> readCustomCommandRows(const Settings& settings) {
    const QJsonArray arr = settings.value(QStringLiteral("customCommands")).toJsonArray();
    std::vector<CustomCommandRow> rows;
    rows.reserve(static_cast<std::size_t>(arr.size()));
    for (const QJsonValue& v : arr) {
        if (!v.isObject()) continue;
        const QJsonObject obj = v.toObject();
        rows.emplace_back(CustomCommandRow{
            .id = obj.value(QStringLiteral("id")).toString(),
            .name = obj.value(QStringLiteral("name")).toString(),
            .keyword = obj.value(QStringLiteral("keyword")).toString(),
            .command = obj.value(QStringLiteral("command")).toString(),
            .mode = obj.value(QStringLiteral("mode")).toString(QStringLiteral("app")),
        });
    }
    return rows;
}

} // namespace

// Modèle de liste pour les commandes personnalisées : met à jour les champs sur place (dataChanged) afin que
// le Repeater QML ne détruise jamais le délégué en cours d'édition.
class SettingsHost::CustomCommandsModel : public QAbstractListModel {
public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, KeywordRole, CommandRole, ModeRole };

    explicit CustomCommandsModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_rows.size())) return {};
        const CustomCommandRow& row = m_rows[static_cast<std::size_t>(index.row())];
        switch (role) {
        case IdRole:
            return row.id;
        case NameRole:
            return row.name;
        case KeywordRole:
            return row.keyword;
        case CommandRole:
            return row.command;
        case ModeRole:
            return row.mode;
        default:
            return {};
        }
    }

    QHash<int, QByteArray> roleNames() const override {
        return {
            {IdRole, "cmdId"},           {NameRole, "cmdName"}, {KeywordRole, "cmdKeyword"},
            {CommandRole, "cmdCommand"}, {ModeRole, "cmdMode"},
        };
    }

    void sync(std::vector<CustomCommandRow> next) {
        if (next.size() == m_rows.size()) {
            bool sameIds = true;
            for (std::size_t i = 0; i < next.size(); ++i) {
                if (next[i].id != m_rows[i].id) {
                    sameIds = false;
                    break;
                }
            }
            if (sameIds) {
                for (std::size_t i = 0; i < next.size(); ++i) {
                    const auto& a = m_rows[i];
                    const auto& b = next[i];
                    if (a.name != b.name || a.keyword != b.keyword || a.command != b.command ||
                        a.mode != b.mode) {
                        m_rows[i] = b;
                        const QModelIndex idx = index(static_cast<int>(i));
                        emit dataChanged(idx, idx);
                    }
                }
                return;
            }
        }
        beginResetModel();
        m_rows = std::move(next);
        endResetModel();
    }

private:
    std::vector<CustomCommandRow> m_rows;
};

SettingsHost::SettingsHost(SettingsDeps deps, QObject* parent)
    : QObject(parent), m_deps(std::move(deps)), m_customModel(new CustomCommandsModel(this)) {
    m_customModel->sync(readCustomCommandRows(m_deps.settings));
    // ~ApplicationContext détruit le moteur QML avant les services : la fenêtre doit partir avant.
    if (auto* app = QCoreApplication::instance())
        connect(app, &QCoreApplication::aboutToQuit, this, &SettingsHost::releaseWindow);
    connect(&m_deps.settings, &Settings::changed, this, &SettingsHost::onSettingChanged);
    if (m_deps.hotkey) {
        connect(m_deps.hotkey, &Hotkey::stateChanged, this, [this] {
            emit hotkeyChanged();
            emit diagnosticsChanged();
        });
    }
    if (m_deps.updater) {
        connect(m_deps.updater, &Updater::changed, this, &SettingsHost::updaterChanged);
    }
    if (m_deps.clipboard) {
        connect(m_deps.clipboard, &ClipboardStore::entriesChanged, this, &SettingsHost::clipboardChanged);
    }
    if (m_deps.dataControl) {
        connect(m_deps.dataControl, &DataControl::backendChanged, this, &SettingsHost::diagnosticsChanged);
    }
    if (m_deps.agent) {
        connect(&m_deps.agent->catalog(), &agent::EngineCatalog::changed, this, [this] {
            emit agentStateChanged();
            emit agentLevelsChanged();
            emit diagnosticsChanged();
        });
        connect(&m_deps.agent->chats(), &agent::ChatStore::changed, this, &SettingsHost::chatCountChanged);
    }
}

SettingsHost::~SettingsHost() {
    if (m_window) {
        m_window->disconnect(this);
        m_window->close();
        m_window->deleteLater();
    }
}

void SettingsHost::releaseWindow() {
    if (!m_window) return;
    QQuickWindow* win = m_window;
    m_window = nullptr;
    win->disconnect(this);
    win->close();
    win->deleteLater();
    QCoreApplication::sendPostedEvents(win, QEvent::DeferredDelete);
}

QQuickWindow* SettingsHost::ensureWindow() {
    if (m_window) return m_window;
    QQmlComponent component(&m_deps.engine);
    component.loadFromModule(QStringLiteral("Hello"), QStringLiteral("SettingsWindow"));
    if (component.isError()) {
        qWarning("SettingsWindow: %s", qPrintable(component.errorString()));
        return nullptr;
    }
    QObject* created = component.create();
    if (!created) {
        qWarning("SettingsWindow: %s", qPrintable(component.errorString()));
        return nullptr;
    }
    auto* win = qobject_cast<QQuickWindow*>(created);
    if (!win) {
        created->deleteLater();
        return nullptr;
    }
    m_window = win;
    connect(win, &QQuickWindow::visibleChanged, this, &SettingsHost::openChanged);
    return m_window;
}

void SettingsHost::open(const QString& section) {
    if (!section.isEmpty() && validSection(section)) setCurrentSection(section);
    emit diagnosticsChanged();
    emit autostartChanged();
    if (m_deps.window && m_deps.window->visible()) m_deps.window->hide(false);
    QQuickWindow* win = ensureWindow();
    if (!win) return;
    win->show();
    win->raise();
    win->requestActivate();
    emit openChanged();
}

void SettingsHost::close() {
    if (m_window) m_window->close();
}

bool SettingsHost::isOpen() const {
    return m_window && m_window->isVisible();
}

void SettingsHost::setCurrentSection(const QString& section) {
    if (!validSection(section) || m_currentSection == section) return;
    m_currentSection = section;
    emit currentSectionChanged();
}

QString SettingsHost::currentSectionTitle() const {
    for (const SectionSpec& spec : SECTIONS)
        if (m_currentSection == QLatin1String(spec.id)) return QString::fromUtf8(spec.title);
    return QStringLiteral("Général");
}

QVariantList SettingsHost::sections() const {
    QVariantList out;
    out.reserve(static_cast<qsizetype>(SECTIONS.size()));
    for (const SectionSpec& spec : SECTIONS) {
        out.append(QVariantMap{
            {QStringLiteral("id"), QString::fromUtf8(spec.id)},
            {QStringLiteral("title"), QString::fromUtf8(spec.title)},
            {QStringLiteral("icon"), QString::fromUtf8(spec.icon)},
        });
    }
    return out;
}

QString SettingsHost::successTint() const {
    return QStringLiteral("#26A269");
}

QString SettingsHost::warningTint() const {
    return QStringLiteral("#E5A50A");
}

QString SettingsHost::destructiveTint() const {
    return QStringLiteral("#E01B24");
}

QVariant SettingsHost::value(const QString& key) const {
    return m_deps.settings.value(key);
}

void SettingsHost::setValue(const QString& key, const QVariant& val) {
    m_deps.settings.setValue(key, val);
    if (key == QLatin1String("hotkey")) {
        const QString trigger = val.toString();
        if (m_deps.bindHotkey)
            m_deps.bindHotkey(trigger, true);
        else if (m_deps.hotkey)
            m_deps.hotkey->bind(trigger, true);
    }
}

void SettingsHost::onSettingChanged(const QString& key) {
    ++m_revision;
    emit revisionChanged();
    emit settingChanged(key);
    if (key == QLatin1String("hotkey")) {
        emit hotkeyChanged();
        emit diagnosticsChanged();
    } else if (key == QLatin1String("customCommands")) {
        m_customModel->sync(readCustomCommandRows(m_deps.settings));
        emit customCommandsChanged();
    } else if (isAgentLevelKey(key) || key == QLatin1String("terminal")) {
        emit agentLevelsChanged();
    }
}

// MARK: Général

QVariantList SettingsHost::hotkeyChoices() const {
    QVariantList out;
    out.reserve(static_cast<qsizetype>(Hotkey::CHOICES.size()));
    for (const Hotkey::Choice& choice : Hotkey::CHOICES) {
        out.append(QVariantMap{
            {QStringLiteral("value"), QString::fromUtf8(choice.trigger)},
            {QStringLiteral("label"), QString::fromUtf8(choice.title)},
            {QStringLiteral("detail"), QString::fromUtf8(choice.detail)},
        });
    }
    return out;
}

bool SettingsHost::hotkeyActive() const {
    return m_deps.hotkey ? m_deps.hotkey->active() : false;
}

QString SettingsHost::hotkeyStatusDetail() const {
    const QString desc = m_deps.hotkey
                             ? m_deps.hotkey->description()
                             : Hotkey::label(m_deps.settings.value(QStringLiteral("hotkey")).toString());
    return desc + QStringLiteral(" · ") +
           (hotkeyActive() ? QStringLiteral("actif") : QStringLiteral("inactif"));
}

void SettingsHost::configureHotkey() {
    if (m_deps.hotkey) m_deps.hotkey->configure();
}

bool SettingsHost::autostartEnabled() const {
    return m_deps.autostart ? m_deps.autostart->enabled() : false;
}

void SettingsHost::setAutostartEnabled(bool enabled) {
    if (!m_deps.autostart) return;
    if (m_deps.autostart->enabled() == enabled) return;
    m_deps.autostart->setEnabled(enabled);
    emit autostartChanged();
}

QString SettingsHost::version() const {
    return m_deps.updater ? m_deps.updater->currentVersion() : QStringLiteral(HELLO_VERSION);
}

QString SettingsHost::repo() const {
    return QString::fromLatin1(Updater::REPO);
}

QString SettingsHost::updateStatusText() const {
    if (!m_deps.updater) return QStringLiteral("Version installée");
    switch (m_deps.updater->state()) {
    case Updater::State::Checking:
        return QStringLiteral("Recherche…");
    case Updater::State::UpToDate:
        return QStringLiteral("À jour");
    case Updater::State::Available:
        return m_deps.updater->pending()
                   ? QStringLiteral("La version %1 est disponible").arg(m_deps.updater->pending()->version)
                   : QString();
    case Updater::State::Downloading:
        return QStringLiteral("Téléchargement… %1 %")
            .arg(static_cast<int>(std::lround(m_deps.updater->progress() * 100.0)));
    case Updater::State::Installing:
        return QStringLiteral("Installation… Hello va se relancer");
    case Updater::State::Failed:
        return QStringLiteral("Échec : %1").arg(m_deps.updater->error());
    case Updater::State::Idle:
        break;
    }
    return QStringLiteral("Version installée");
}

QString SettingsHost::updateButtonLabel() const {
    if (m_deps.updater && m_deps.updater->pending())
        return QStringLiteral("Installer %1").arg(m_deps.updater->pending()->version);
    return QStringLiteral("Rechercher");
}

bool SettingsHost::updateBusy() const {
    return m_deps.updater ? m_deps.updater->busy() : false;
}

bool SettingsHost::updateHasPending() const {
    return m_deps.updater && m_deps.updater->pending().has_value();
}

void SettingsHost::triggerUpdateAction() {
    if (!m_deps.updater) return;
    if (m_deps.updater->pending())
        m_deps.updater->install();
    else
        m_deps.updater->check();
}

void SettingsHost::openUpdateNotes() {
    if (!m_deps.updater || !m_deps.updater->pending() || !m_deps.desktop) return;
    m_deps.desktop->openUri(m_deps.updater->pending()->page);
}

QVariantList SettingsHost::diagnostics() const {
    QVariantList out;
    out.reserve(5);

    const bool layered = m_deps.window && m_deps.window->layerShell();
    out.append(QVariantMap{
        {QStringLiteral("title"), QStringLiteral("Panneau flottant (layer-shell)")},
        {QStringLiteral("ok"), layered},
        {QStringLiteral("detail"),
         layered ? QStringLiteral("Le panneau passe au-dessus de tout")
                 : QStringLiteral("Indisponible : fenêtre ordinaire (LayerShellQt ou compositeur)")},
    });

    out.append(QVariantMap{
        {QStringLiteral("title"), QStringLiteral("Raccourci global")},
        {QStringLiteral("ok"), hotkeyActive()},
        {QStringLiteral("detail"), hotkeyStatusDetail()},
    });

    const bool clipOk = m_deps.dataControl && m_deps.dataControl->backend() != DataControl::Backend::None;
    const QString clipDetail =
        clipOk ? QStringLiteral("Historique actif (%1)").arg(m_deps.dataControl->backendName())
               : QStringLiteral("Indisponible : aucun protocole Wayland data-control ni wl-clipboard");
    out.append(QVariantMap{
        {QStringLiteral("title"), QStringLiteral("Presse-papiers")},
        {QStringLiteral("ok"), clipOk},
        {QStringLiteral("detail"), clipDetail},
    });

    const bool pasteOk = m_deps.dataControl && m_deps.dataControl->canPaste();
    out.append(QVariantMap{
        {QStringLiteral("title"), QStringLiteral("Collage direct (ydotool)")},
        {QStringLiteral("ok"), pasteOk},
        {QStringLiteral("detail"),
         pasteOk
             ? QStringLiteral("↵ colle dans l'app active")
             : QStringLiteral("Sans lui, Hello copie seulement. « systemctl --user enable --now ydotool » "
                              "(et l'accès à /dev/uinput)")},
    });

    QStringList installedEngines;
    if (m_deps.agent) {
        for (const QString& engine : agent::ENGINES) {
            if (m_deps.agent->catalog().installed(engine))
                installedEngines.append(agent::engineTitle(engine));
        }
    }
    const bool aiOk = !installedEngines.isEmpty();
    out.append(QVariantMap{
        {QStringLiteral("title"), QStringLiteral("IA")},
        {QStringLiteral("ok"), aiOk},
        {QStringLiteral("detail"),
         aiOk ? installedEngines.join(QStringLiteral(", ")) : QStringLiteral("Aucun fournisseur installé")},
    });

    return out;
}

// MARK: Apparence

QVariantList SettingsHost::panelSizeChoices() const {
    return toChoiceList(PANEL_SIZE_CHOICES);
}

QVariantList SettingsHost::panelPositionChoices() const {
    return toChoiceList(PANEL_POSITION_CHOICES);
}

QVariantList SettingsHost::rowDensityChoices() const {
    return toChoiceList(ROW_DENSITY_CHOICES);
}

QVariantList SettingsHost::motionIntensityChoices() const {
    return toChoiceList(MOTION_INTENSITY_CHOICES);
}

void SettingsHost::resetAppearance() {
    const QJsonObject& defaults = Settings::defaults();
    for (const char* key : APPEARANCE_RESET_KEYS) {
        const QString k = QString::fromLatin1(key);
        if (defaults.contains(k)) m_deps.settings.setValue(k, defaults.value(k).toVariant());
    }
}

void SettingsHost::previewLauncher() {
    if (m_deps.window) m_deps.window->show();
}

// MARK: Recherche

QVariantList SettingsHost::terminalChoices() const {
    QVariantList out;
    out.append(QVariantMap{{QStringLiteral("value"), QString()},
                           {QStringLiteral("label"), QStringLiteral("Automatique")}});
    for (const TerminalInfo& term : Desktop::installedTerminals()) {
        out.append(QVariantMap{
            {QStringLiteral("value"), term.command},
            {QStringLiteral("label"), term.name},
        });
    }
    return out;
}

QVariantList SettingsHost::editorChoices() const {
    QVariantList out;
    out.append(QVariantMap{{QStringLiteral("value"), QString()},
                           {QStringLiteral("label"), QStringLiteral("Automatique")}});
    for (const EditorInfo& editor : Desktop::installedEditors()) {
        out.append(QVariantMap{
            {QStringLiteral("value"), editor.command},
            {QStringLiteral("label"), editor.name},
        });
    }
    out.append(QVariantMap{{QStringLiteral("value"), QStringLiteral("none")},
                           {QStringLiteral("label"), QStringLiteral("Aucun")}});
    return out;
}

QVariantList SettingsHost::customCommandModeChoices() const {
    return toChoiceList(CUSTOM_MODE_CHOICES);
}

QVariantList SettingsHost::customCommands() const {
    const QJsonArray arr = m_deps.settings.value(QStringLiteral("customCommands")).toJsonArray();
    QVariantList out;
    out.reserve(arr.size());
    for (const QJsonValue& v : arr) {
        if (!v.isObject()) continue;
        const QJsonObject obj = v.toObject();
        out.append(QVariantMap{
            {QStringLiteral("id"), obj.value(QStringLiteral("id")).toString()},
            {QStringLiteral("name"), obj.value(QStringLiteral("name")).toString()},
            {QStringLiteral("keyword"), obj.value(QStringLiteral("keyword")).toString()},
            {QStringLiteral("command"), obj.value(QStringLiteral("command")).toString()},
            {QStringLiteral("mode"), obj.value(QStringLiteral("mode")).toString(QStringLiteral("app"))},
        });
    }
    return out;
}

QAbstractListModel* SettingsHost::customCommandsModel() const {
    return m_customModel;
}

void SettingsHost::resetUsage() {
    if (m_deps.usage) m_deps.usage->reset();
}

void SettingsHost::clearShellHistory() {
    if (m_deps.shellHistory) m_deps.shellHistory->clear();
}

QString SettingsHost::addCustomCommand() {
    QJsonArray arr = m_deps.settings.value(QStringLiteral("customCommands")).toJsonArray();
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    arr.append(QJsonObject{
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), QStringLiteral("Nouvelle commande")},
        {QStringLiteral("keyword"), QString()},
        {QStringLiteral("command"), QStringLiteral("echo {}")},
        {QStringLiteral("mode"), QStringLiteral("app")},
    });
    m_deps.settings.setValue(QStringLiteral("customCommands"), arr.toVariantList());
    return id;
}

void SettingsHost::updateCustomCommand(const QString& id, const QString& field, const QString& val) {
    if (field != QLatin1String("name") && field != QLatin1String("keyword") &&
        field != QLatin1String("command") && field != QLatin1String("mode")) {
        return;
    }
    QJsonArray arr = m_deps.settings.value(QStringLiteral("customCommands")).toJsonArray();
    bool modified = false;
    for (qsizetype i = 0; i < arr.size(); ++i) {
        if (!arr[i].isObject()) continue;
        QJsonObject obj = arr[i].toObject();
        if (obj.value(QStringLiteral("id")).toString() != id) continue;
        if (obj.value(field).toString() == val) return;
        obj.insert(field, val);
        arr[i] = obj;
        modified = true;
        break;
    }
    if (modified) m_deps.settings.setValue(QStringLiteral("customCommands"), arr.toVariantList());
}

void SettingsHost::removeCustomCommand(const QString& id) {
    QJsonArray arr = m_deps.settings.value(QStringLiteral("customCommands")).toJsonArray();
    QJsonArray next;
    bool removed = false;
    for (const QJsonValue& v : arr) {
        if (v.isObject() && v.toObject().value(QStringLiteral("id")).toString() == id) {
            removed = true;
            continue;
        }
        next.append(v);
    }
    if (removed) m_deps.settings.setValue(QStringLiteral("customCommands"), next.toVariantList());
}

// MARK: Presse-papiers

int SettingsHost::clipboardCount() const {
    return m_deps.clipboard ? static_cast<int>(m_deps.clipboard->entries().size()) : 0;
}

void SettingsHost::clearClipboard() {
    if (m_deps.clipboard) m_deps.clipboard->clear();
}

// MARK: IA

QVariantList SettingsHost::agentStrategyChoices() const {
    return toChoiceList(AGENT_STRATEGY_CHOICES);
}

QVariantList SettingsHost::agentEngines() const {
    QVariantList out;
    out.reserve(agent::ENGINES.size());
    for (const QString& engine : agent::ENGINES) {
        const std::optional<QString> bin =
            m_deps.agent ? m_deps.agent->catalog().binary(engine) : std::nullopt;
        QString detail = bin.value_or(QStringLiteral("Non installé"));
        if (engine == QLatin1String("hermes") && bin && m_deps.agent &&
            !m_deps.agent->catalog().hermes().providers.isEmpty()) {
            QStringList names;
            for (const QString& p : m_deps.agent->catalog().hermes().providers)
                names.append(agent::EngineCatalog::hermesProviderName(p));
            detail += QStringLiteral(" · ") + names.join(QStringLiteral(", "));
        }
        out.append(QVariantMap{
            {QStringLiteral("id"), engine},
            {QStringLiteral("title"), agent::engineTitle(engine)},
            {QStringLiteral("installed"), bin.has_value()},
            {QStringLiteral("detail"), detail},
            {QStringLiteral("installCommand"), agent::installCommand(engine)},
        });
    }
    return out;
}

QVariantList SettingsHost::agentLevels() const {
    QVariantList out;
    out.reserve(3);
    const QString termName = m_deps.desktop ? m_deps.desktop->terminalName() : QStringLiteral("le terminal");
    for (int level = 1; level <= 3; ++level) {
        const agent::LevelConfig config = agent::LevelConfig::of(level, m_deps.settings);
        const agent::LevelKeys keys = agent::levelKeys(level);
        const agent::LevelInfo info = agent::levelInfo(level);
        const QString detail = agent::levelDetail(level, termName);
        const QString label = m_deps.agent ? config.label(m_deps.agent->catalog()) : config.title();

        QVariantList engineChoices;
        for (const QString& engine : agent::ENGINES) {
            const bool inst = m_deps.agent && m_deps.agent->catalog().installed(engine);
            engineChoices.append(QVariantMap{
                {QStringLiteral("value"), engine},
                {QStringLiteral("label"),
                 agent::engineTitle(engine) + (inst ? QString() : QStringLiteral(" (non installé)"))},
            });
        }

        QVariantList modelChoices;
        QString modelValue;
        bool foundModel = false;
        if (config.engine == QLatin1String("hermes")) {
            modelChoices.append(QVariantMap{{QStringLiteral("value"), QStringLiteral("|")},
                                            {QStringLiteral("label"), QStringLiteral("Défaut de Hermes")}});
            if (m_deps.agent) {
                for (const auto& [prov, mod] : m_deps.agent->catalog().hermes().models) {
                    const QString val = prov + u'|' + mod;
                    modelChoices.append(QVariantMap{
                        {QStringLiteral("value"), val},
                        {QStringLiteral("label"),
                         QStringLiteral("%1 (%2)").arg(mod, agent::EngineCatalog::hermesProviderName(prov))},
                    });
                }
            }
            modelValue =
                config.model.isEmpty() ? QStringLiteral("|") : (config.provider + u'|' + config.model);
        } else {
            modelChoices.append(QVariantMap{
                {QStringLiteral("value"), QString()},
                {QStringLiteral("label"), QStringLiteral("Défaut de %1").arg(config.title())},
            });
            if (m_deps.agent) {
                for (const agent::ModelChoice& choice : m_deps.agent->catalog().models(config.engine)) {
                    modelChoices.append(QVariantMap{
                        {QStringLiteral("value"), choice.id},
                        {QStringLiteral("label"), choice.name},
                    });
                }
            }
            modelValue = config.model;
        }
        for (const QVariant& item : modelChoices) {
            if (item.toMap().value(QStringLiteral("value")).toString() == modelValue) {
                foundModel = true;
                break;
            }
        }
        if (!foundModel) {
            const qsizetype pipe = modelValue.indexOf(u'|');
            const QString fallbackLabel = pipe >= 0 ? modelValue.mid(pipe + 1) : modelValue;
            modelChoices.append(QVariantMap{
                {QStringLiteral("value"), modelValue},
                {QStringLiteral("label"), fallbackLabel},
            });
        }

        QVariantList reasonChoices;
        reasonChoices.append(QVariantMap{{QStringLiteral("value"), QString()},
                                         {QStringLiteral("label"), QStringLiteral("Défaut")}});
        const QStringList rLevels = reasoningLevels(config.engine);
        bool foundReason = config.reasoning.isEmpty();
        for (const QString& r : rLevels) {
            reasonChoices.append(QVariantMap{{QStringLiteral("value"), r}, {QStringLiteral("label"), r}});
            if (r == config.reasoning) foundReason = true;
        }
        if (!foundReason) {
            reasonChoices.append(QVariantMap{{QStringLiteral("value"), config.reasoning},
                                             {QStringLiteral("label"), config.reasoning}});
        }

        out.append(QVariantMap{
            {QStringLiteral("level"), level},
            {QStringLiteral("title"), QStringLiteral("%1 · %2").arg(level).arg(info.title)},
            {QStringLiteral("subtitle"), QStringLiteral("%1 · %2").arg(detail, label)},
            {QStringLiteral("icon"), info.icon},
            {QStringLiteral("tint"), info.tint},
            {QStringLiteral("engineKey"), keys.engine},
            {QStringLiteral("providerKey"), keys.provider},
            {QStringLiteral("modelKey"), keys.model},
            {QStringLiteral("reasoningKey"), keys.reasoning},
            {QStringLiteral("engine"), config.engine},
            {QStringLiteral("engineChoices"), engineChoices},
            {QStringLiteral("modelValue"), modelValue},
            {QStringLiteral("modelChoices"), modelChoices},
            {QStringLiteral("reasoningValue"), config.reasoning},
            {QStringLiteral("reasoningChoices"), reasonChoices},
            {QStringLiteral("showWorkdir"), level == 3},
        });
    }
    return out;
}

int SettingsHost::chatCount() const {
    return m_deps.agent ? static_cast<int>(m_deps.agent->chats().conversations().size()) : 0;
}

void SettingsHost::setAgentLevelEngine(int level, const QString& engine) {
    if (level < 1 || level > 3) return;
    if (agent::LevelConfig::of(level, m_deps.settings).engine == engine) return;
    agent::setEngine(m_deps.settings, level, engine);
}

void SettingsHost::setAgentLevelModel(int level, const QString& encoded) {
    if (level < 1 || level > 3) return;
    const agent::LevelKeys keys = agent::levelKeys(level);
    const agent::LevelConfig config = agent::LevelConfig::of(level, m_deps.settings);
    if (config.engine == QLatin1String("hermes")) {
        const qsizetype pipe = encoded.indexOf(u'|');
        const QString provider = pipe >= 0 ? encoded.left(pipe) : QString();
        const QString model = pipe >= 0 ? encoded.mid(pipe + 1) : encoded;
        m_deps.settings.setValue(keys.provider, provider);
        m_deps.settings.setValue(keys.model, model);
    } else {
        m_deps.settings.setValue(keys.model, encoded);
    }
}

void SettingsHost::setAgentLevelReasoning(int level, const QString& reasoning) {
    if (level < 1 || level > 3) return;
    const agent::LevelKeys keys = agent::levelKeys(level);
    m_deps.settings.setValue(keys.reasoning, reasoning);
}

void SettingsHost::recheckEngines() {
    if (m_deps.agent) m_deps.agent->catalog().locate();
}

void SettingsHost::installEngine(const QString& engine) {
    if (!m_deps.desktop) return;
    m_deps.desktop->runInTerminal(agent::installCommand(engine));
}

void SettingsHost::clearChats() {
    if (m_deps.agent) m_deps.agent->chats().clear();
}

} // namespace hello
