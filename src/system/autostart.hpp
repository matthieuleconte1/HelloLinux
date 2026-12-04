#pragma once

#include <QString>

namespace hello {

// Lancement à l'ouverture de session : ~/.config/autostart/<APP_ID>.desktop (app.py:toggle_autostart).
class Autostart {
public:
    explicit Autostart(QString path = defaultPath(), QString executable = defaultExecutable());

    static QString defaultPath();
    // ~/.local/bin/hello (suit les mises à jour) s'il existe, sinon cet exécutable, sinon « hello ».
    static QString defaultExecutable();
    static QString contents(const QString& executable);

    bool enabled() const;
    bool setEnabled(bool enabled);
    // Renvoie le nouvel état.
    bool toggle();

private:
    QString m_path;
    QString m_executable;
};

} // namespace hello
