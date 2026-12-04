#include "style/motion.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hello::motion {

namespace {

double omega(Spring spring) {
    return 2 * std::numbers::pi / spring.response;
}

} // namespace

double value(Spring spring, double t) {
    if (t <= 0) return 0.0;
    const double w = omega(spring);
    const double z = spring.damping;
    if (z < 1) {
        const double wd = w * std::sqrt(1 - z * z);
        return 1 - std::exp(-z * w * t) * (std::cos(wd * t) + z * w / wd * std::sin(wd * t));
    }
    return 1 - std::exp(-w * t) * (1 + w * t);
}

double slope(Spring spring, double t) {
    if (t <= 0) return 0.0;
    const double w = omega(spring);
    const double z = spring.damping;
    if (z < 1) {
        const double wd = w * std::sqrt(1 - z * z);
        return std::exp(-z * w * t) * (w * w / wd) * std::sin(wd * t);
    }
    return w * w * t * std::exp(-w * t);
}

double settling(Spring spring, double epsilon) {
    const double step = spring.response / 200;
    const double limit = spring.response * 8;
    double lastOut = 0.0;
    for (double t = step; t < limit + step; t += step)
        if (std::abs(1 - value(spring, t)) > epsilon) lastOut = t;
    return std::min(std::max(lastOut + step, step), limit);
}

std::vector<double> bezierCurve(Spring spring, int segments) {
    // Hermite cubique entre des points du ressort (position et vitesse exactes), écrit en Bézier : x reste
    // linéaire dans chaque segment, donc le temps n'est pas déformé.
    segments = std::clamp(segments, 1, MAX_BEZIER_SEGMENTS);
    const double duration = settling(spring);
    std::vector<double> curve;
    curve.reserve(static_cast<std::size_t>(segments) * 6);
    for (int i = 0; i < segments; ++i) {
        const double u0 = static_cast<double>(i) / segments;
        const double u1 = static_cast<double>(i + 1) / segments;
        const double t0 = u0 * duration;
        const double t1 = u1 * duration;
        const bool last = i == segments - 1;
        const double p0 = value(spring, t0);
        const double p1 = last ? 1.0 : value(spring, t1);
        const double d0 = slope(spring, t0) * (t1 - t0) / 3;
        const double d1 = last ? 0.0 : slope(spring, t1) * (t1 - t0) / 3;
        curve.insert(curve.end(),
                     {u0 + (u1 - u0) / 3, p0 + d0, u1 - (u1 - u0) / 3, p1 - d1, last ? 1.0 : u1, p1});
    }
    return curve;
}

QtSpring toQt(Spring spring) {
    // Pas discret de Qt écrit en matrice : déterminant (1 − damping) = e^(−2ζωh), trace =
    // 2·e^(−ζωh)·cos(ω_d·h).
    const double w = omega(spring);
    const double z = std::min(spring.damping, 1.0);
    const double decay = std::exp(-z * w * QT_STEP);
    const double damping = 1 - decay * decay;
    const double wd = w * std::sqrt(std::max(0.0, 1 - z * z));
    const double stiffness = (2 - damping - 2 * decay * std::cos(wd * QT_STEP)) / QT_STEP;
    return {stiffness, damping};
}

Spring withIntensity(Spring spring, double amplitude) {
    if (spring.damping >= 1) return spring;
    const double damping = std::clamp(1 - (1 - spring.damping) * amplitude, MIN_DAMPING, 1.0);
    return {spring.response, damping};
}

} // namespace hello::motion
