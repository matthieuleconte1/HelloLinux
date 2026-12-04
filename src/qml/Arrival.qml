import QtQuick
import Hello

// Arrivée d'un élément sur un ressort (fondu et glissement), jouée par les animateurs du fil de rendu : rien n'est
// remis en page. La cible repose en (0, 0) dans son parent ; play() la place au départ puis la ramène.
SequentialAnimation {
    id: arrival

    property Item target
    property real dx: 0
    property real dy: Theme.arriveDistance
    property int delay: 0
    property int duration: Theme.arriveMs
    property var curve: Theme.arriveCurve

    function play(delayMs) {
        stop()
        if (!target)
            return
        if (!Theme.animations || duration <= 0) {
            settle()
            return
        }
        delay = Math.max(0, delayMs ?? 0)
        target.opacity = 0
        target.x = dx
        target.y = dy
        start()
    }

    // État final immédiat (animation interrompue ou coupée).
    function settle() {
        stop()
        if (!target)
            return
        target.opacity = 1
        target.x = 0
        target.y = 0
    }

    PauseAnimation {
        duration: arrival.delay
    }
    ParallelAnimation {
        OpacityAnimator {
            target: arrival.target
            from: 0
            to: 1
            duration: arrival.duration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: arrival.curve
        }
        XAnimator {
            target: arrival.target
            from: arrival.dx
            to: 0
            duration: arrival.duration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: arrival.curve
        }
        YAnimator {
            target: arrival.target
            from: arrival.dy
            to: 0
            duration: arrival.duration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: arrival.curve
        }
    }
}
