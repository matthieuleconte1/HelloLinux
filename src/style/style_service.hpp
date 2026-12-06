#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

namespace hello {

class ApplicationContext;
class DesktopMotion;
class Settings;

// Jetons de l'apparence lus par Theme.qml (publié à QML sous le nom HelloStyle). En 3.0 un seul style,
// « default » ; ResultRow et Panel chargent style/<style>/{Selection,Background}.qml, point d'entrée des
// peaux futures.
class StyleService : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString style READ style CONSTANT)
    Q_PROPERTY(QVariantMap tokens READ tokens NOTIFY tokensChanged)

public:
    // `desktop` : réglage « réduire les animations » du bureau (absent : facteur 1).
    explicit StyleService(Settings& settings, DesktopMotion* desktop = nullptr, QObject* parent = nullptr);

    QString style() const { return QStringLiteral("default"); }
    QVariantMap tokens() const { return m_tokens; }
    // Coupe les animations en mémoire (captures --screenshot déterministes), sans toucher settings.json.
    void setMotionDisabled(bool disabled);
    // Le compositeur floute derrière la carte (KWin) : la carte devient translucide, comme la 2.1.
    void setBlurBehind(bool blur);

signals:
    void tokensChanged();

private:
    void rebuild();
    void insertMotion();

    Settings& m_settings;
    DesktopMotion* m_desktop;
    bool m_motionDisabled = false;
    bool m_blurBehind = false;
    QString m_serifFamily;
    QString m_fontFamily;
    QVariantMap m_tokens;
};

void registerStyle(ApplicationContext& ctx);

} // namespace hello
