#include <QApplication>
#include <QClipboard>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDir>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QQuickWindow>
#include <QTimer>
#include <cstdio>
#include <memory>

#include "core/application_context.hpp"
#include "features/clipboard/data_control.hpp"
#include "register.hpp"
#include "style/style_service.hpp"
#include "system/single_instance.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

namespace {

constexpr int SELFTEST_DELAY_MS = 300;
constexpr int SCREENSHOT_DELAY_MS = 900;
constexpr auto SCREENSHOT_QUERY = "rec";

// Met l'interface dans l'état demandé par --screenshot (root-empty, root-results, actions, clipboard, apps).
bool prepareScreenshot(hello::ApplicationContext& ctx, const QString& state) {
    hello::LauncherModel& launcher = ctx.launcher();
    if (state == QLatin1String("root-empty")) return true;
    if (state == QLatin1String("root-results") || state == QLatin1String("actions")) {
        launcher.setQuery(QString::fromLatin1(SCREENSHOT_QUERY));
        if (state == QLatin1String("actions")) {
            QObject* root = ctx.engine().rootObjects().value(0);
            QObject* panel = root ? root->findChild<QObject*>(QStringLiteral("panel")) : nullptr;
            for (int i = 0; panel && i < launcher.items()->rowCount() && launcher.actions().size() < 2; ++i)
                launcher.select(i);
            if (!panel || !QMetaObject::invokeMethod(panel, "openActions")) return false;
        }
        return true;
    }
    if (state == QLatin1String("clipboard")) {
        launcher.enter(QStringLiteral("clipboard"));
        if (launcher.mode() != QLatin1String("clipboard"))
            std::fprintf(stderr, "screenshot : mode presse-papiers absent, capture de la racine\n");
        return true;
    }
    if (state == QLatin1String("apps")) {
        launcher.enter(QStringLiteral("apps"));
        if (launcher.mode() != QLatin1String("apps"))
            std::fprintf(stderr, "screenshot : mode applications absent, capture de la racine\n");
        return true;
    }
    return false;
}

bool saveScreenshot(hello::ApplicationContext& ctx, const QString& path) {
    auto* window = qobject_cast<QQuickWindow*>(ctx.engine().rootObjects().value(0));
    if (!window) return false;
    const QImage image = window->grabWindow();
    if (image.isNull()) return false;
    // Fond de bureau neutre derrière la fenêtre transparente, pour juger la carte à l'œil.
    QImage canvas(image.size(), QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&canvas);
    QLinearGradient desktop(0, 0, 0, canvas.height());
    desktop.setColorAt(0, QColor(0x4A, 0x5A, 0x6E));
    desktop.setColorAt(1, QColor(0x7A, 0x6A, 0x58));
    painter.fillRect(canvas.rect(), desktop);
    painter.drawImage(0, 0, image);
    painter.end();
    return canvas.save(path);
}

} // namespace

int main(int argc, char* argv[]) {
    // QApplication (et non QGuiApplication) : QSystemTrayIcon et son menu en ont besoin.
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("hello"));
    QApplication::setApplicationDisplayName(QStringLiteral("Hello"));
    QApplication::setApplicationVersion(QStringLiteral(HELLO_VERSION));
    QApplication::setDesktopFileName(QStringLiteral(APP_ID));
    // Le panneau masqué, Hello reste en vie (zone de notification, raccourci).
    QApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Hello pour Linux"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption selftest(
        QStringLiteral("selftest"),
        QStringLiteral("Charge l'interface puis quitte (0 si aucun avertissement)."));
    parser.addOption(selftest);
    const QCommandLineOption screenshot(
        QStringLiteral("screenshot"),
        QStringLiteral(
            "Avec --selftest : enregistre <état>.png (root-empty, root-results, actions, clipboard, apps)."),
        QStringLiteral("état"));
    parser.addOption(screenshot);
    const QCommandLineOption screenshotDir(
        QStringLiteral("screenshot-dir"),
        QStringLiteral("Dossier des captures (dossier courant par défaut)."), QStringLiteral("dossier"),
        QStringLiteral("."));
    parser.addOption(screenshotDir);
    hello::CliRequest::addOptions(parser);
    parser.process(app);
    const hello::CliRequest request = hello::CliRequest::fromParser(parser);

    // Une seule instance : la deuxième transmet sa commande à la première et sort, avant tout chargement.
    auto instance = std::make_unique<hello::SingleInstance>();
    if (!parser.isSet(selftest)) {
        const auto claim = instance->claim(QDBusConnection::sessionBus(), request.toArguments());
        if (claim.outcome != hello::SingleInstance::Outcome::Primary) return claim.code;
        if (request.action == hello::CliRequest::Action::Quit) return 0;
    }

    hello::ApplicationContext ctx;
    auto& single = ctx.addService(std::move(instance));
    hello::registerAll(ctx);

    QObject::connect(&ctx.launcher(), &hello::LauncherModel::copyRequested, &app,
                     [&ctx](const QString& text) {
                         if (!ctx.service<hello::DataControl>().copyText(text))
                             QApplication::clipboard()->setText(text);
                     });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [&ctx] { ctx.settings().flush(); });

    int warnings = 0;
    QObject::connect(&ctx.engine(), &QQmlEngine::warnings, &app, [&warnings](const QList<QQmlError>& errors) {
        for (const QQmlError& error : errors)
            std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
        warnings += static_cast<int>(errors.size());
    });

    ctx.launcher().refresh();
    // Captures déterministes : animations coupées en mémoire (settings.json n'est pas modifié).
    if (parser.isSet(selftest) && parser.isSet(screenshot))
        ctx.service<hello::StyleService>().setMotionDisabled(true);
    ctx.engine().loadFromModule("Hello", "Main");
    if (ctx.engine().rootObjects().isEmpty()) return 1;

    single.dispatch(request.toArguments());

    if (parser.isSet(selftest) && parser.isSet(screenshot)) {
        const QString state = parser.value(screenshot);
        if (!prepareScreenshot(ctx, state)) {
            std::fprintf(stderr, "screenshot : état inconnu ou impossible : %s\n", qPrintable(state));
            return 1;
        }
        const QString path = QDir(parser.value(screenshotDir)).filePath(state + QStringLiteral(".png"));
        QTimer::singleShot(SCREENSHOT_DELAY_MS, &app, [&ctx, &warnings, path] {
            const bool saved = saveScreenshot(ctx, path);
            if (!saved)
                std::fprintf(stderr, "screenshot : échec de l'enregistrement de %s\n", qPrintable(path));
            if (warnings > 0) std::fprintf(stderr, "selftest : %d avertissement(s) QML\n", warnings);
            QCoreApplication::exit(saved && warnings == 0 ? 0 : 1);
        });
    } else if (parser.isSet(selftest)) {
        QTimer::singleShot(SELFTEST_DELAY_MS, &app, [&warnings] {
            if (warnings > 0) std::fprintf(stderr, "selftest : %d avertissement(s) QML\n", warnings);
            QCoreApplication::exit(warnings > 0 ? 1 : 0);
        });
    }
    return QApplication::exec();
}
