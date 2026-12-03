#include "core/settings.hpp"

#include <QJsonArray>

#include "core/json_store.hpp"

namespace hello {

namespace {

constexpr int SAVE_DELAY_MS = 2000;

QJsonObject customCommand(const char* id, const char* name, const char* keyword, const char* command,
                          const char* mode) {
    return QJsonObject{
        {"id", QString::fromUtf8(id)},           {"name", QString::fromUtf8(name)},
        {"keyword", QString::fromUtf8(keyword)}, {"command", QString::fromUtf8(command)},
        {"mode", QString::fromUtf8(mode)},
    };
}

// Table DEFAULTS de hello/settings.py (2.1.4), à l'identique.
QJsonObject makeDefaults() {
    const QJsonArray exampleCommands{
        customCommand("ex-update", "Mettre à jour le système", "maj", "sudo pacman -Syu", "terminal"),
        customCommand("ex-gh", "Ouvrir un dépôt GitHub", "gh", "xdg-open https://github.com/{}", "silent"),
        customCommand("ex-du", "Taille des dossiers ici", "du", "du -sh ~/{}/* | sort -h", "app"),
    };
    return QJsonObject{
        // Général
        {"hotkey", "ALT+space"},
        {"onboarded", false},
        {"showTrayIcon", true},
        // Apparence
        {"panelSize", "standard"},
        {"panelPosition", "upper"},
        {"panelStyle", "kde"},
        {"motionIntensity", "normal"},
        {"animationSpeed", 1.0},
        {"launchEffects", true},
        {"asciiDecode", true},
        {"rowDensity", "standard"},
        {"textScale", 1.0},
        {"showAccessories", true},
        {"showHints", true},
        {"showSubtitles", true},
        {"focusMode", false},
        {"atelierPalette", "lime"},
        {"atelierSwap", false},
        {"atelierAppearance", "auto"},
        {"atelierColoredSelection", false},
        {"glyphAccent", "orange"},
        {"glyphAppearance", "auto"},
        {"glyphAutoNight", false},
        {"glyphNightStart", 22},
        {"glyphNightEnd", 7},
        {"glyphNightLevel", 0.85},
        {"glyphNightOutline", true},
        {"glyphNightEdges", true},
        {"glyphNightEdgeDetail", 0.6},
        {"glyphNightIconOpacity", 0.25},
        {"glyphNightIconColors", false},
        {"phosphorColor", "green"},
        {"paperTone", "cream"},
        {"brutalColor", "pink"},
        {"glassTintHex", "#000000"},
        {"glassTintAmount", 0.0},
        {"glassBorder", false},
        {"highlightHex", "#FFFFFF"},
        {"highlightAmount", 0.12},
        {"cornerRadius", 26.0},
        {"animations", true},
        {"haloSweep", true},
        // Recherche
        {"frecencyRanking", true},
        {"learnQueries", true},
        {"showRecents", true},
        {"shellCommands", true},
        {"terminal", ""},
        {"editor", ""},
        {"shellHistory", true},
        {"useZoxide", true},
        {"shellInteractive", false},
        {"customCommands", exampleCommands},
        // Agent
        {"agentEnabled", true},
        {"agentRouterEngine", "hermes"},
        {"agentResearchEngine", "hermes"},
        {"agentDefaultEngine", "hermes"},
        {"agentRouterModel", "gpt-6-luna"},
        {"agentRouterProvider", "openai-codex"},
        {"agentRouterReasoning", "low"},
        {"agentDefaultProvider", ""},
        {"agentDefaultModel", ""},
        {"agentDefaultReasoning", ""},
        {"agentStrategy", "auto"},
        {"agentWorkdir", "~"},
        {"agentResearchProvider", "anthropic"},
        {"agentResearchModel", "claude-sonnet-5-5"},
        {"agentResearchReasoning", "medium"},
        {"agentHistory", true},
        // Mises à jour
        {"autoUpdateCheck", true},
        {"autoUpdateInstall", true},
        {"updatePrereleases", true},
        // Presse-papiers
        {"clipboardEnabled", true},
        {"clipboardLimit", 300},
        {"clipboardRetentionDays", 0},
        {"clipboardImages", true},
        {"pasteOnEnter", true},
    };
}

} // namespace

const QJsonObject& Settings::defaults() {
    static const QJsonObject DEFAULTS = makeDefaults();
    return DEFAULTS;
}

Settings::Settings(QString path, QObject* parent) : QObject(parent), m_path(std::move(path)) {
    if (const auto loaded = JsonStore::load(m_path); loaded && loaded->isObject())
        m_file = loaded->toObject();
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(SAVE_DELAY_MS);
    connect(&m_saveTimer, &QTimer::timeout, this, &Settings::flush);
}

Settings::~Settings() {
    flush();
}

QJsonValue Settings::effective(const QString& key) const {
    const auto fallback = defaults().constFind(key);
    const auto stored = m_file.constFind(key);
    if (fallback == defaults().constEnd())
        return stored == m_file.constEnd() ? QJsonValue(QJsonValue::Undefined) : *stored;
    if (stored != m_file.constEnd() && stored->type() == fallback->type()) return *stored;
    return *fallback;
}

QVariant Settings::value(const QString& key) const {
    const QJsonValue v = effective(key);
    return v.isUndefined() ? QVariant() : v.toVariant();
}

void Settings::setValue(const QString& key, const QVariant& v) {
    const QJsonValue next = QJsonValue::fromVariant(v);
    if (next == effective(key)) return;
    m_file.insert(key, next);
    if (!m_saveTimer.isActive()) m_saveTimer.start();
    emit changed(key);
}

void Settings::flush() {
    if (!m_saveTimer.isActive()) return;
    m_saveTimer.stop();
    QJsonObject out;
    for (auto it = m_file.constBegin(); it != m_file.constEnd(); ++it) {
        const auto fallback = defaults().constFind(it.key());
        if (fallback == defaults().constEnd() || *fallback != it.value()) out.insert(it.key(), it.value());
    }
    JsonStore::save(m_path, out);
}

} // namespace hello
