#include "system/autostart.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace hello {

Autostart::Autostart(QString path, QString executable)
    : m_path(std::move(path)), m_executable(std::move(executable)) {}

QString Autostart::defaultPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           QStringLiteral("/autostart/" APP_ID ".desktop");
}

QString Autostart::defaultExecutable() {
    const QString installed = QDir::homePath() + QStringLiteral("/.local/bin/hello");
    if (QFileInfo::exists(installed)) return installed;
    const QString self = QCoreApplication::applicationFilePath();
    return self.isEmpty() ? QStringLiteral("hello") : self;
}

QString Autostart::contents(const QString& executable) {
    return QStringLiteral("[Desktop Entry]\nType=Application\nName=Hello\nComment=Lanceur\n"
                          "Exec=%1 --background\nIcon=" APP_ID "\nX-GNOME-Autostart-enabled=true\n"
                          "NoDisplay=true\n")
        .arg(executable);
}

bool Autostart::enabled() const {
    return QFileInfo::exists(m_path);
}

bool Autostart::setEnabled(bool enabled) {
    if (!enabled) return !QFileInfo::exists(m_path) || QFile::remove(m_path);
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write(contents(m_executable).toUtf8());
    return file.commit();
}

bool Autostart::toggle() {
    setEnabled(!enabled());
    return enabled();
}

} // namespace hello
