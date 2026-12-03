#pragma once

#include <QJsonValue>
#include <QString>
#include <optional>

namespace hello {

// Lecture et écriture des fichiers JSON partagés avec Hello 2.1 (même forme que json.dump(indent=1,
// ensure_ascii=False)).
struct JsonStore {
    static std::optional<QJsonValue> load(const QString& path);
    static bool save(const QString& path, const QJsonValue& v, bool privateFile = false);
};

} // namespace hello
