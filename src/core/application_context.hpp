#pragma once

#include <QQmlApplicationEngine>
#include <QString>
#include <QtGlobal>
#include <memory>
#include <typeindex>
#include <vector>

#include "core/launcher_model.hpp"
#include "core/registries.hpp"
#include "core/settings.hpp"

namespace hello {

// Possède tout ; passé par référence aux register<Lot>(). Les services sont détruits dans l'ordre inverse de
// leur ajout, après le moteur QML et avant le LauncherModel, les registres et les réglages.
class ApplicationContext {
public:
    ApplicationContext();
    explicit ApplicationContext(QString settingsPath);
    ~ApplicationContext();
    ApplicationContext(const ApplicationContext&) = delete;
    ApplicationContext& operator=(const ApplicationContext&) = delete;

    Settings& settings() { return m_settings; }
    Registries& registries() { return m_registries; }
    LauncherModel& launcher() { return m_launcher; }
    QQmlApplicationEngine& engine() { return *m_engine; }

    template <class T> T& addService(std::unique_ptr<T> service) {
        T& ref = *service;
        m_services.emplace_back(std::type_index(typeid(T)),
                                ServicePtr(service.release(), [](void* p) { delete static_cast<T*>(p); }));
        return ref;
    }

    template <class T> T& service() {
        if (T* found = findService<T>()) return *found;
        qFatal("Service absent : %s", typeid(T).name());
    }

    // nullptr si le service n'a pas (encore) été ajouté.
    template <class T> T* findService() {
        for (const auto& [type, ptr] : m_services)
            if (type == std::type_index(typeid(T))) return static_cast<T*>(ptr.get());
        return nullptr;
    }

private:
    using ServicePtr = std::unique_ptr<void, void (*)(void*)>;

    Settings m_settings;
    Registries m_registries;
    LauncherModel m_launcher;
    std::vector<std::pair<std::type_index, ServicePtr>> m_services;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
};

} // namespace hello
