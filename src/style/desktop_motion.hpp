#pragma once

#include <QDBusVariant>
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>

namespace hello {

// « Réduire les animations » du bureau : facteur des durées (0 : animations coupées, 1 : normal).
// Plasma : [KDE] AnimationDurationFactor de kdeglobals, relu quand le fichier change. GNOME et les autres :
// enable-animations de org.gnome.desktop.interface, lu par le portail XDG des réglages (watchPortal).
class DesktopMotion : public QObject {
    Q_OBJECT

public:
    explicit DesktopMotion(QString kdeglobals, QObject* parent = nullptr);

    double factor() const;
    void reload();
    // Interroge le portail Settings (asynchrone) et suit ses changements.
    void watchPortal();

signals:
    void changed();

private slots:
    void portalSettingChanged(const QString& group, const QString& key, const QDBusVariant& value);

private:
    void setPortalEnabled(bool enabled);
    void watchFile();

    QString m_kdeglobals;
    QFileSystemWatcher m_watcher;
    double m_kdeFactor = 1.0;
    bool m_hasKdeFactor = false;
    bool m_portalEnabled = true;
};

} // namespace hello
