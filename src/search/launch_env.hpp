#pragma once

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace hello::launch_env {

struct ExecContext {
    QString name;
    QString icon;
    QString desktopPath;
    QStringList args;
};

// Copie de `env` sans LD_PRELOAD gtk4-layer-shell ni les dossiers Hello dans PYTHONPATH.
QProcessEnvironment cleaned(const QProcessEnvironment& env);

// Analyse une ligne Exec= (.desktop) et développe %U %u %F %f %i %c %k %%.
QStringList expandExec(const QString& exec, const ExecContext& ctx = {});

} // namespace hello::launch_env
