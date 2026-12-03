#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

class QQuickWindow;

namespace hello {

class ApplicationContext;
class Settings;

// Jetons de l'apparence lus par Theme.qml (publié à QML sous le nom HelloStyle). En 3.0 un seul style,
// « default » ; ResultRow et Panel chargent style/<style>/{Selection,Background}.qml, point d'entrée des
// peaux futures.
class StyleService : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString style READ style CONSTANT)
    Q_PROPERTY(QVariantMap tokens READ tokens NOTIFY tokensChanged)

public:
    explicit StyleService(Settings& settings, QObject* parent = nullptr);

    QString style() const { return QStringLiteral("default"); }
    QVariantMap tokens() const { return m_tokens; }
    // Flou du bureau derrière la carte (KWin), suivi des changements de taille ; sans effet ailleurs.
    void blurBehind(QQuickWindow* window);

signals:
    void tokensChanged();

private:
    void rebuild();

    Settings& m_settings;
    QString m_serifFamily;
    QString m_fontFamily;
    QVariantMap m_tokens;
};

void registerStyle(ApplicationContext& ctx);

} // namespace hello
