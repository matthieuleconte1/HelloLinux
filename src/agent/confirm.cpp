#include "agent/confirm.hpp"

#include <QDeadlineTimer>

namespace hello::agent {

bool EscapeConfirmation::press(const QString& action, double now) {
    if (m_action == action && now < m_deadline) {
        reset();
        return true;
    }
    m_action = action;
    m_deadline = now + WINDOW;
    return false;
}

bool EscapeConfirmation::press(const QString& action) {
    constexpr double MS = 1000.0;
    return press(action, static_cast<double>(QDeadlineTimer::current().deadline()) / MS);
}

void EscapeConfirmation::reset() {
    m_action.clear();
    m_deadline = 0.0;
}

} // namespace hello::agent
