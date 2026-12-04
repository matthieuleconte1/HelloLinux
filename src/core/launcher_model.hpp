#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <vector>

#include "core/item_model.hpp"

namespace hello {

class Mode;
class Registries;

// Pile de modes, requête, sélection et items exposés à QML (équivalent de model.py:LauncherModel).
class LauncherModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY modeChanged)
    // Nombre de modes sous le mode affiché (0 à la racine) : sens du changement d'écran.
    Q_PROPERTY(int depth READ depth NOTIFY modeChanged)
    Q_PROPERTY(QString placeholder READ placeholder NOTIFY modeChanged)
    Q_PROPERTY(QString emptyText READ emptyText NOTIFY modeChanged)
    Q_PROPERTY(QUrl view READ view NOTIFY modeChanged)
    Q_PROPERTY(ItemModel* items READ items CONSTANT)
    Q_PROPERTY(int selected READ selected WRITE select NOTIFY selectedChanged)
    Q_PROPERTY(QString flash READ flash NOTIFY flashChanged)
    Q_PROPERTY(QString title READ title NOTIFY modeChanged)
    // Actions de l'élément sélectionné : [{kind, title, shortcut}], principale d'abord.
    Q_PROPERTY(QVariantList actions READ actions NOTIFY selectedChanged)
    // Élément sélectionné vu par l'interface : {kindIcon, kindLabel} ; vide sans sélection.
    Q_PROPERTY(QVariantMap current READ current NOTIFY selectedChanged)
    // Nombre d'éléments de tête montrés en tuiles (« Récents » de la racine, requête vide).
    Q_PROPERTY(int tileCount READ tileCount NOTIFY selectedChanged)

public:
    static constexpr int SCORED_LIMIT = 40;
    static constexpr int FLASH_MS = 2200;

    explicit LauncherModel(Registries& registries, QObject* parent = nullptr);

    Q_INVOKABLE void enter(const QString& mode);
    // false si déjà à la racine avec une requête vide : le panneau se ferme.
    Q_INVOKABLE bool back();
    // Laisse le mode courant puis les filtres des lots traiter une touche (Ctrl C/R, double Échap, Ctrl O…).
    Q_INVOKABLE bool handleKey(int key, int modifiers, bool repeat = false);
    Q_INVOKABLE void move(int delta);
    // "primary" | "secondary" | "tertiary" | "copy" | "remove"
    Q_INVOKABLE void activate(const QString& kind);
    Q_INVOKABLE void complete();

    using KeyFilter = std::function<bool(int key, Qt::KeyboardModifiers modifiers, bool repeat)>;
    void addKeyFilter(KeyFilter filter);

    void showFlash(const QString& text);
    void refresh();
    void resetToRoot();

    QString query() const { return m_query; }
    void setQuery(const QString& query);
    QString mode() const;
    int depth() const { return static_cast<int>(m_stack.size()); }
    QString placeholder() const;
    QString emptyText() const;
    QUrl view() const;
    ItemModel* items() { return &m_items; }
    const ItemModel* items() const { return &m_items; }
    int selected() const { return m_selected; }
    void select(int index);
    const Item* selectedItem() const { return m_items.at(m_selected); }
    QString flash() const { return m_flash; }
    QString title() const;
    QVariantList actions() const;
    QVariantMap current() const;
    int tileCount() const;

signals:
    void requestHide(bool tint);
    void requestShow();
    void copyRequested(const QString& text);
    void queryChanged();
    void modeChanged();
    void selectedChanged();
    void flashChanged();

private:
    struct Frame {
        Mode* mode;
        QString query;
    };

    std::vector<Item> rootItems() const;
    void switchTo(Mode* mode, const QString& query);

    Registries& m_registries;
    ItemModel m_items;
    std::vector<Frame> m_stack;
    Mode* m_mode = nullptr;
    QMetaObject::Connection m_modeConnection;
    QString m_query;
    int m_selected = 0;
    QString m_flash;
    QTimer m_flashTimer;
    std::vector<KeyFilter> m_keyFilters;
};

} // namespace hello
