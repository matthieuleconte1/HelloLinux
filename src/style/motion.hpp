#pragma once

#include <vector>

// Ressorts à la façon de SwiftUI (temps de réponse en secondes, fraction d'amortissement critique), comme
// hello/motion.py, traduits pour Qt Quick : une courbe de Bézier pour les animateurs du fil de rendu
// (OpacityAnimator, YAnimator…) et les paramètres d'un SpringAnimation (qui repart de sa vitesse).
namespace hello::motion {

struct Spring {
    double response;
    double damping;
};

// Paramètres de SpringAnimation : Qt avance par pas de 16 ms (v ← v·(1 − damping) + spring·écart ; x ← x +
// v·Δt).
struct QtSpring {
    double spring;
    double damping;
};

constexpr double MIN_DAMPING = 0.35;
constexpr double QT_STEP = 0.016;
// Qt 6 (BezierEase) alloue des tableaux fixes de 10 segments : au-delà, valueForProgress() déborde sur le
// tas.
constexpr int MAX_BEZIER_SEGMENTS = 10;

// Position à l'instant t (s), de 0 vers 1, départ à l'arrêt.
double value(Spring spring, double t);
// Vitesse (dérivée de value) à l'instant t.
double slope(Spring spring, double t);
// Temps pour se poser (écart sous epsilon), en secondes.
double settling(Spring spring, double epsilon = 0.001);

// Courbe d'un ressort pour easing.bezierCurve, sur la durée settling(spring) : suite de segments
// (c1x, c1y, c2x, c2y, x, y), terminée par (1, 1), plafonnée à MAX_BEZIER_SEGMENTS.
std::vector<double> bezierCurve(Spring spring, int segments = MAX_BEZIER_SEGMENTS);

// Le même ressort pour SpringAnimation.
QtSpring toQt(Spring spring);

// Durées multipliées par `factor` (vitesse réglée, facteur du bureau).
constexpr Spring scaled(Spring spring, double factor) {
    return {spring.response * factor, spring.damping};
}

// Amplitude du mouvement (motionIntensity) : plus de rebond au-dessus de 1, moins en dessous.
Spring withIntensity(Spring spring, double amplitude);

} // namespace hello::motion
