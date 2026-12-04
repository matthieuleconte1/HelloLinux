#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QPointer>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

#include "agent/agent_mode.hpp"
#include "agent/chat_store.hpp"
#include "agent/engines.hpp"
#include "core/application_context.hpp"
#include "core/desktop_actions.hpp"
#include "core/settings.hpp"
#include "features/clipboard/clipboard_store.hpp"
#include "features/grid/apps_mode.hpp"
#include "features/shell/shell_history.hpp"
#include "register.hpp"
#include "search/register_search.hpp"
#include "search/usage.hpp"
#include "settings-ui/register_settings.hpp"
#include "settings-ui/settings_host.hpp"
#include "style/style_service.hpp"
#include "system/autostart.hpp"
#include "system/window_controller.hpp"
#include "text/markdown_view.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

using namespace hello;

namespace {

class FakeDesktopActions : public DesktopActions {
public:
    QString userShell() const override { return QStringLiteral("/bin/sh"); }
    QString terminalName() const override { return QStringLiteral("Konsole"); }
    std::optional<EditorInfo> editor() const override { return std::nullopt; }
    QString fileManagerName() const override { return QStringLiteral("Dolphin"); }
    void openPath(const QString& path) override { openedPaths.append(path); }
    void openUri(const QString& uri) override { openedUris.append(uri); }
    void reveal(const QStringList&) override {}
    void runInTerminal(const std::optional<QString>& command, const QString& directory) override {
        terminalCommands.append(command.value_or(QString()));
        terminalDirs.append(directory);
    }
    void openWithEditor(const QString&) override {}

    QStringList openedPaths;
    QStringList openedUris;
    QStringList terminalCommands;
    QStringList terminalDirs;
};

class FakeAgentDesktop : public agent::AgentDesktop {
public:
    void runInTerminal(const QString& command, const QString&) override { commands.append(command); }
    QString terminalName() const override { return QStringLiteral("Konsole"); }
    void openPath(const QString&) override {}
    void copy(const QString&) override {}
    QStringList commands;
};

class FakeNotifier : public agent::Notifier {
public:
    void notify(const QString&, const QString&, std::function<void()>) override {}
};

bool isDeferredOrExcludedKey(const QString& key) {
    if (key == QLatin1String("onboarded")) return true;
    if (key == QLatin1String("panelStyle")) return true;
    if (key == QLatin1String("haloSweep")) return true;
    static const QStringList PREFIXES{
        QStringLiteral("atelier"),   QStringLiteral("glyph"),  QStringLiteral("phosphor"),
        QStringLiteral("paper"),     QStringLiteral("brutal"), QStringLiteral("glass"),
        QStringLiteral("highlight"),
    };
    for (const QString& prefix : PREFIXES)
        if (key.startsWith(prefix)) return true;
    return false;
}

void collectBoundControls(QObject* root, QMap<QString, QObject*>& controls, QSet<QObject*>& visited) {
    if (!root || visited.contains(root)) return;
    visited.insert(root);
    const QVariant single = root->property("settingKey");
    if (single.isValid()) {
        const QString key = single.toString();
        if (!key.isEmpty()) controls.insert(key, root);
    }
    const QVariant multi = root->property("boundKeys");
    if (multi.isValid()) {
        const QVariantList list = multi.toList();
        for (const QVariant& entry : list) {
            const QString key = entry.toString();
            if (!key.isEmpty()) controls.insert(key, root);
        }
    }
    if (auto* item = qobject_cast<QQuickItem*>(root)) {
        for (QQuickItem* child : item->childItems())
            collectBoundControls(child, controls, visited);
    }
    for (QObject* child : root->children())
        collectBoundControls(child, controls, visited);
}

QObject* findControlForKey(QObject* root, const QString& targetKey) {
    QMap<QString, QObject*> controls;
    QSet<QObject*> visited;
    collectBoundControls(root, controls, visited);
    return controls.value(targetKey, nullptr);
}

} // namespace

class PrefsBindingTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<ApplicationContext> m_ctx;
    FakeDesktopActions* m_desktop = nullptr;
    Autostart* m_autostart = nullptr;
    WindowController* m_windowCtrl = nullptr;
    ClipboardStore* m_clipboard = nullptr;
    ShellHistory* m_shellHistory = nullptr;
    agent::AgentService* m_agent = nullptr;
    SettingsHost* m_host = nullptr;
    QStringList m_boundHotkeys;
    QList<QQmlError> m_warnings;
    int m_case = 0;

private slots:
    void initTestCase() {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        QVERIFY(m_dir.isValid());
        qputenv("XDG_CONFIG_HOME", m_dir.filePath(QStringLiteral("config")).toUtf8());
        qputenv("XDG_DATA_HOME", m_dir.filePath(QStringLiteral("data")).toUtf8());
        qputenv("XDG_DATA_DIRS", m_dir.filePath(QStringLiteral("xdg")).toUtf8());
        qputenv("XDG_CURRENT_DESKTOP", "");
        qunsetenv("DBUS_SESSION_BUS_ADDRESS");
    }

    void init() {
        m_warnings.clear();
        m_boundHotkeys.clear();

        const int id = ++m_case;
        m_ctx = std::make_unique<ApplicationContext>(
            m_dir.filePath(QStringLiteral("config/hello/settings-%1.json").arg(id)));
        registerCore(*m_ctx);

        auto desktop = std::make_unique<FakeDesktopActions>();
        m_desktop = desktop.get();
        m_ctx->addService<DesktopActions>(std::move(desktop));

        registerSearch(*m_ctx);
        registerAppsGrid(*m_ctx);
        registerStyle(*m_ctx);
        registerText(*m_ctx);

        m_windowCtrl = &m_ctx->addService(
            std::make_unique<WindowController>(m_ctx->launcher(), m_ctx->registries(), m_ctx->settings()));
        qmlRegisterSingletonInstance("Hello.Core", 1, 0, "WindowController", m_windowCtrl);
        QObject::connect(&m_ctx->engine(), &QQmlApplicationEngine::objectCreated, m_windowCtrl,
                         [this](QObject* object, const QUrl&) {
                             if (auto* w = qobject_cast<QQuickWindow*>(object)) m_windowCtrl->attach(w);
                         });

        m_autostart = &m_ctx->addService(std::make_unique<Autostart>(
            m_dir.filePath(QStringLiteral("config/autostart/hello-%1.desktop").arg(id)),
            QStringLiteral("/usr/bin/hello")));

        m_clipboard = &m_ctx->addService(std::make_unique<ClipboardStore>(
            m_dir.filePath(QStringLiteral("data/hello/clipboard-%1.json").arg(id)),
            m_dir.filePath(QStringLiteral("data/hello/clipboard-%1").arg(id)), m_ctx->settings()));

        m_shellHistory = &m_ctx->addService(std::make_unique<ShellHistory>(
            m_dir.filePath(QStringLiteral("data/hello/shell_history-%1.json").arg(id)), m_ctx->settings(),
            m_dir.path()));

        m_agent =
            &agent::registerAgentWith(*m_ctx, agent::AgentSetup{std::make_unique<FakeAgentDesktop>(),
                                                                std::make_unique<FakeNotifier>(), false});
        m_agent->catalog().setBinary(QStringLiteral("hermes"), QStringLiteral("/bin/true"));
        m_agent->catalog().setBinary(QStringLiteral("claude"), QStringLiteral("/bin/true"));

        SettingsDeps deps{
            .settings = m_ctx->settings(),
            .engine = m_ctx->engine(),
            .desktop = m_desktop,
            .hotkey = nullptr,
            .autostart = m_autostart,
            .updater = nullptr,
            .window = m_windowCtrl,
            .usage = &m_ctx->service<Usage>(),
            .clipboard = m_clipboard,
            .dataControl = nullptr,
            .shellHistory = m_shellHistory,
            .agent = m_agent,
            .bindHotkey =
                [this](const QString& trigger, bool force) {
                    m_boundHotkeys.append(QStringLiteral("%1:%2").arg(trigger, force ? QStringLiteral("1")
                                                                                     : QStringLiteral("0")));
                },
        };
        m_host = &registerSettingsUiWith(*m_ctx, std::move(deps));

        QObject::connect(&m_ctx->engine(), &QQmlEngine::warnings, this,
                         [this](const QList<QQmlError>& errs) { m_warnings.append(errs); });
    }

    void cleanup() {
        if (m_host) m_host->close();
        QCoreApplication::processEvents();
        m_host = nullptr;
        m_agent = nullptr;
        m_shellHistory = nullptr;
        m_clipboard = nullptr;
        m_autostart = nullptr;
        m_windowCtrl = nullptr;
        m_desktop = nullptr;
        m_ctx.reset();
    }

    // Ruling R3 : chaque clé de Settings::defaults() est liée par au moins un contrôle QML réel, sauf
    // onboarded et les clés des peaux reportées.
    void everyDefaultKeyIsBoundInQmlExceptDeferred() {
        m_host->open();
        QCoreApplication::processEvents();
        QQuickWindow* win = m_host->window();
        QVERIFY(win != nullptr);
        QVERIFY2(m_warnings.isEmpty(),
                 qPrintable(m_warnings.isEmpty() ? QString() : m_warnings.first().toString()));

        // Vérifie l'isolation de WindowController (SettingsWindow est créée par QQmlComponent).
        QVERIFY(m_windowCtrl->window() == nullptr);

        QMap<QString, QObject*> allBound;
        const QStringList sectionIds{QStringLiteral("general"), QStringLiteral("appearance"),
                                     QStringLiteral("search"), QStringLiteral("clipboard"),
                                     QStringLiteral("agent")};
        for (const QString& sec : sectionIds) {
            m_host->setCurrentSection(sec);
            QCoreApplication::processEvents();
            QCOMPARE(m_host->currentSection(), sec);
            QSet<QObject*> visited;
            collectBoundControls(win->contentItem(), allBound, visited);
            QVERIFY2(m_warnings.isEmpty(),
                     qPrintable(m_warnings.isEmpty() ? QString() : m_warnings.first().toString()));
        }

        const QJsonObject& defaults = Settings::defaults();
        QStringList missing;
        QStringList unexpectedExcluded;
        for (auto it = defaults.constBegin(); it != defaults.constEnd(); ++it) {
            const QString key = it.key();
            if (isDeferredOrExcludedKey(key)) {
                if (allBound.contains(key)) unexpectedExcluded.append(key);
            } else {
                if (!allBound.contains(key)) missing.append(key);
            }
        }
        QVERIFY2(missing.isEmpty(),
                 qPrintable(QStringLiteral("Clés non liées : ") + missing.join(QStringLiteral(", "))));
        QVERIFY2(unexpectedExcluded.isEmpty(), qPrintable(QStringLiteral("Clés exclues liées par erreur : ") +
                                                          unexpectedExcluded.join(QStringLiteral(", "))));
    }

    // Liaison bidirectionnelle sur chaque type de contrôle (switch, combo, slider, spin, entry).
    void controlsUpdateSettingsAndReactToExternalChanges() {
        m_host->open(QStringLiteral("general"));
        QCoreApplication::processEvents();
        QQuickWindow* win = m_host->window();
        QVERIFY(win != nullptr);

        // Switch : showTrayIcon
        QObject* traySwitch = findControlForKey(win->contentItem(), QStringLiteral("showTrayIcon"));
        QVERIFY(traySwitch != nullptr);
        QCOMPARE(traySwitch->property("checked").toBool(), true);
        QVERIFY(QMetaObject::invokeMethod(traySwitch, "toggle"));
        QCOMPARE(m_ctx->settings().value(QStringLiteral("showTrayIcon")).toBool(), false);
        QCOMPARE(traySwitch->property("checked").toBool(), false);
        m_ctx->settings().setValue(QStringLiteral("showTrayIcon"), true);
        QCoreApplication::processEvents();
        QCOMPARE(traySwitch->property("checked").toBool(), true);

        // Combo + rappel bindHotkey : hotkey
        QObject* hotkeyCombo = findControlForKey(win->contentItem(), QStringLiteral("hotkey"));
        QVERIFY(hotkeyCombo != nullptr);
        QCOMPARE(hotkeyCombo->property("currentValue").toString(), QStringLiteral("ALT+space"));
        QVERIFY(QMetaObject::invokeMethod(hotkeyCombo, "selectValue",
                                          Q_ARG(QVariant, QStringLiteral("LOGO+space"))));
        QCOMPARE(m_ctx->settings().value(QStringLiteral("hotkey")).toString(), QStringLiteral("LOGO+space"));
        QCOMPARE(m_boundHotkeys, QStringList{QStringLiteral("LOGO+space:1")});
        m_ctx->settings().setValue(QStringLiteral("hotkey"), QStringLiteral("CTRL+space"));
        QCoreApplication::processEvents();
        QCOMPARE(hotkeyCombo->property("currentValue").toString(), QStringLiteral("CTRL+space"));

        // Slider : textScale (Apparence)
        m_host->setCurrentSection(QStringLiteral("appearance"));
        QCoreApplication::processEvents();
        QObject* textSlider = findControlForKey(win->contentItem(), QStringLiteral("textScale"));
        QVERIFY(textSlider != nullptr);
        QVERIFY(QMetaObject::invokeMethod(textSlider, "setNumericValue", Q_ARG(QVariant, 1.15)));
        QCOMPARE(m_ctx->settings().value(QStringLiteral("textScale")).toDouble(), 1.15);
        m_ctx->settings().setValue(QStringLiteral("textScale"), 0.9);
        QCoreApplication::processEvents();
        QCOMPARE(textSlider->property("currentValue").toDouble(), 0.9);

        // Spin : clipboardLimit (Presse-papiers)
        m_host->setCurrentSection(QStringLiteral("clipboard"));
        QCoreApplication::processEvents();
        QObject* limitSpin = findControlForKey(win->contentItem(), QStringLiteral("clipboardLimit"));
        QVERIFY(limitSpin != nullptr);
        QCOMPARE(limitSpin->property("currentValue").toInt(), 300);
        QVERIFY(QMetaObject::invokeMethod(limitSpin, "stepUp"));
        QCOMPARE(m_ctx->settings().value(QStringLiteral("clipboardLimit")).toInt(), 310);
        m_ctx->settings().setValue(QStringLiteral("clipboardLimit"), 500);
        QCoreApplication::processEvents();
        QCOMPARE(limitSpin->property("currentValue").toInt(), 500);

        // Entry + niveaux IA (IA)
        m_host->setCurrentSection(QStringLiteral("agent"));
        QCoreApplication::processEvents();
        QObject* workdirEntry = findControlForKey(win->contentItem(), QStringLiteral("agentWorkdir"));
        QVERIFY(workdirEntry != nullptr);
        QCOMPARE(workdirEntry->property("currentText").toString(), QStringLiteral("~"));
        QVERIFY(QMetaObject::invokeMethod(workdirEntry, "setTextValue",
                                          Q_ARG(QVariant, QStringLiteral("~/Code"))));
        QCOMPARE(m_ctx->settings().value(QStringLiteral("agentWorkdir")).toString(),
                 QStringLiteral("~/Code"));
        m_ctx->settings().setValue(QStringLiteral("agentWorkdir"), QStringLiteral("/tmp"));
        QCoreApplication::processEvents();
        QCOMPARE(workdirEntry->property("currentText").toString(), QStringLiteral("/tmp"));

        // Modèle Hermes : écrit à la fois provider et model.
        m_host->setAgentLevelModel(1, QStringLiteral("anthropic|claude-sonnet-5-5"));
        QCOMPARE(m_ctx->settings().value(QStringLiteral("agentRouterProvider")).toString(),
                 QStringLiteral("anthropic"));
        QCOMPARE(m_ctx->settings().value(QStringLiteral("agentRouterModel")).toString(),
                 QStringLiteral("claude-sonnet-5-5"));

        // Changement de moteur de niveau : applique les réglages par défaut de Claude Code.
        m_host->setAgentLevelEngine(1, QStringLiteral("claude"));
        QCOMPARE(m_ctx->settings().value(QStringLiteral("agentRouterEngine")).toString(),
                 QStringLiteral("claude"));
        QCOMPARE(m_ctx->settings().value(QStringLiteral("agentRouterModel")).toString(),
                 QStringLiteral("haiku"));

        QVERIFY2(m_warnings.isEmpty(),
                 qPrintable(m_warnings.isEmpty() ? QString() : m_warnings.first().toString()));
    }

    // Points d'entrée : cmd.settings dans Registries, Ctrl+, dans Panel.qml, /model dans AgentService.
    void entryPointsOpenSettingsWithoutAttachingWindowController() {
        // 1. cmd.settings dans Registries
        const auto& cmds = m_ctx->registries().commands();
        const auto it = std::ranges::find_if(
            cmds, [](const Command& c) { return c.id == QLatin1String("cmd.settings"); });
        QVERIFY(it != cmds.end());
        QCOMPARE(it->title, QStringLiteral("Réglages"));
        QVERIFY(it->keywords.contains(QStringLiteral("reglages")));
        QVERIFY(it->keywords.contains(QStringLiteral("preferences")));
        QVERIFY(it->action);
        it->action();
        QCoreApplication::processEvents();
        QVERIFY(m_host->isOpen());
        m_host->close();
        QCoreApplication::processEvents();

        // 2. /model dans AgentService ouvre sur la section « agent »
        m_host->setCurrentSection(QStringLiteral("general"));
        const auto slash = m_agent->slashItems(QStringLiteral("/model"));
        QCOMPARE(slash.size(), std::size_t{1});
        slash[0].primary.run();
        QCoreApplication::processEvents();
        QVERIFY(m_host->isOpen());
        QCOMPARE(m_host->currentSection(), QStringLiteral("agent"));
        m_host->close();
        QCoreApplication::processEvents();

        // 3. Ctrl+, dans Panel.qml masque le panneau et ouvre les Réglages ; WindowController reste attaché
        // uniquement à Main.qml.
        m_ctx->launcher().refresh();
        m_ctx->engine().loadFromModule("Hello", "Main");
        QVERIFY(!m_ctx->engine().rootObjects().isEmpty());
        auto* mainWin = qobject_cast<QQuickWindow*>(m_ctx->engine().rootObjects().first());
        QVERIFY(mainWin != nullptr);
        QCOMPARE(m_windowCtrl->window(), mainWin);

        m_windowCtrl->show();
        QVERIFY(m_windowCtrl->visible());
        QObject* panel = mainWin->findChild<QObject*>(QStringLiteral("panel"));
        QVERIFY(panel != nullptr);

        QVariantMap fakeEvent{
            {QStringLiteral("key"), static_cast<int>(Qt::Key_Comma)},
            {QStringLiteral("modifiers"), static_cast<int>(Qt::ControlModifier)},
            {QStringLiteral("isAutoRepeat"), false},
            {QStringLiteral("accepted"), false},
        };
        QVERIFY(
            QMetaObject::invokeMethod(panel, "handleKey", Q_ARG(QVariant, QVariant::fromValue(fakeEvent))));
        QCoreApplication::processEvents();
        QVERIFY(m_host->isOpen());
        QVERIFY(m_host->window() != nullptr);
        QCOMPARE(m_windowCtrl->window(), mainWin);
        QVERIFY(m_windowCtrl->window() != m_host->window());

        mainWin->close();
        QCoreApplication::processEvents();
        QVERIFY2(m_warnings.isEmpty(),
                 qPrintable(m_warnings.isEmpty() ? QString() : m_warnings.first().toString()));
    }

    // Commandes personnalisées : ajout, édition, suppression persistés dans Settings.
    void releaseWindowDestroysItWhileEngineAlive() {
        // À la sortie (aboutToQuit), la fenêtre des réglages doit disparaître tant que le moteur QML vit
        // encore, sans réémettre openChanged ; elle se recrée ensuite normalement.
        m_host->open(QString());
        QPointer<QQuickWindow> win = m_host->window();
        QVERIFY(win);
        QSignalSpy openSpy(m_host, &SettingsHost::openChanged);
        m_host->releaseWindow();
        QVERIFY(win.isNull());
        QVERIFY(m_host->window() == nullptr);
        QCOMPARE(openSpy.count(), 0);
        m_host->open(QString());
        QVERIFY(m_host->window() != nullptr);
    }

    void customCommandsRoundTrip() {
        const int initialCount = m_host->customCommands().size();
        QCOMPARE(initialCount, 3);

        const QString newId = m_host->addCustomCommand();
        QVERIFY(!newId.isEmpty());
        QCOMPARE(m_host->customCommands().size(), initialCount + 1);

        m_host->updateCustomCommand(newId, QStringLiteral("name"), QStringLiteral("Déployer"));
        m_host->updateCustomCommand(newId, QStringLiteral("keyword"), QStringLiteral("dep"));
        m_host->updateCustomCommand(newId, QStringLiteral("command"), QStringLiteral("deploy {}"));
        m_host->updateCustomCommand(newId, QStringLiteral("mode"), QStringLiteral("terminal"));

        const QJsonArray stored = m_ctx->settings().value(QStringLiteral("customCommands")).toJsonArray();
        QCOMPARE(stored.size(), initialCount + 1);
        const QJsonObject added = stored.last().toObject();
        QCOMPARE(added.value(QStringLiteral("id")).toString(), newId);
        QCOMPARE(added.value(QStringLiteral("name")).toString(), QStringLiteral("Déployer"));
        QCOMPARE(added.value(QStringLiteral("keyword")).toString(), QStringLiteral("dep"));
        QCOMPARE(added.value(QStringLiteral("command")).toString(), QStringLiteral("deploy {}"));
        QCOMPARE(added.value(QStringLiteral("mode")).toString(), QStringLiteral("terminal"));

        m_host->removeCustomCommand(newId);
        QCOMPARE(m_host->customCommands().size(), initialCount);
        QCOMPARE(m_ctx->settings().value(QStringLiteral("customCommands")).toJsonArray().size(),
                 initialCount);
    }

    // Actions directes : démarrage auto (dans QTemporaryDir), réinitialisation apprentissage/historiques,
    // installation moteur.
    void liveServiceActionsWorkSafely() {
        QCOMPARE(m_host->autostartEnabled(), false);
        m_host->setAutostartEnabled(true);
        QCOMPARE(m_host->autostartEnabled(), true);
        QVERIFY(m_autostart->enabled());
        m_host->setAutostartEnabled(false);
        QCOMPARE(m_host->autostartEnabled(), false);

        auto& usage = m_ctx->service<Usage>();
        usage.record(QStringLiteral("app:firefox"), QStringLiteral("ff"));
        QVERIFY(usage.count(QStringLiteral("app:firefox")) > 0);
        m_host->resetUsage();
        QCOMPARE(usage.count(QStringLiteral("app:firefox")), 0);

        m_shellHistory->record(QStringLiteral("ls -la"));
        QVERIFY(!m_shellHistory->own().isEmpty());
        m_host->clearShellHistory();
        QVERIFY(m_shellHistory->own().isEmpty());

        m_clipboard->addText(QStringLiteral("bonjour"));
        QCOMPARE(m_host->clipboardCount(), 1);
        m_host->clearClipboard();
        QCOMPARE(m_host->clipboardCount(), 0);

        auto conv = std::make_shared<agent::Conversation>();
        conv->turns.emplace_back(agent::newTurn(1, QStringLiteral("q"), QStringLiteral("r"),
                                                QStringLiteral("answer"), {}, {}, std::nullopt,
                                                QStringLiteral("hermes")));
        m_agent->chats().save(conv);
        QCOMPARE(m_host->chatCount(), 1);
        m_host->clearChats();
        QCOMPARE(m_host->chatCount(), 0);

        m_host->installEngine(QStringLiteral("codex"));
        QCOMPARE(m_desktop->terminalCommands, QStringList{agent::installCommand(QStringLiteral("codex"))});

        m_ctx->settings().setValue(QStringLiteral("panelSize"), QStringLiteral("large"));
        m_ctx->settings().setValue(QStringLiteral("focusMode"), true);
        m_host->resetAppearance();
        QCOMPARE(m_ctx->settings().value(QStringLiteral("panelSize")).toString(), QStringLiteral("standard"));
        QCOMPARE(m_ctx->settings().value(QStringLiteral("focusMode")).toBool(), false);
    }
};

QTEST_MAIN(PrefsBindingTest)
#include "PrefsBindingTest.moc"
