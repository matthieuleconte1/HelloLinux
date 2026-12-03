#include "core/paths.hpp"

#include <QStandardPaths>
#include <filesystem>
#include <system_error>

namespace hello {

namespace {

QString ensurePrivateDir(const QString& path) {
    namespace fs = std::filesystem;
    const fs::path p = path.toStdString();
    std::error_code ec;
    if (fs::create_directories(p, ec))
        fs::permissions(p, fs::perms::owner_all, fs::perm_options::replace, ec);
    return path;
}

QString base(QStandardPaths::StandardLocation location) {
    return QStandardPaths::writableLocation(location) + QStringLiteral("/hello");
}

} // namespace

QString Paths::configDir() {
    return ensurePrivateDir(base(QStandardPaths::GenericConfigLocation));
}

QString Paths::dataDir() {
    return ensurePrivateDir(base(QStandardPaths::GenericDataLocation));
}

QString Paths::clipDir() {
    return ensurePrivateDir(dataDir() + QStringLiteral("/clipboard"));
}

} // namespace hello
