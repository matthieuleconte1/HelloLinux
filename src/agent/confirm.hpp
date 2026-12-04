#pragma once

#include <QString>

namespace hello::agent {

// Deux pressions distinctes, pour la même action, dans une fenêtre courte (confirm.py) : Échap deux fois
// pour arrêter l'IA ou quitter sa réponse.
class EscapeConfirmation {
public:
    static constexpr double WINDOW = 2.5;

    // action : « cancel » ou « leave » ; `now` en secondes (horloge monotone). true à la seconde pression.
    bool press(const QString& action, double now);
    bool press(const QString& action);
    void reset();

private:
    QString m_action;
    double m_deadline = 0.0;
};

} // namespace hello::agent
