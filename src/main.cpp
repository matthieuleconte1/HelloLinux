#include <QClipboard>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlError>
#include <QQmlExtensionPlugin>
#include <QTimer>
#include <cstdio>

#include "core/application_context.hpp"
#include "register.hpp"

Q_IMPORT_QML_PLUGIN(HelloPlugin)

namespace {

constexpr int SELFTEST_DELAY_MS = 300;

} // namespace

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("hello"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Hello"));
    QGuiApplication::setApplicationVersion(QStringLiteral(HELLO_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral(APP_ID));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Hello pour Linux"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption selftest(
        QStringLiteral("selftest"),
        QStringLiteral("Charge l'interface puis quitte (0 si aucun avertissement)."));
    parser.addOption(selftest);
    parser.process(app);

    hello::ApplicationContext ctx;
    hello::registerAll(ctx);

    QObject::connect(&ctx.launcher(), &hello::LauncherModel::copyRequested, &app,
                     [](const QString& text) { QGuiApplication::clipboard()->setText(text); });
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

    if (parser.isSet(selftest)) {
        QTimer::singleShot(SELFTEST_DELAY_MS, &app, [&warnings] {
            if (warnings > 0) std::fprintf(stderr, "selftest : %d avertissement(s) QML\n", warnings);
            QCoreApplication::exit(warnings > 0 ? 1 : 0);
        });
    }
    return QGuiApplication::exec();
}
