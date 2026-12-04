#include <QApplication>
#include <QClipboard>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QTimer>
#include <cstdio>
#include <memory>

#include "core/application_context.hpp"
#include "register.hpp"
#include "system/single_instance.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

namespace {

constexpr int SELFTEST_DELAY_MS = 300;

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
                     [](const QString& text) { QApplication::clipboard()->setText(text); });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [&ctx] { ctx.settings().flush(); });

    int warnings = 0;
    QObject::connect(&ctx.engine(), &QQmlEngine::warnings, &app, [&warnings](const QList<QQmlError>& errors) {
        for (const QQmlError& error : errors)
            std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
        warnings += static_cast<int>(errors.size());
    });

    ctx.launcher().refresh();
    ctx.engine().loadFromModule("Hello", "Main");
    if (ctx.engine().rootObjects().isEmpty()) return 1;

    single.dispatch(request.toArguments());

    if (parser.isSet(selftest)) {
        QTimer::singleShot(SELFTEST_DELAY_MS, &app, [&warnings] {
            if (warnings > 0) std::fprintf(stderr, "selftest : %d avertissement(s) QML\n", warnings);
            QCoreApplication::exit(warnings > 0 ? 1 : 0);
        });
    }
    return QApplication::exec();
}
