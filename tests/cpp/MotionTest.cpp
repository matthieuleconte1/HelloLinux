#include <QEasingCurve>
#include <QPointF>
#include <QTest>
#include <cmath>

#include "style/motion.hpp"

using namespace hello::motion;

// Les valeurs attendues viennent de hello/motion.py (Spring.value / Spring.settling) et des mesures de
// SpringAnimation (Qt 6) faites pour valider la conversion.
class MotionTest : public QObject {
    Q_OBJECT

private slots:
    void valueStartsAtZeroAndRests() {
        const Spring spring{0.31, 0.74};
        QCOMPARE(value(spring, 0.0), 0.0);
        QVERIFY(std::abs(value(spring, 3.0) - 1.0) < 1e-6);
        const Spring critical{0.3, 1.0};
        QVERIFY(std::abs(value(critical, 3.0) - 1.0) < 1e-6);
    }

    void overshootMatchesPython() {
        double peak = 0;
        for (int i = 0; i < 4000; ++i)
            peak = std::max(peak, value(Spring{0.31, 0.74}, i / 2000.0));
        QVERIFY(std::abs(peak - 1.0315) < 0.0005);
    }

    void slopeIsTheDerivative() {
        for (const Spring spring : {Spring{0.31, 0.74}, Spring{0.3, 1.0}}) {
            for (const double t : {0.02, 0.1, 0.25}) {
                const double h = 1e-6;
                const double numeric = (value(spring, t + h) - value(spring, t - h)) / (2 * h);
                QVERIFY(std::abs(slope(spring, t) - numeric) < 1e-3);
            }
        }
    }

    void settlingMatchesPython() {
        QVERIFY(std::abs(settling(Spring{0.31, 0.74}) - 0.3906) < 0.002);
        QVERIFY(std::abs(settling(Spring{0.38, 0.86}) - 0.5301) < 0.002);
        QVERIFY(std::abs(settling(Spring{0.3, 1.0}) - 0.441) < 0.002);
    }

    void bezierFollowsTheSpring() {
        const Spring spring{0.31, 0.74};
        const std::vector<double> curve = bezierCurve(spring);
        QVERIFY(!curve.empty());
        QCOMPARE(curve.size() % 6, std::size_t{0});
        QCOMPARE(curve[curve.size() - 2], 1.0);
        QCOMPARE(curve[curve.size() - 1], 1.0);
        // Les extrémités des segments sont sur la courbe du ressort, à des x croissants.
        const double duration = settling(spring);
        double lastX = 0;
        for (std::size_t i = 4; i + 1 < curve.size() - 2; i += 6) {
            const double x = curve[i];
            QVERIFY(x > lastX);
            lastX = x;
            QVERIFY(std::abs(curve[i + 1] - value(spring, x * duration)) < 1e-9);
        }
    }

    void bezierEvaluatesSafelyInQt() {
        for (const Spring spring : {Spring{0.38, 0.86}, Spring{0.3, 0.88}, Spring{0.2, 0.85},
                                    withIntensity(Spring{0.38, 0.86}, 1.6)}) {
            const std::vector<double> curve = bezierCurve(spring);
            QVERIFY(curve.size() <= static_cast<std::size_t>(MAX_BEZIER_SEGMENTS) * 6);
            QEasingCurve easing(QEasingCurve::BezierSpline);
            for (std::size_t i = 0; i + 5 < curve.size(); i += 6) {
                easing.addCubicBezierSegment(QPointF(curve[i], curve[i + 1]),
                                             QPointF(curve[i + 2], curve[i + 3]),
                                             QPointF(curve[i + 4], curve[i + 5]));
            }
            const double duration = settling(spring);
            for (int k = 0; k <= 50; ++k) {
                const double u = static_cast<double>(k) / 50.0;
                const double got = easing.valueForProgress(u);
                const double want = value(spring, u * duration);
                QVERIFY2(std::abs(got - want) < 0.01,
                         qPrintable(QString("u=%1 got=%2 want=%3").arg(u).arg(got).arg(want)));
            }
        }
        // Une demande au-delà de la limite de Qt reste plafonnée.
        QCOMPARE(bezierCurve(Spring{0.38, 0.86}, 20).size(),
                 static_cast<std::size_t>(MAX_BEZIER_SEGMENTS) * 6);
    }

    void qtSpringReproducesTheResponse() {
        // Mesuré : SpringAnimation { spring: 5.19; damping: 0.381 } suit Spring(0.31, 0.74) (pic 103,2 %,
        // posé à 0,1 % vers 390 ms comme le ressort analytique).
        const QtSpring qt = toQt(Spring{0.31, 0.74});
        QVERIFY(std::abs(qt.spring - 5.19) < 0.02);
        QVERIFY(std::abs(qt.damping - 0.381) < 0.002);
    }

    void intensityChangesTheBounce() {
        QCOMPARE(withIntensity(Spring{0.3, 0.8}, 1.0).damping, 0.8);
        QVERIFY(withIntensity(Spring{0.3, 0.8}, 0.45).damping > 0.8);
        QVERIFY(withIntensity(Spring{0.3, 0.8}, 1.6).damping < 0.8);
        QCOMPARE(withIntensity(Spring{0.3, 1.0}, 1.6).damping, 1.0);
        QVERIFY(withIntensity(Spring{0.3, 0.5}, 1.6).damping >= MIN_DAMPING);
        QCOMPARE(withIntensity(Spring{0.3, 0.8}, 1.6).response, 0.3);
    }

    void scaledStretchesTheResponse() {
        QCOMPARE(scaled(Spring{0.3, 0.8}, 2.0).response, 0.6);
        QCOMPARE(scaled(Spring{0.3, 0.8}, 2.0).damping, 0.8);
    }
};

QTEST_MAIN(MotionTest)
#include "MotionTest.moc"
