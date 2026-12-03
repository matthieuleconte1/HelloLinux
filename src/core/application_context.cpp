#include "core/application_context.hpp"

#include <QtQml>

#include "core/icon_provider.hpp"
#include "core/paths.hpp"
#include "register.hpp"

namespace hello {

ApplicationContext::ApplicationContext()
    : ApplicationContext(Paths::configDir() + QStringLiteral("/settings.json")) {}

ApplicationContext::ApplicationContext(QString settingsPath)
    : m_settings(std::move(settingsPath)), m_launcher(m_registries),
      m_engine(std::make_unique<QQmlApplicationEngine>()) {}

ApplicationContext::~ApplicationContext() {
    m_engine.reset();
    while (!m_services.empty())
        m_services.pop_back();
}

void registerCore(ApplicationContext& ctx) {
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "Launcher", &ctx.launcher());
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "Settings", &ctx.settings());
    ctx.engine().addImageProvider(QString::fromLatin1(IconProvider::ID), new IconProvider);
}

} // namespace hello
