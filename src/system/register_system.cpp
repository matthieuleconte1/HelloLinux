#include "system/register_system.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDesktopServices>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <QtQml>
#include <chrono>
#include <memory>

#include "core/application_context.hpp"
#include "search/app_index.hpp"
#include "style/style_service.hpp"
#include "system/autostart.hpp"
#include "system/desktop.hpp"
#include "system/hotkey.hpp"
#include "system/notifications.hpp"
#include "system/single_instance.hpp"
#include "system/tray.hpp"
#include "system/updater.hpp"
#include "system/window_controller.hpp"

namespace hello {

namespace {

constexpr std::chrono::seconds NOTICE_DELAY{2};

// En tête des suggestions (requête vide) quand une mise à jour attend : l'item de l'Updater, puis ce que
// renvoie la source de suggestions suivante.
class UpdateSource : public RootSource {
public:
    UpdateSource(Updater& updater, Registries& registries, Settings& settings)
        : m_updater(updater), m_registries(registries), m_settings(settings) {}

    Placement placement() const override { return Placement::Intercept; }
    int priority() const override { return -1; }

    std::optional<std::vector<Item>> intercept(const RootQuery& query) override {
        if (!query.trimmed.isEmpty() || m_settings.value(QStringLiteral("focusMode")).toBool())
            return std::nullopt;
        std::optional<Item> update = m_updater.updateItem();
        if (!update) return std::nullopt;
        std::vector<Item> out;
        out.emplace_back(std::move(*update));
        for (const auto& source : m_registries.rootSources()) {
            if (source.get() == this || source->placement() != Placement::Intercept) continue;
            if (auto items = source->intercept(query)) {
                out.reserve(out.size() + items->size());
                std::ranges::move(*items, std::back_inserter(out));
                break;
            }
        }
        return out;
    }

private:
    Updater& m_updater;
    Registries& m_registries;
    Settings& m_settings;
};

// Commandes de la ligne de commande (app.py:do_command_line) et démarrage des intégrations à la première.
class Session : public QObject {
public:
    Session(ApplicationContext& ctx, SingleInstance& instance, WindowController& window, Hotkey& hotkey,
            Tray& tray, Updater& updater, Notifications& notifications)
        : m_ctx(ctx), m_instance(instance), m_window(window), m_hotkey(hotkey), m_tray(tray),
          m_updater(updater), m_notifications(notifications) {}

    void handle(const QStringList& arguments) {
        const CliRequest request = CliRequest::parse(arguments);
        if (request.action == CliRequest::Action::Quit) {
            QCoreApplication::quit();
            return;
        }
        const bool first = !m_started;
        start();
        switch (request.action) {
        case CliRequest::Action::Toggle:
            m_window.toggle();
            break;
        case CliRequest::Action::Show:
            m_window.show(request.mode);
            if (request.query) m_ctx.launcher().setQuery(*request.query);
            break;
        case CliRequest::Action::Background:
        case CliRequest::Action::Quit:
            break;
        }
        if (first && m_instance.claimed() && !m_ctx.settings().value(QStringLiteral("onboarded")).toBool()) {
            m_ctx.settings().setValue(QStringLiteral("onboarded"), true);
            QTimer::singleShot(NOTICE_DELAY, this, [this] {
                m_notifications.notify(
                    QStringLiteral("Hello est prêt"),
                    QStringLiteral("Raccourci : %1. Ctrl , pour les réglages.").arg(m_hotkey.description()));
            });
        }
    }

    void stop() {
        if (!m_started || !m_instance.claimed()) return;
        m_tray.stop();
        m_hotkey.stop();
    }

private:
    // Sans nom D-Bus (--selftest, pas de bus) : ni raccourci, ni zone de notification, ni mise à jour.
    void start() {
        if (m_started) return;
        m_started = true;
        if (!m_instance.claimed()) return;
        m_hotkey.start();
        if (m_ctx.settings().value(QStringLiteral("showTrayIcon")).toBool()) m_tray.start();
        m_updater.start();
        const UpdaterConfig config = Updater::defaultConfig();
        if (auto update = Updater::arrived(config.markerPath, config.currentVersion)) {
            QTimer::singleShot(NOTICE_DELAY, this, [this, info = std::move(*update)] {
                m_notifications.notify(QStringLiteral("Hello est passé à la version %1")
                                           .arg(info.value(QLatin1String("to")).toString()),
                                       QStringLiteral("Mis à jour depuis la %1.")
                                           .arg(info.value(QLatin1String("from")).toString()));
            });
        }
        connect(&m_ctx.settings(), &Settings::changed, this, [this](const QString& key) {
            if (key != QLatin1String("showTrayIcon")) return;
            if (m_ctx.settings().value(key).toBool())
                m_tray.start();
            else
                m_tray.stop();
        });
    }

    ApplicationContext& m_ctx;
    SingleInstance& m_instance;
    WindowController& m_window;
    Hotkey& m_hotkey;
    Tray& m_tray;
    Updater& m_updater;
    Notifications& m_notifications;
    bool m_started = false;
};

void addUpdateCommand(ApplicationContext& ctx, Updater& updater) {
    ctx.registries().addCommand(Command{
        .id = QStringLiteral("cmd.update"),
        .title = QStringLiteral("Rechercher les mises à jour de Hello"),
        .subtitle = QStringLiteral("Version %1 · releases GitHub de %2")
                        .arg(updater.currentVersion(), QString::fromLatin1(Updater::REPO)),
        .keywords = QStringLiteral("mise a jour update version github release nouvelle"),
        .icon = Icon::symbol(QStringLiteral("hello-update-symbolic"), QStringLiteral("#26A269")),
        .action =
            [&updater, &ctx] {
                if (updater.pending()) {
                    updater.install();
                    return;
                }
                ctx.launcher().showFlash(QStringLiteral("Recherche de mises à jour…"));
                updater.check();
            },
        .suggested = false,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });
}

} // namespace

void registerDesktop(ApplicationContext& ctx) {
    ctx.addService<DesktopActions>(std::make_unique<Desktop>(ctx.settings()));
}

void registerSystem(ApplicationContext& ctx) {
    // main.cpp réclame le nom avant de charger quoi que ce soit ; ailleurs (tests), une instance non
    // réclamée.
    SingleInstance* claimed = ctx.findService<SingleInstance>();
    auto& instance = claimed ? *claimed : ctx.addService(std::make_unique<SingleInstance>());
    auto& apps = ctx.service<AppIndex>();
    auto& launcher = ctx.launcher();
    auto& registries = ctx.registries();
    QDBusConnection bus = QDBusConnection::sessionBus();

    auto& window = ctx.addService(std::make_unique<WindowController>(launcher, registries, ctx.settings()));
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "WindowController", &window);
    QObject::connect(&ctx.engine(), &QQmlApplicationEngine::objectCreated, &window,
                     [&window](QObject* object, const QUrl&) {
                         if (auto* w = qobject_cast<QQuickWindow*>(object)) window.attach(w);
                     });
    // Carte translucide quand KWin floute derrière (StyleService, lot style).
    if (auto* style = ctx.findService<StyleService>()) {
        QObject::connect(&window, &WindowController::blurAvailableChanged, style,
                         [&window, style] { style->setBlurBehind(window.blurAvailable()); });
    }
    apps.setActivationProvider([&window](const QString& appId, std::function<void(const QString&)> done) {
        window.requestActivationToken(appId, std::move(done));
    });

    auto& updater = ctx.addService(std::make_unique<Updater>(ctx.settings(), Updater::defaultConfig()));
    updater.addBusyCheck([&window] { return window.visible(); });
    updater.setPageOpener([&window](const QString& url) {
        window.hide();
        QDesktopServices::openUrl(QUrl(url));
    });
    QObject::connect(&updater, &Updater::changed, &launcher, [&window, &launcher] {
        if (window.visible()) launcher.refresh();
    });
    QObject::connect(&window, &WindowController::shown, &updater, &Updater::checkIfDue);
    registries.addRootSource(std::make_unique<UpdateSource>(updater, registries, ctx.settings()));
    addUpdateCommand(ctx, updater);

    auto& notifications = ctx.addService(std::make_unique<Notifications>(bus));
    // Connexion à part : le portail n'accepte l'identifiant de Hello (Registry.Register) qu'avant tout autre
    // appel sur la connexion, et Qt a déjà pu l'interroger sur la connexion principale (thème, réglages).
    auto& hotkey = ctx.addService(std::make_unique<Hotkey>(
        ctx.settings(),
        QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("hello-hotkey"))));
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "Hotkey", &hotkey);
    QObject::connect(&hotkey, &Hotkey::activated, &window, &WindowController::toggle);

    auto& autostart = ctx.addService(std::make_unique<Autostart>());
    auto& tray = ctx.addService(
        std::make_unique<Tray>(window, hotkey, autostart, registries, [] { QCoreApplication::quit(); }));
    QObject::connect(&hotkey, &Hotkey::stateChanged, &tray, [&tray, &window, &launcher] {
        tray.refresh();
        if (window.visible()) launcher.refresh();
    });

    auto& session = ctx.addService(
        std::make_unique<Session>(ctx, instance, window, hotkey, tray, updater, notifications));
    QObject::connect(&instance, &SingleInstance::commandReceived, &session,
                     [&session](const QStringList& arguments) { session.handle(arguments); });
    QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, &session,
                     [&session] { session.stop(); });
}

} // namespace hello
