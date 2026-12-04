#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "core/item.hpp"

namespace hello {

struct RootQuery {
    QString raw;
    QString trimmed;
    QString folded;
};

struct Scored {
    int score;
    std::function<Item()> build;
};

// Une source de la recherche racine.
class RootSource {
public:
    enum class Placement { Intercept, Leading, Scored, Fallback, Trailing };
    virtual ~RootSource() = default;
    virtual Placement placement() const = 0;
    // Ordre entre sources de même placement (plus petit d'abord).
    virtual int priority() const { return 0; }
    // Intercept : des items qui remplacent tout le reste (?, /, file://), ou nullopt pour laisser passer.
    virtual std::optional<std::vector<Item>> intercept(const RootQuery&) { return std::nullopt; }
    // Scored : candidats classés ensemble, les 40 meilleurs sont construits.
    virtual void collect(const RootQuery&, std::vector<Scored>&) {}
    // Leading / Fallback / Trailing : `soFar` contient les items déjà placés devant.
    virtual std::vector<Item> items(const RootQuery&, const std::vector<Item>&) { return {}; }
};

// Un mode (apps, emoji, presse-papiers…), miroir de model.py:MODES.
class Mode : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    virtual QString id() const = 0;
    virtual QString title() const = 0;
    virtual QString icon() const = 0;
    virtual QString placeholder() const = 0;
    virtual QString emptyText() const { return {}; }
    virtual std::vector<Item> items(const QString& query) = 0;
    // Composant QML propre (grille, sortie terminal, IA) ; vide = ResultList.
    virtual QUrl view() const { return {}; }
    // Action Tab spécifique au mode ; false = complétion par défaut de l'item.
    virtual bool onComplete() { return false; }
    // Surcharges optionnelles pour les modes à vue dédiée (ex. sortie terminal).
    virtual bool handleActivate(const QString&) { return false; }
    virtual bool handleBack() { return false; }
    // Touche vue avant le champ de recherche (Qt::Key, Qt::KeyboardModifiers) ; true = traitée.
    virtual bool handleKey(int /*key*/, int /*modifiers*/) { return false; }
    virtual void onLeave() {}

signals:
    void itemsChanged();
};

class Registries {
public:
    void addCommand(Command command);
    const std::vector<Command>& commands() const;

    void addRootSource(std::unique_ptr<RootSource> source);
    const std::vector<std::unique_ptr<RootSource>>& rootSources() const;

    // Prend possession du mode (il devient enfant d'un QObject interne).
    void addMode(Mode* mode);
    Mode* mode(const QString& id) const;

private:
    std::vector<Command> m_commands;
    std::vector<std::unique_ptr<RootSource>> m_sources;
    QObject m_modeOwner;
    std::vector<Mode*> m_modes;
};

} // namespace hello
